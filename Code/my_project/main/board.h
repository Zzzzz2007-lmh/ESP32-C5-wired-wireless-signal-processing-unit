#pragma once

// ===== RS485 pins =====
// ESP32 UART_TX -> MAX3485 DI
// ESP32 UART_RX <- MAX3485 RO
// ESP32 GPIO    -> MAX3485 DE + /RE
#define RS485_UART_NUM      UART_NUM_1
#define RS485_TX_GPIO       GPIO_NUM_5
#define RS485_RX_GPIO       GPIO_NUM_4
#define RS485_DIR_GPIO      GPIO_NUM_23

// ===== CAN / TWAI pins =====
// ESP32 CAN_TX -> TJA1042 TXD
// ESP32 CAN_RX <- TJA1042 RXD
#define CAN_TX_GPIO         GPIO_NUM_6
#define CAN_RX_GPIO         GPIO_NUM_7
