# BACnet MS/TP object model

The thermostat is a **BACnet server** on MS/TP, implemented as an **MS/TP Master node** so it
participates in token passing and answers Who-Is with I-Am (discoverable). Device instance,
MAC address, Max_Master, and baud are set on the device (Settings → FIELDBUS). MS/TP framing
is always **8N1**. The Device object reports **Protocol_Version 1 / Protocol_Revision 23** and the Rev-23
required property set. Present-value get/set and the clamps live in the pure `fieldbus_map`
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

## Conformance (Protocol_Revision 23)

- Device object reports `protocol-version` = 1, `protocol-revision` = **23**,
  `segmentation-supported` = no-segmentation, plus the required identity/revision
  properties and `object-list` / `property-list`.
- Every object carries its Rev-23 required properties: `object-identifier`, `object-name`,
  `object-type`, `present-value`, `status-flags`, `event-state`, `out-of-service`,
  `property-list`, and by type `units` (analog) / `number-of-states` (multistate) /
  `polarity` (binary).
- Array access (`object-list`, `property-list`) supports index 0 (count) and element reads.
- Services advertised in `protocol-services-supported`: ReadProperty, ReadPropertyMultiple,
  WriteProperty, DeviceCommunicationControl, ReinitializeDevice, Who-Is, I-Am — matching
  what is implemented. DCC disables/re-enables communication (with optional timed re-enable);
  ReinitializeDevice cold/warm restarts the device.
- Not claimed: segmentation, COV, alarming/events, time services, backup/restore. A full BTL
  listing (PICS/EPICS, third-party interop test) is out of scope for this DIY firmware.

## Implementation & licensing

BACnet MS/TP is implemented **from scratch** on the in-house `bacnet` component (MS/TP
header/data CRCs, frame codec, and APDU tag codec — all pure and host-tested) plus the
`rs485` transport. There is **no third-party BACnet stack**, so the project stays **Apache-2.0**
with no GPL dependency.

Build-out order, all atop the tested primitives:
1. [x] MS/TP CRCs (`bacnet_crc`), frame codec (`bacnet_mstp_frame`), APDU tags (`bacnet_tag`).
2. [~] MS/TP master-node FSM (token receive/pass, Poll-For-Master answer, successor
   discovery, no-token bootstrap, usage-timeout re-poll, sole-master sweep) done +
   host-tested; duplicate-token handling and exact reply-window timing tuned on hardware.
3. [x] NPDU/APDU parse + service dispatch — Who-Is/I-Am, ReadProperty, ReadPropertyMultiple,
   WriteProperty, DeviceCommunicationControl, ReinitializeDevice (host-tested).
4. [x] Object layer binding the object list above to `fieldbus_map` present-values.

## Testing

Use **YABE** (Yet Another BACnet Explorer) or **VTS**: Who-Is → I-Am discovery, then
ReadPropertyMultiple of the object list and WriteProperty of the setpoints / mode.
