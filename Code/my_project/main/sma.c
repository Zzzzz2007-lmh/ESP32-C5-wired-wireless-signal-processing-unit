#include <stdio.h>
#include <string.h>
#include <stdint.h>

#include "esp_log.h"
#include "esp_err.h"
#include "esp_ieee802154.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

static const char *TAG = "IEEE154";

/* ================= ROLE ================= */
#define IEEE154_ROLE_TEST   1
#define IEEE154_ROLE_DEMO   0

#define IEEE154_ROLE        IEEE154_ROLE_DEMO// <<< 切这里

/* ================= RADIO CONFIG ================= */
#define IEEE154_CHANNEL     15
#define IEEE154_PAN_ID      0x1234
#define IEEE154_RSSI_THRESHOLD  -40
#if IEEE154_ROLE == IEEE154_ROLE_DEMO
#define IEEE154_SHORT_ADDR  0x0001 
#define IEEE154_PEER_ADDR   0x0002
#else
#define IEEE154_SHORT_ADDR  0x0002
#define IEEE154_PEER_ADDR   0x0001
#endif

/* ================= 公司自定义802.15.4帧头长度 =================
 * 2(FCF) + 1(Seq) + 2(DstPan) + 2(DstAddr) + 2(SrcPan) + 2(SrcAddr)
 * + 1(Seq重复) + 1(固定标记0x7E)  = 13字节
 * （注意：PANID压缩位=0，所以源PAN ID不能省略，跟之前9字节版本不同）
 */
#define MHR_LEN 13

/* ================= QUEUE ================= */
typedef struct {
    uint8_t  len;
    uint8_t  data[128];
    int8_t   rssi;
    uint16_t src_addr;
    uint16_t src_pan; 
} ieee154_msg_t;

static QueueHandle_t s_queue;
static uint8_t s_seq = 0;
static volatile bool s_need_rearm_rx = false;

/* ================= 构造一帧符合公司协议的802.15.4数据帧 ================= */
/* 完全对照 zigbee_comm.c 里 head[] 数组的字段顺序和取值规则 */
static int build_frame(uint8_t *psdu, uint16_t dst_addr, uint16_t pan_id,
                        uint16_t src_addr, const uint8_t *payload, int payload_len)
{
    int i = 1; // psdu[0]留给PHY长度字段

    psdu[i++] = 0x01;   // FCF低字节: 帧类型=Data(001), AR=0, PANID压缩=0(公司协议: 源PAN不能省)
    psdu[i++] = 0x88;   // FCF高字节: 目的地址模式=Short, 帧版本=2003, 源地址模式=Short

    psdu[i++] = s_seq;               // 序列号(位置1, 对应head[2])

    psdu[i++] = pan_id & 0xFF;       // 目的PAN ID (小端)
    psdu[i++] = (pan_id >> 8) & 0xFF;

    psdu[i++] = dst_addr & 0xFF;     // 目的短地址
    psdu[i++] = (dst_addr >> 8) & 0xFF;

    psdu[i++] = pan_id & 0xFF;       // 源PAN ID (公司协议不压缩,同网络与目的PAN相同)
    psdu[i++] = (pan_id >> 8) & 0xFF;

    psdu[i++] = src_addr & 0xFF;     // 源短地址
    psdu[i++] = (src_addr >> 8) & 0xFF;

    psdu[i++] = s_seq;               // 序列号(位置2, 对应head[11], 与公司协议保持一致重复写入)
    psdu[i++] = 0x7E;                // 固定标记字节(对应head[12], 公司自定义协议尾标记)

    s_seq++;

    memcpy(&psdu[i], payload, payload_len);
    i += payload_len;

    psdu[0] = (uint8_t)((i - 1) + 2);  // PHY长度 = (13字节头+payload) + 2字节FCS(硬件自动算)
    return psdu[0];
}

/* ================= RX CALLBACK ================= */
void esp_ieee802154_receive_done(uint8_t *frame, esp_ieee802154_frame_info_t *info)
{
    if (!frame || !info) return;
    if (info->rssi < IEEE154_RSSI_THRESHOLD) {
        ESP_EARLY_LOGI(TAG, "filtered: rssi=%d threshold=%d",
                       (int)info->rssi, IEEE154_RSSI_THRESHOLD);
        esp_ieee802154_receive_handle_done(frame);
        s_need_rearm_rx = true;  // 必须释放buffer，即使丢弃
        return;
    }
    int phy_len = frame[0];
    int payload_len = phy_len - 2 - MHR_LEN;  // 总长 - FCS(2) - 头(13)
    if (payload_len < 0) {
        esp_ieee802154_receive_handle_done(frame);
        return;
    }

    ieee154_msg_t msg = {0};

    /* 源短地址在 frame[10..11]
     * head下标对照: [0..1]=FCF [2]=Seq [3..4]=DstPan [5..6]=DstAddr
     *               [7..8]=SrcPan [9..10]=SrcAddr [11]=Seq(dup) [12]=0x7E
     * frame[1+idx] = head[idx]，所以 SrcAddr 在 frame[1+9]=frame[10], frame[1+10]=frame[11]
     */
    msg.src_addr = frame[10] | (frame[11] << 8);
    msg.src_pan  = frame[8]  | (frame[9]  << 8);
    msg.len = payload_len;
    if (msg.len > sizeof(msg.data)) {
        msg.len = sizeof(msg.data);
    }
    msg.rssi = info->rssi;

    memcpy(msg.data, &frame[1 + MHR_LEN], msg.len);

    BaseType_t hpw = pdFALSE;
    xQueueSendFromISR(s_queue, &msg, &hpw);

    esp_ieee802154_receive_handle_done(frame);
}

void esp_ieee802154_transmit_done(const uint8_t *frame, const uint8_t *ack,
                                   esp_ieee802154_frame_info_t *ack_frame_info)
{
    s_need_rearm_rx = true;
}

void esp_ieee802154_transmit_failed(const uint8_t *frame,
                                     esp_ieee802154_tx_error_t error)
{
    s_need_rearm_rx = true;
}

/* ================= MAIN TASK ================= */
void ieee154_task(void *arg)
{
    ieee154_msg_t msg;

    while (1) {
        if (s_need_rearm_rx) {
            s_need_rearm_rx = false;
            esp_ieee802154_receive();
        }

        if (xQueueReceive(s_queue, &msg, pdMS_TO_TICKS(2))) {

#if IEEE154_ROLE == IEEE154_ROLE_TEST
            ESP_LOGI(TAG, "TEST RX from 0x%04X: %.*s", msg.src_addr, msg.len, msg.data);
#else
            char reply[160 - MHR_LEN - 1];
            int offset = snprintf(reply, sizeof(reply),
                                  "resp:[rcv:RSSI=%ddbm] ",
                                  msg.rssi);

            int copy_len = msg.len;
            if (copy_len > (int)(sizeof(reply) - offset - 1)) {
                copy_len = sizeof(reply) - offset - 1;
            }

            memcpy(&reply[offset], msg.data, copy_len);
            offset += copy_len;
            reply[offset] = '\0';
            vTaskDelay(pdMS_TO_TICKS(500));
            uint8_t psdu[161];
            build_frame(psdu, msg.src_addr, msg.src_pan, IEEE154_SHORT_ADDR,
                        (const uint8_t *)reply, offset);
            /*build_frame(psdu, 0xFFFF, IEEE154_PAN_ID, IEEE154_SHORT_ADDR,
                        (const uint8_t *)reply, offset);*/
            esp_err_t ret = esp_ieee802154_transmit(psdu, false);
            if (ret != ESP_OK) {
                ESP_LOGE(TAG, "TX failed: %s", esp_err_to_name(ret));
            }
            ESP_LOGI(TAG, "DEMO RX->TX to 0x%04X: %s", msg.src_addr, reply);
#endif
        }

#if IEEE154_ROLE == IEEE154_ROLE_TEST
        static int tick = 0;

        if (++tick >= 50) {
            tick = 0;

            const char *msg_tx = "ping";
            uint8_t psdu[64];

            build_frame(psdu, IEEE154_PEER_ADDR, IEEE154_PAN_ID, IEEE154_SHORT_ADDR,
                        (const uint8_t *)msg_tx, strlen(msg_tx));

            esp_ieee802154_transmit(psdu, true);
            ESP_LOGI(TAG, "TEST TX to 0x%04X: %s", IEEE154_PEER_ADDR, msg_tx);
        }
#endif
    }
}

/* ================= INIT ================= */
esp_err_t radio_154_init(void)
{
    ESP_LOGI(TAG, "IEEE154 START ROLE=%d", IEEE154_ROLE);

    s_queue = xQueueCreate(10, sizeof(ieee154_msg_t));

    esp_ieee802154_enable();
    esp_ieee802154_set_channel(IEEE154_CHANNEL);
    esp_ieee802154_set_panid(IEEE154_PAN_ID);
    esp_ieee802154_set_short_address(IEEE154_SHORT_ADDR);

    esp_ieee802154_set_promiscuous(true);
    esp_ieee802154_receive();

    ESP_LOGI(TAG,
             "READY CH=%d PAN=0x%04X ADDR=0x%04X",
             IEEE154_CHANNEL,
             IEEE154_PAN_ID,
             IEEE154_SHORT_ADDR);

    return ESP_OK;
}