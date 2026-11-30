# ESP32-C5 Wired/Wireless Signal Processing Unit

## Overview

This project presents a multi-signal testing PCB based on the **ESP32-C5-WROOM** module and the **ESP-IDF** development platform. It is designed to provide reliable, convenient signal testing during robotic-system development.

The board uses a standardized six-pin connector carrying **RS-485**, **CAN**, and **5 V power**. The pin arrangement, viewed in the orientation shown in the original design document, is:

| 5 V | CANH | RS-485 A |
|:---:|:----:|:--------:|
| GND | CANL | RS-485 B |

The board also includes an antenna interface for wireless communication and a **USB-C port** for testing. It monitors three signal sources simultaneously and echoes received messages with identification information, as specified below.

Designed in **Altium Designer**, the PCB measures approximately **50 × 50 mm** and is intended for practical use in robotics testing environments. A protective enclosure was designed in **SolidWorks** and fabricated using 3D printing to improve portability and durability. The enclosure is not shown in the photograph below.

![ESP32-C5 testing PCB](media/pcb-photo.png)

## Signal Specifications and Echo Formats

| Interface | Configuration | Echo behavior |
|-----------|---------------|---------------|
| **RS-485** | 115200 bps, 8N1 | Echoes the ASCII string with a `resp:` prefix. |
| **CAN** | 1000 kbps, extended frame | Echoes the received frame with its CAN ID incremented by 1. |
| **Wireless (SMA antenna connection)** | IEEE 802.15.4 | Echoes with the prefix `resp:[rcv:RSSI=%ddbm]`, indicating received signal strength. |

## Repository Structure

| Directory | Contents |
|-----------|----------|
| [`PCB/`](PCB/) | PCB layout, schematic, and bill of materials (BOM) |
| [`code/`](code/) | Source code for the project |
| [`Outer Shell/`](Outer%20Shell/) | Enclosure design files |
| [`media/`](media/) | Project photographs used in this README |

