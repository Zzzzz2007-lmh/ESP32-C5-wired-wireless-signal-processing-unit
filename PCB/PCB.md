# PCB Design

The ESP32-C5 testing board combines **RS-485, CAN, and IEEE 802.15.4 wireless communication** on a compact PCB. The schematic and board layout were designed in **Altium Designer**.

## Schematic

![ESP32-C5 PCB schematic](../media/pcb-schematic.png)

### Main Components

- **ESP32-C5-WROOM-1U:** Central microcontroller responsible for processing and testing the three communication interfaces. Its external antenna connection is routed to an **SMA connector** for wireless transmission and reception.
- **5 V to 3.3 V regulator (U1):** Converts the 5 V input into a regulated 3.3 V supply, allowing the board to distribute both voltage levels to components with different requirements. Decoupling capacitors support stable operation.
- **MAX3485 (U3):** RS-485 transceiver that converts the ESP32-C5's logic-level UART signals to differential RS-485 signals. Direction-control pins manage transmission and reception.
- **TJA1042 (U4):** CAN transceiver that interfaces the ESP32-C5's CAN controller with the differential CAN bus.
- **USB-C connector (J2):** Provides a wired interface for programming and testing.
- **Six-pin connector (J1):** Carries 5 V, ground, CANH/CANL, and RS-485 A/B signals.

## PCB Layout

![ESP32-C5 PCB layout](../media/pcb-layout.png)

The approximately **50 × 50 mm** board integrates the microcontroller, transceivers, power regulation, USB-C interface, six-pin signal connector, antenna connector, and reset/boot buttons in a compact arrangement.
