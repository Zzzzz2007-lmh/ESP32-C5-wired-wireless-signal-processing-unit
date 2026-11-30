# Firmware Overview

The ESP32-C5 firmware is developed with **ESP-IDF** and **FreeRTOS** to monitor and respond to RS-485, CAN, and IEEE 802.15.4 wireless messages concurrently.

## Source Files

- **`my_project/main/my_project.c`** — Initializes the communication interfaces and starts their FreeRTOS tasks. RS-485 operates at **115200 baud (8N1)** and echoes received text with a `resp:` prefix. CAN operates at **1 Mbps**, receiving extended frames and replying with the CAN ID incremented by one. The file also contains optional RS-485 and CAN test routines.
- **`my_project/main/sma.c`** — Implements **IEEE 802.15.4** communication on channel **15** with PAN ID `0x1234`. It handles received frames, filters messages below **−40 dBm RSSI**, and sends responses with an RSSI indicator (`resp:[rcv:RSSI=...dbm]`). Compile-time settings select the demo/response role or the test/sender role.

## Integration

`app_main()` initializes RS-485, CAN, and the wireless radio, then launches independent tasks for each interface. The firmware uses board-specific pin definitions from `board.h` and radio declarations from `sma.h`.
