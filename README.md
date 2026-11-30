# BACnet/Modbus Thermostat (ESP32-C6)

[![CI](https://github.com/hoonchiat/BACnet-Modbus-Thermostat/actions/workflows/ci.yml/badge.svg)](https://github.com/hoonchiat/BACnet-Modbus-Thermostat/actions/workflows/ci.yml)
[![License: Apache-2.0](https://img.shields.io/badge/License-Apache_2.0-blue.svg)](LICENSE)

A wired, DIY-friendly **commercial/light-commercial BAS thermostat** built on the
**Espressif ESP32-C6**. It speaks **BACnet MS/TP** (server) or **Modbus RTU** (slave) over an
**RS-485** multidrop bus, so a Building Management System can read and command it. It reads
room **temperature + humidity** from a **Sensirion SHT40**, is set locally with a rotary
encoder + buttons, shows status on a small I²C **OLED**, and switches conventional 24 VAC
HVAC loads (W / Y / G / O·B) through relays.

The **protocol, device address, and baud rate are selected on the device** (Settings →
FIELDBUS). Only one protocol is active at a time — an RS-485 segment runs a single protocol.

This is a sibling of the [Matter-over-Thread Thermostat](https://github.com/hoonchiat/Matter_Thermostats):
it **reuses that project's pure components unchanged** (control law, SHT40, occupancy, OLED
UI, i18n) and replaces the Matter/Thread connectivity with the RS-485 fieldbus layer.

> **Status — Phase 1 (Modbus RTU) implemented; BACnet MS/TP is Phase 2.** The engineering spec is complete
> ([`docs/SPECIFICATION.md`](docs/SPECIFICATION.md)) and the project is laid out and
> host-test-green. **Implemented & host-tested:** the pure register/present-value map
> (`fieldbus_map`), the shared control/sensing/UI/i18n components, and the Fieldbus settings
> UI + NVS config. **Scaffolded (integration points marked `TODO(impl)`):** the RS-485 UART
> transport, the Modbus RTU slave (esp-modbus), and the BACnet MS/TP server (bacnet-stack,
> Phase 2). The firmware tree is Matter-free and ready for `idf.py build`; the protocol
> stacks are wired structurally and get filled in against the installed SDK. See the roadmap
> in the spec.

---

## At a glance

| | |
|---|---|
| **MCU** | ESP32-C6 (RISC-V); the 802.15.4/BLE radio is unused on this variant |
| **Northbound** | **BACnet MS/TP** (server / MS/TP Master node) **or** **Modbus RTU** (slave), selectable on-device |
| **Physical** | RS-485 half-duplex, 2-wire + common; 9600–115200 baud |
| **Room sensor** | Sensirion SHT40 I²C — temperature **+ relative humidity** |
| **Display** | SSD1306/SH1106 128×64 monochrome OLED, I²C |
| **Local input** | Rotary encoder (+ switch), push button, dedicated fan-speed button |
| **HVAC output** | Relay/SSR: W / Y / G / O·B + optional 3-tap multi-speed blower |
| **Modes** | Off / Heat / Cool / Auto / Fan-only |
| **Languages** | On-screen UI in English / Français / Español / Deutsch |
| **Framework** | ESP-IDF v5.2+ (no ESP-Matter) |

## Documentation

| Doc | What's in it |
|---|---|
| [`docs/SPECIFICATION.md`](docs/SPECIFICATION.md) | Full engineering spec: architecture, protocols, UI, roadmap |
| [`docs/MODBUS.md`](docs/MODBUS.md) | Modbus RTU register map (input/holding/discrete) |
| [`docs/BACNET.md`](docs/BACNET.md) | BACnet object list, services, MS/TP parameters |
| [`docs/HARDWARE.md`](docs/HARDWARE.md) | RS-485 wiring, pin map, BOM notes |
| [`hardware/pinout.csv`](hardware/pinout.csv) | Machine-readable pin assignment |
| [`hardware/bom.csv`](hardware/bom.csv) | Bill of materials |

## Repository layout

```
BACnet-Modbus-Thermostat/
├── docs/                      # Spec + protocol point-lists
├── hardware/                  # Pinout + BOM (CSV)
└── firmware/                  # ESP-IDF project
    ├── main/                  # app entry, fieldbus manager, control glue, NVS, Kconfig
    ├── test/host/             # host unit tests (pure C, no hardware)
    └── components/
        ├── thermostat_core/   # hysteresis + cycle-protection control (reused)
        ├── sht4x/             # SHT40 I2C temp + humidity (reused)
        ├── occupancy/         # PIR / manual Home-Away (reused)
        ├── rotary_encoder/ button/ relays/   # input + HVAC drivers (reused)
        ├── ui_oled/ i18n/     # OLED screens + EN/FR/ES/DE catalog (reused)
        ├── fieldbus_map/      # PURE register/present-value <-> state map (new, host-tested)
        ├── rs485/             # RS-485 half-duplex UART transport (new)
        ├── modbus_slave/      # Modbus RTU slave over esp-modbus (new)
        └── bacnet_mstp/       # BACnet MS/TP server over bacnet-stack (new, Phase 2)
```

## Quick start (firmware)

Prerequisite: [ESP-IDF v5.2+](https://docs.espressif.com/projects/esp-idf/) installed and exported.

```bash
cd firmware
idf.py set-target esp32c6
idf.py menuconfig        # Component config → "BACnet/Modbus Thermostat" (pins, RS-485, protocol)
idf.py build flash monitor
```

The Modbus RTU slave uses the `espressif/esp-modbus` managed component (pulled automatically).
BACnet MS/TP vendors `bacnet-stack` as a local component in Phase 2 — see
[`docs/BACNET.md`](docs/BACNET.md) and the ⚠️ licensing note below.

## Development & testing

The self-contained logic is covered by **host unit tests** — no ESP-IDF, no hardware:

```bash
cd firmware/test/host
make        # control law, occupancy, SHT40, i18n, OLED UI, and the fieldbus map
```

`fieldbus_map` is the pure heart of the protocol layer (register scaling, clamps, BACnet
multistate re-basing); it is fully unit-tested so both protocols expose identical, correct
data. CI runs the same suite on every push.

## License

Apache-2.0 — see [`LICENSE`](LICENSE). `esp-modbus` is Apache-2.0.
⚠️ **`bacnet-stack` is GPL-2.0-with-linking-exception** (Phase 2); review the exception terms
before vendoring — see [`docs/BACNET.md`](docs/BACNET.md) and spec §13.
