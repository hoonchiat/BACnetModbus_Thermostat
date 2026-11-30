# Hardware

Same core as the Matter thermostat (ESP32-C6 + SHT40 + OLED + encoder/buttons + relays), with
the Thread radio unused and an **RS-485 transceiver** added for the fieldbus. See
[`../hardware/pinout.csv`](../hardware/pinout.csv) and [`../hardware/bom.csv`](../hardware/bom.csv).

## RS-485 interface

| Item | Spec / recommendation |
|---|---|
| Transceiver | Half-duplex 3.3 V RS-485. **Isolated** recommended for field installs (ADM2587E / ISO1410). Bench: MAX3485 / THVD1450. |
| Direction | `DE`+`/RE` tied to one GPIO (`FB_PIN_DE`), or an auto-direction transceiver (set `FB_PIN_DE = -1`). |
| UART | **UART1** (`FB_UART_PORT=1`); UART0 stays the USB console. `FB_PIN_TX`, `FB_PIN_RX`. |
| Termination | 120 Ω across A/B at the two physical ends of the segment only (jumper-selectable on this node). |
| Fail-safe bias | One bias pull-up/pull-down pair per segment (jumper-selectable here). |
| Protection | TVS across A/B; earth the shield at one end. |
| Connector | 3-pos pluggable terminal block: **A (D+) / B (D−) / SC (signal common)**. |

## Pin map (defaults — set in `menuconfig`)

| Signal | GPIO | Notes |
|---|---|---|
| I²C SDA (OLED + SHT40) | 6 | shared bus |
| I²C SCL | 7 | |
| RS-485 TX | 4 | UART1 |
| RS-485 RX | 5 | UART1 |
| RS-485 DE/RE | 15 | −1 for auto-direction xcvr |
| Encoder A / B / SW | 10 / 11 / 2 | |
| Push button | 3 | |
| Fan-speed button | 14 | −1 to omit |
| Relay W / Y / G / O·B | 18 / 19 / 20 / 21 | |
| Fan taps LOW/MED/HIGH | −1 / −1 / −1 | optional 3-speed blower |
| Occupancy / PIR | −1 | optional |
| Factory-reset (BOOT) | 9 | long-press |

Power: USB-C 5 V (bench) or 24 VAC → 5 V (field). For a field install prefer an **isolated**
RS-485 transceiver and isolated supply.
