#include <stdio.h>
#include <string.h>
#include <inttypes.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

#include "esp_log.h"
#include "esp_err.h"

#include "driver/gpio.h"
#include "driver/uart.h"
#include "esp_twai.h"
#include "esp_twai_onchip.h"

#include "board.h"
#include "sma.h"
static const char *TAG = "TEST_JIG";

#define RS485_BAUD_RATE     115200
#define RS485_RX_BUF_SIZE   256
#define RS485_TX_BUF_SIZE   256

static void rs485_set_rx_mode(void)
{
    // DE = 0, /RE = 0
        // receive mode
    gpio_set_level(RS485_DIR_GPIO, 0);
}

static void rs485_set_tx_mode(void)
{
    // DE = 1, /RE = 1
    // transmit mode
    gpio_set_level(RS485_DIR_GPIO, 1);
}

static esp_err_t rs485_init(void)
{
    gpio_config_t dir_gpio_conf = {
        .pin_bit_mask = 1ULL << RS485_DIR_GPIO,
        .mode = GPIO_MODE_OUTPUT,
        .pull_up_en = GPIO_PULLUP_DISABLE,
        .pull_down_en = GPIO_PULLDOWN_ENABLE,
        .intr_type = GPIO_INTR_DISABLE,
    };
    ESP_ERROR_CHECK(gpio_config(&dir_gpio_conf));
    rs485_set_rx_mode();

    uart_config_t uart_config = {
        .baud_rate = RS485_BAUD_RATE,
        .data_bits = UART_DATA_8_BITS,
        .parity    = UART_PARITY_DISABLE,
        .stop_bits = UART_STOP_BITS_1,
        .flow_ctrl = UART_HW_FLOWCTRL_DISABLE,
        .source_clk = UART_SCLK_DEFAULT,
    };

    ESP_ERROR_CHECK(uart_driver_install(
        RS485_UART_NUM,
        RS485_RX_BUF_SIZE * 2,
        RS485_TX_BUF_SIZE * 2,
        0,
        NULL,
        0
    ));

    ESP_ERROR_CHECK(uart_param_config(RS485_UART_NUM, &uart_config));

    ESP_ERROR_CHECK(uart_set_pin(
        RS485_UART_NUM,
        RS485_TX_GPIO,
        RS485_RX_GPIO,
        UART_PIN_NO_CHANGE,
        UART_PIN_NO_CHANGE
    ));

    ESP_LOGI(TAG, "RS485 initialized: TX=%d RX=%d DIR=%d",
             RS485_TX_GPIO, RS485_RX_GPIO, RS485_DIR_GPIO);

    return ESP_OK;
}

static void rs485_task(void *arg)
{
    uint8_t rx_buf[RS485_RX_BUF_SIZE];
    char tx_buf[RS485_TX_BUF_SIZE];

    while (1) {
        int len = uart_read_bytes(
            RS485_UART_NUM,
            rx_buf,
            sizeof(rx_buf) - 1,
            pdMS_TO_TICKS(100)
        );

        if (len > 0) {
            rx_buf[len] = '\0';

            ESP_LOGI(TAG, "RS485 received: %.*s", len, (char *)rx_buf);

            int tx_len = snprintf(
                tx_buf,
                sizeof(tx_buf),
                "resp:%.*s",
                len,
                (char *)rx_buf
            );

            if (tx_len < 0) {
                ESP_LOGE(TAG, "RS485 snprintf failed");
                continue;
            }

            if (tx_len >= sizeof(tx_buf)) {
                tx_len = sizeof(tx_buf) - 1;
            }

            rs485_set_tx_mode();

            // Small delay lets DE become stable before sending.
            vTaskDelay(pdMS_TO_TICKS(1));

            uart_write_bytes(RS485_UART_NUM, tx_buf, tx_len);
            uart_wait_tx_done(RS485_UART_NUM, pdMS_TO_TICKS(100));

            // Important: switch back to receive mode.
            rs485_set_rx_mode();

            ESP_LOGI(TAG, "RS485 replied: %s", tx_buf);
        }
    }
}

#define RS485_TEST_TX_PERIOD_MS    1000
#define RS485_TEST_RX_TIMEOUT_MS   200

static void rs485_test_task(void *arg)
{
    uint8_t rx_buf[RS485_RX_BUF_SIZE];
    char tx_buf[RS485_TX_BUF_SIZE];
    char expected_buf[RS485_TX_BUF_SIZE];
    uint8_t counter = 0;

    while (1) {
        /* ================= TEST TX ================= */
        int tx_len = snprintf(tx_buf, sizeof(tx_buf), "ping:%d", counter);

        if (tx_len < 0) {
            ESP_LOGE(TAG, "RS485 test snprintf failed");
            vTaskDelay(pdMS_TO_TICKS(RS485_TEST_TX_PERIOD_MS));
            continue;
        }
        if (tx_len >= sizeof(tx_buf)) {
            tx_len = sizeof(tx_buf) - 1;
        }

        rs485_set_tx_mode();

        // Small delay lets DE become stable before sending.
        vTaskDelay(pdMS_TO_TICKS(1));

        uart_write_bytes(RS485_UART_NUM, tx_buf, tx_len);
        uart_wait_tx_done(RS485_UART_NUM, pdMS_TO_TICKS(100));

        // Important: switch back to receive mode before the echo can arrive.
        rs485_set_rx_mode();

        ESP_LOGI(TAG, "TEST TX: %s", tx_buf);

        /* ================= TEST RX (expect echo) ================= */
        int len = uart_read_bytes(
            RS485_UART_NUM,
            rx_buf,
            sizeof(rx_buf) - 1,
            pdMS_TO_TICKS(RS485_TEST_RX_TIMEOUT_MS)
        );

        if (len > 0) {
            rx_buf[len] = '\0';

            int exp_len = snprintf(expected_buf, sizeof(expected_buf), "resp:%s", tx_buf);

            if (exp_len > 0 && exp_len < (int)sizeof(expected_buf) &&
                strcmp((char *)rx_buf, expected_buf) == 0) {
                ESP_LOGI(TAG, "TEST RX: matched expected response: %s", rx_buf);
            } else {
                ESP_LOGW(TAG, "TEST RX: unexpected response: %.*s", len, (char *)rx_buf);
            }
        } else {
            ESP_LOGW(TAG, "TEST RX: timeout, no response received");
        }

        counter++;

        vTaskDelay(pdMS_TO_TICKS(RS485_TEST_TX_PERIOD_MS));
    }
}

#define CAN_RX_QUEUE_LEN    10
#define CAN_MAX_DATA_LEN    8

typedef struct {
    uint32_t id;
    bool is_ext;
    bool is_rtr;
    uint8_t data_len;
    uint8_t data[CAN_MAX_DATA_LEN];
} can_rx_item_t;

static twai_node_handle_t s_twai_node = NULL;
static QueueHandle_t s_can_rx_queue = NULL;


static bool can_rx_done_callback(
    twai_node_handle_t handle,
    const twai_rx_done_event_data_t *edata,
    void *user_ctx
)
{
    uint8_t rx_buf[CAN_MAX_DATA_LEN] = {0};

    twai_frame_t rx_frame = {
        .buffer = rx_buf,
        .buffer_len = sizeof(rx_buf),
    };

    if (twai_node_receive_from_isr(handle, &rx_frame) != ESP_OK) {
        return false;
    }

    can_rx_item_t item = {0};

    item.id = rx_frame.header.id;
    item.is_ext = rx_frame.header.ide;
    item.is_rtr = rx_frame.header.rtr;
    item.data_len = rx_frame.buffer_len;

    if (item.data_len > CAN_MAX_DATA_LEN) {
        item.data_len = CAN_MAX_DATA_LEN;
    }

    if (!item.is_rtr && item.data_len > 0) {
        memcpy(item.data, rx_buf, item.data_len);
    }

    BaseType_t high_task_wakeup = pdFALSE;

    if (s_can_rx_queue != NULL) {
        xQueueSendFromISR(s_can_rx_queue, &item, &high_task_wakeup);
    }

    return high_task_wakeup == pdTRUE;
}

static esp_err_t can_init(void)
{
    s_can_rx_queue = xQueueCreate(CAN_RX_QUEUE_LEN, sizeof(can_rx_item_t));
    if (s_can_rx_queue == NULL) {
        ESP_LOGE(TAG, "Failed to create CAN RX queue");
        return ESP_ERR_NO_MEM;
    }


    twai_onchip_node_config_t node_config = {
        .io_cfg.tx = CAN_TX_GPIO,
        .io_cfg.rx = CAN_RX_GPIO,
        .io_cfg.quanta_clk_out = GPIO_NUM_NC,
        .io_cfg.bus_off_indicator = GPIO_NUM_NC,
        .bit_timing.bitrate = 1000000,
        .tx_queue_depth = 5,
        .flags.enable_self_test = false,
        .flags.enable_loopback = false,
        .flags.enable_listen_only = false,
    };

    ESP_ERROR_CHECK(twai_new_node_onchip(&node_config, &s_twai_node));

    twai_event_callbacks_t cbs = {
        .on_rx_done = can_rx_done_callback,
    };

    ESP_ERROR_CHECK(twai_node_register_event_callbacks(s_twai_node, &cbs, NULL));

    ESP_ERROR_CHECK(twai_node_enable(s_twai_node));

    ESP_LOGI(
        TAG,
        "New TWAI driver initialized: TX=%d RX=%d bitrate=1Mbps",
        CAN_TX_GPIO,
        CAN_RX_GPIO
    );

    return ESP_OK;
}

static void can_task(void *arg)
{
    can_rx_item_t rx_item;

    while (1) {
        if (xQueueReceive(s_can_rx_queue, &rx_item, portMAX_DELAY) == pdTRUE) {
            ESP_LOGI(
                TAG,
                "CAN RX: ID=0x%08" PRIX32 ", ext=%d, rtr=%d, len=%d",
                rx_item.id,
                rx_item.is_ext,
                rx_item.is_rtr,
                rx_item.data_len
            );

            if (!rx_item.is_ext) {
                ESP_LOGW(TAG, "Received standard frame, but requirement says extended frame");
            }

            if (rx_item.is_rtr) {
                ESP_LOGW(TAG, "Received RTR frame, ignored");
                continue;
            }

            /*
             * 需求：
             * 收到 CAN 数据后，回复：
             * ID = 原 ID + 1
             * data = 原样返回
             * frame = 扩展帧
             */
            uint8_t tx_buf[CAN_MAX_DATA_LEN] = {0};
            memcpy(tx_buf, rx_item.data, rx_item.data_len);

            twai_frame_t tx_frame = {
                .header.id = rx_item.id + 1,
                .header.ide = true,
                .header.rtr = false,
                .buffer = tx_buf,
                .buffer_len = rx_item.data_len,
            };

            esp_err_t ret = twai_node_transmit(
                s_twai_node,
                &tx_frame,
                pdMS_TO_TICKS(100)
            );

            if (ret != ESP_OK) {
                ESP_LOGE(TAG, "CAN TX failed: %s", esp_err_to_name(ret));
                continue;
            }

            /*
             * 新 driver 发送是异步的。
             * 因为 tx_buf 是局部变量，所以必须等发送完成后再离开这一轮循环，
             * 否则 buffer 可能失效。
             */
            ret = twai_node_transmit_wait_all_done(
                s_twai_node,
                pdMS_TO_TICKS(1000)
            );

            if (ret == ESP_OK) {
                ESP_LOGI(
                    TAG,
                    "CAN TX: ID=0x%08" PRIX32 ", ext=1, len=%d",
                    tx_frame.header.id,
                    rx_item.data_len
                );
            } else {
                ESP_LOGE(TAG, "CAN wait TX done failed: %s", esp_err_to_name(ret));
            }
        }
    }
}

#define CAN_TEST_REQ_ID      0x18FF0100
#define CAN_TEST_RESP_ID     (CAN_TEST_REQ_ID + 1)

static void can_test_sender_task(void *arg)
{
    uint8_t counter = 0;

    while (1) {
        uint8_t tx_buf[CAN_MAX_DATA_LEN] = {
            0x11,
            0x22,
            0x33,
            0x44,
            0x55,
            0x66,
            0x77,
            counter
        };

        twai_frame_t tx_frame = {
            .header.id = CAN_TEST_REQ_ID,
            .header.ide = true,      // extended frame
            .header.rtr = false,
            .buffer = tx_buf,
            .buffer_len = CAN_MAX_DATA_LEN,
        };

        esp_err_t ret = twai_node_transmit(
            s_twai_node,
            &tx_frame,
            pdMS_TO_TICKS(1000)
        );

        if (ret != ESP_OK) {
            ESP_LOGE(TAG, "TEST TX failed: %s", esp_err_to_name(ret));
        } else {
            ret = twai_node_transmit_wait_all_done(
                s_twai_node,
                pdMS_TO_TICKS(1000)
            );

            if (ret == ESP_OK) {
                ESP_LOGI(
                    TAG,
                    "TEST TX: ID=0x%08" PRIX32 ", data last=0x%02X",
                    tx_frame.header.id,
                    counter
                );
            } else {
                ESP_LOGE(TAG, "TEST wait TX done failed: %s", esp_err_to_name(ret));
            }
        }

        counter++;

        vTaskDelay(pdMS_TO_TICKS(1000));
    }
}

static void can_test_rx_task(void *arg)
{
    can_rx_item_t rx_item;

    while (1) {
        if (xQueueReceive(s_can_rx_queue, &rx_item, portMAX_DELAY) == pdTRUE) {
            ESP_LOGI(
                TAG,
                "TEST RX: ID=0x%08" PRIX32 ", ext=%d, rtr=%d, len=%d",
                rx_item.id,
                rx_item.is_ext,
                rx_item.is_rtr,
                rx_item.data_len
            );

            if (rx_item.id == CAN_TEST_RESP_ID && rx_item.is_ext && !rx_item.is_rtr) {
                ESP_LOGI(TAG, "Received expected CAN response");

                for (int i = 0; i < rx_item.data_len; i++) {
                    ESP_LOGI(TAG, "  data[%d] = 0x%02X", i, rx_item.data[i]);
                }
            } else {
                ESP_LOGW(
                    TAG,
                    "Unexpected CAN frame: ID=0x%08" PRIX32,
                    rx_item.id
                );
            }
        }
    }
}

void app_main(void)
{
    ESP_LOGI(TAG, "ESP32-C5 test jig starting...");

    ESP_ERROR_CHECK(rs485_init());
    ESP_ERROR_CHECK(can_init());
    ESP_ERROR_CHECK(radio_154_init());
    xTaskCreate(rs485_task, "rs485_task", 4096, NULL, 10, NULL);
    //xTaskCreate(rs485_test_task, "rs485_test_task", 4096, NULL, 10, NULL);
    xTaskCreate(can_task, "can_task", 4096, NULL, 10, NULL);
    xTaskCreate(
        ieee154_task,
        "ieee154_task",
        8192,
        NULL,
        5,
        NULL
    );
    ESP_LOGI(TAG, "All tasks started");
}

/*
void app_main(void)
{
    ESP_LOGI(TAG, "CAN tester board starting...");

    ESP_ERROR_CHECK(can_init());

    xTaskCreate(can_test_rx_task, "can_test_rx_task", 4096, NULL, 5, NULL);

    vTaskDelay(pdMS_TO_TICKS(500));

    xTaskCreate(can_test_sender_task, "can_test_sender_task", 4096, NULL, 5, NULL);
}
*/