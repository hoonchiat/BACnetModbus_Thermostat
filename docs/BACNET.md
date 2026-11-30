# BACnet MS/TP object model

The thermostat is a **BACnet server** on MS/TP, implemented as an **MS/TP Master node** so it
participates in token passing and answers Who-Is with I-Am (discoverable). Device instance,
MAC address, Max_Master, and baud are set on the device (Settings → FIELDBUS). MS/TP framing
is always **8N1**. Present-value get/set and the clamps live in the pure `fieldbus_map`
component (host-tested).

## MS/TP parameters

| Parameter | Default | Range |
|---|---|---|
| Device instance | 1001 | 0–4194302 |
| MAC address | 1 | 0–127 (master range) |
| Max_Master | 127 | 1–127 |
| Max_Info_Frames | 1 | — |
| Baud | 38400 | 9600/19200/38400/57600/76800/115200 |

## Object list

| Object | Inst | Name | Units / states | Access |
|---|---|---|---|---|
| Device | *Device_ID* | "BACnet/Modbus Thermostat" | — | R (name writable) |
| Analog Input | AI 0 | Room Temperature | degrees-Celsius | R |
| Analog Input | AI 1 | Relative Humidity | percent | R |
| Analog Value | AV 0 | Occupied Heat Setpoint | degrees-Celsius | R/W |
| Analog Value | AV 1 | Occupied Cool Setpoint | degrees-Celsius | R/W |
| Analog Value | AV 2 | Unoccupied Heat Setpoint | degrees-Celsius | R/W |
| Analog Value | AV 3 | Unoccupied Cool Setpoint | degrees-Celsius | R/W |
| Analog Value | AV 4 | Deadband | degrees-Celsius | R/W |
| Multi-state Value | MSV 0 | System Mode | 1 Off·2 Heat·3 Cool·4 Auto·5 Fan | R/W |
| Multi-state Value | MSV 1 | Fan Speed | 1 Auto·2 Low·3 Med·4 High | R/W |
| Binary Value | BV 0 | Occupancy | active = Home | R/W |
| Binary Input | BI 0 | Heat Call | active = calling | R |
| Binary Input | BI 1 | Cool Call | active = calling | R |
| Binary Input | BI 2 | Fan Status | active = on | R |

> Multi-state present-values are **1-based** per BACnet; the internal enums are 0-based, so
> `fieldbus_map` re-bases them (e.g. internal mode AUTO=3 ↔ MSV 4). This is unit-tested.

## Services (BIBBs, v1 target)

- DM-DDB-B (Who-Is / I-Am), DM-DOB-B (Who-Has / I-Have)
- DS-RP-B (ReadProperty), DS-RPM-B (ReadPropertyMultiple)
- DS-WP-B (WriteProperty)
- DM-DCC-B (DeviceCommunicationControl), DM-RD-B (ReinitializeDevice)
- *Phase 3:* DS-COV-B (change-of-value)

`Vendor_Identifier` is a development placeholder (0); a real ASHRAE-assigned Vendor ID is
required for production/interoperability listing.

## Stack & licensing ⚠️

BACnet MS/TP is built on **bacnet-stack** (Steve Karg), vendored as a local ESP-IDF component
in Phase 2. It is licensed **GPL-2.0 with a linking exception** that permits linking the stack
into otherwise-non-GPL firmware — but the exception terms must be reviewed and honored
(modifications to the stack itself remain GPL). This project is Apache-2.0; confirm the
exception is acceptable before vendoring, or substitute a different BACnet stack.

## Testing

Use **YABE** (Yet Another BACnet Explorer) or **VTS**: Who-Is → I-Am discovery, then
ReadPropertyMultiple of the object list and WriteProperty of the setpoints / mode.
