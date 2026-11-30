# BACnet/Modbus Thermostat — Engineering Specification

**Status:** Draft v0.2 (design spec, pre‑implementation)
**Target:** Espressif ESP32‑C6 (RISC‑V) — **confirmed**; 802.15.4/BLE radio unused (see §12)
**Lineage:** Fork of the Matter‑over‑Thread Thermostat. Reuses the pure control/sensing/UI
components unchanged; replaces the Matter‑over‑Thread connectivity layer with an RS‑485
fieldbus layer speaking **BACnet MS/TP** or **Modbus RTU**.

---

## 1. Product definition

A wired, DIY‑friendly commercial/light‑commercial **BAS thermostat**. It reads room
temperature + humidity from a Sensirion SHT40, is set locally with a rotary encoder +
buttons, shows status on an I²C OLED, and switches conventional 24 VAC HVAC loads
(W / Y / G / O·B) through relays — exactly as the Matter version does. The difference is
the northbound interface: instead of Matter over Thread, it is a **slave/server node on an
RS‑485 multidrop bus**, and a Building Management System (BMS) acts as the master/client.

The user selects, **on the device**, which protocol is active and its bus parameters:

- **Protocol:** BACnet MS/TP · Modbus RTU · (Off)
- **Bus params:** baud rate; and, per protocol, the device/slave address (and parity/stop
  bits for Modbus, MAC/Max‑Master for BACnet).

Only **one** protocol is active at a time — an RS‑485 segment runs a single protocol, so
this is a device‑wide mode, not a per‑link choice.

### Role on the bus — **confirmed**
- **Modbus RTU:** the thermostat is a **slave** (server). The BMS polls/writes it.
- **BACnet MS/TP:** the thermostat is a **server** (responds to the BMS's reads/writes,
  never initiates control), implemented at the MS/TP MAC layer as a **Master node** so it
  participates in token passing and answers Who‑Is with I‑Am (discoverable). A pure MS/TP
  Slave node remains a build‑time option but is not discoverable; Master is the default.

---

## 2. System architecture

```
                    ┌─────────────────────────── ESP32‑C6 ───────────────────────────┐
   RS‑485 A/B ──────┤ RS‑485 xcvr ── UART1 (TX/RX + DE/RE)                              │
   (shielded pair)  │                     │                                            │
                    │             ┌───────┴────────┐   fieldbus manager (protocol sel) │
                    │             │ modbus_rtu /   │◄──┤  binds ONE stack to UART1      │
                    │             │ bacnet_mstp    │   └──────────┬─────────────────────┘
                    │             └───────┬────────┘              │ reads/writes
   SHT40  ──I²C─────┤ shared I²C bus ─────┼── OLED (SSD1306)      ▼
   (0x44)           │                     │                 g_state (single source of truth)
                    │  rotary encoder ────┤                   ▲         ▲
   OLED (0x3C)      │  buttons (mode/fan/boot) ───────────────┘         │
                    │  relays W/Y/G/O·B + opt. multi‑speed fan ◄─ thermostat_core (control law)
                    └──────────────────────────────────────────────────────────────────┘
```

### Firmware layering

| Layer | Component | Origin |
|---|---|---|
| Control law (hysteresis, cycle protection, auto dead‑zone) | `thermostat_core` | **reused, unchanged** |
| Room sensor (temp + humidity, CRC, conversions) | `sht4x` | **reused, unchanged** |
| Presence (PIR / manual, vacancy timeout) | `occupancy` | **reused, unchanged** |
| OLED screen manager + 5×7 font | `ui_oled` | reused; **new Fieldbus settings screens** |
| On‑device string catalog (EN/FR/ES/DE) | `i18n` | reused; **new fieldbus strings** |
| Encoder / buttons / relays drivers | `rotary_encoder`, `button`, `relays` | **reused, unchanged** |
| **RS‑485 UART + direction control** | `rs485` *(new)* | new |
| **Modbus RTU slave** | `modbus_slave` *(new, wraps esp‑modbus)* | new |
| **BACnet MS/TP master node** | `bacnet_mstp` *(new, wraps bacnet‑stack)* | new |
| **Fieldbus manager** (protocol selection, binds a stack to the UART, maps objects↔state) | `app_fieldbus` *(new)* | new |
| App orchestration, NVS, Kconfig | `main` | adapted from the Matter version |

The clean split that made the Matter version host‑testable carries over: all decision logic
stays in pure components; the new protocol code is the only hardware‑bound surface, and the
**object/register ↔ `g_state` mapping is a pure function** (host‑testable).

---

## 3. RS‑485 hardware

| Item | Spec / recommendation |
|---|---|
| Transceiver | Half‑duplex 3.3 V RS‑485. **Isolated** strongly recommended for field installs (e.g. ADM2587E, ISO1410, or MAX14483 + MAX3485). Non‑isolated bench option: MAX3485 / THVD1450. |
| Direction control | `DE`+`/RE` tied together to one GPIO (driver enable), or an auto‑direction transceiver (THVD1450) to free a pin. |
| UART | **UART1** (UART0 stays the USB/console log). TX, RX, + DE GPIO. |
| Termination | 120 Ω across A/B at both physical ends of the segment only (DIP‑switch or jumper selectable on this node). |
| Fail‑safe bias | One set of pull‑up/pull‑down bias resistors per segment (jumper‑selectable here) so idle line is a defined mark. |
| Protection | TVS across A/B, series resistors optional; earth the shield at one end. |
| Connector | 3‑pos pluggable terminal block: **A (D+) / B (D−) / SC (signal common)**. Optionally a 5‑pos block adding 24 VAC in. |

**Baud rates:** 9600, 19200, 38400, 57600, 76800, 115200.
- Modbus RTU default: **19200, 8E1** (Modbus.org convention is even parity).
- BACnet MS/TP default: **38400, 8N1** (MS/TP is always 8 data bits, no parity, 1 stop; 76800 also common).

---

## 4. Shared serial layer (`rs485`)

- Owns UART1 and the DE GPIO; provides TX with correct pre/post‑transmission direction
  turnaround (assert DE, send, wait for last byte shifted out via TX‑done, release DE).
- Exactly **one** protocol stack binds to it at a time (the fieldbus manager enforces this).
- Reconfigurable baud/format at init; a protocol or baud change re‑inits the UART. Because
  BACnet MS/TP timing is sensitive, **changing protocol or baud triggers a clean reboot**
  (config persisted first) rather than a hot re‑init — simpler and safe. (Open decision 7.)

---

## 5. Modbus RTU slave

- Library: **esp‑modbus** (`espressif/esp-modbus`, Apache‑2.0) in RTU **slave** mode.
- Unit/slave address: **1–247**, default **1**.
- Framing: 8E1 default; 8N1 / 8N2 / 8O1 selectable. 3.5‑char inter‑frame per spec.
- Word order: big‑endian registers (Modbus standard); 32‑bit values (none in v1) would be
  hi‑word‑first.

### 5.1 Register map (v1 draft — addresses are 0‑based protocol addresses)

**Input Registers — FC 04, read‑only live data**

| Addr | Name | Type | Scale / units |
|---|---|---|---|
| 0 | Room temperature | int16 | 0.1 °C (235 = 23.5 °C) |
| 1 | Relative humidity | uint16 | 0.1 %RH (450 = 45.0 %) |
| 2 | Running state bitmap | uint16 | bit0 heat, bit1 cool, bit2 fan |
| 3 | Occupancy (resolved) | uint16 | 0 = Away, 1 = Home |
| 4 | Fault flags | uint16 | bit0 sensor fault |
| 5 | Active fan level | uint16 | 0 = off … 3 = high |
| 6 | Firmware version | uint16 | BCD (0x0100 = v1.0) |

**Holding Registers — FC 03 read / FC 06·16 write, setpoints + config**

| Addr | Name | Type | Scale / range |
|---|---|---|---|
| 0 | System mode | uint16 | 0 Off · 1 Heat · 2 Cool · 3 Auto · 4 Fan |
| 1 | Occupied heating setpoint | int16 | 0.1 °C, clamp 7.0–30.0 |
| 2 | Occupied cooling setpoint | int16 | 0.1 °C, clamp 16.0–32.0 |
| 3 | Unoccupied heating setpoint | int16 | 0.1 °C |
| 4 | Unoccupied cooling setpoint | int16 | 0.1 °C |
| 5 | Fan speed | uint16 | 0 Auto · 1 Low · 2 Med · 3 High |
| 6 | Deadband / hysteresis | uint16 | 0.1 °C |
| 7 | Display units | uint16 | 0 = °C, 1 = °F |
| 8 | Occupancy manual pref | uint16 | 0 = Away, 1 = Home |
| 9 | Occupancy source | uint16 | 0 = manual, 1 = sensor |

**Discrete Inputs — FC 02 (convenience mirror of running state)**

| Addr | Name |
|---|---|
| 0 | Heat call |
| 1 | Cool call |
| 2 | Fan status |
| 3 | Occupied |

Writes are range‑clamped to the same limits the UI enforces; illegal values return Modbus
exception 03 (Illegal Data Value). Bus address / baud are **not** writable over Modbus in
v1 (UI‑only), to avoid a client locking itself out. (Open decision 4.)

---

## 6. BACnet MS/TP (master node)

- Library: **bacnet‑stack** (bacnet.sourceforge.net / Steve Karg), MS/TP datalink bound to
  the `rs485` UART. **License caveat — see §13.**
- Node type: **MS/TP Master**. MAC address **0–127**, default **1**; `Max_Master` default
  **127**; `Max_Info_Frames` default **1**.
- Supported services (BIBBs, v1 target):
  - DM‑DDB‑B (Who‑Is / I‑Am), DM‑DOB‑B (Who‑Has / I‑Have)
  - DS‑RP‑B (ReadProperty), DS‑RPM‑B (ReadPropertyMultiple)
  - DS‑WP‑B (WriteProperty)
  - DM‑DCC‑B (DeviceCommunicationControl), DM‑RD‑B (ReinitializeDevice)
  - *Optional / phase 3:* DS‑COV‑B (change‑of‑value subscription)

### 6.1 Object list (v1 draft)

| Object | Inst | Name | Present_Value | Units / states | Access |
|---|---|---|---|---|---|
| Device | *Device_ID* | "BACnet/Modbus Thermostat" | — | — | R (writable name) |
| Analog Input | AI 0 | Room Temperature | float °C | degrees‑Celsius (62) | R |
| Analog Input | AI 1 | Relative Humidity | float % | percent (98) | R |
| Analog Value | AV 0 | Occupied Heat Setpoint | float °C | degrees‑Celsius | R/W |
| Analog Value | AV 1 | Occupied Cool Setpoint | float °C | degrees‑Celsius | R/W |
| Analog Value | AV 2 | Unoccupied Heat Setpoint | float °C | degrees‑Celsius | R/W |
| Analog Value | AV 3 | Unoccupied Cool Setpoint | float °C | degrees‑Celsius | R/W |
| Analog Value | AV 4 | Deadband | float °C | degrees‑Celsius | R/W |
| Multi‑state Value | MSV 0 | System Mode | 1–5 | Off/Heat/Cool/Auto/Fan | R/W |
| Multi‑state Value | MSV 1 | Fan Speed | 1–4 | Auto/Low/Med/High | R/W |
| Binary Value | BV 0 | Occupancy (Home/Away) | Active=Home | — | R/W |
| Binary Input | BI 0 | Heat Call | Active/Inactive | — | R |
| Binary Input | BI 1 | Cool Call | Active/Inactive | — | R |
| Binary Input | BI 2 | Fan Status | Active/Inactive | — | R |

- `Device_ID` (object instance 0–4194302) is user‑set in the UI; default from a
  compile‑time base + last 2 bytes of the MAC, so two out‑of‑box units don't collide.
- `Vendor_Identifier`: **development placeholder (0)**; a real ASHRAE‑assigned Vendor ID is
  required for production/interoperability listing — mirrors the Matter VID note. (Open decision 5.)
- Writable properties enforce the same clamps as the UI; out‑of‑range → Result(−) with
  error class PROPERTY / value‑out‑of‑range.

---

## 7. Protocol selection & UI

New settings submenu **FIELDBUS** (reached from the main settings menu). Rows are shown
conditionally on the selected protocol:

```
FIELDBUS
  PROTOCOL : BACNET | MODBUS | OFF
  BAUD     : 9600…115200
  — if MODBUS —
  ADDRESS  : 1…247
  PARITY   : NONE | EVEN | ODD
  STOP     : 1 | 2
  — if BACNET —
  DEVICE ID: 0…4194302
  MAC      : 0…127
  MAX MAST : 1…127
  APPLY & REBOOT >
```

- Values persist to NVS on change (debounced, as today).
- `APPLY & REBOOT` (or any protocol/baud change) persists config then restarts so the new
  bus settings take effect cleanly (§4).
- Home screen status bar gains a small **BUS** indicator: protocol + address, and a
  link/activity glyph (token seen / poll seen within N seconds).
- All new labels and value words go through `i18n` (EN/FR/ES/DE), ASCII, reusing the 5×7 font.

### New i18n strings
`FIELDBUS, PROTOCOL, BACNET, MODBUS, OFF, BAUD, ADDRESS, PARITY, STOPBITS, NONE, EVEN, ODD,
DEVICE ID, MAC, MAX MASTER, APPLY, REBOOT NEEDED, BUS`.

---

## 8. Configuration data model (NVS additions)

New fields in the persisted config (namespace unchanged, keys added):

| Field | Type | Default | Notes |
|---|---|---|---|
| `fb_protocol` | int | 1 (Modbus) | 0 Off · 1 Modbus · 2 BACnet |
| `fb_baud` | int | 19200 | one of the allowed rates |
| `fb_parity` | int | 2 (Even) | Modbus only: 0 N · 1 Odd · 2 Even |
| `fb_stop` | int | 1 | Modbus only |
| `mb_addr` | int | 1 | Modbus slave id 1–247 |
| `bac_dev_id` | int | auto | BACnet device instance |
| `bac_mac` | int | 1 | BACnet MS/TP MAC 0–127 |
| `bac_maxmaster` | int | 127 | BACnet Max_Master |

The existing thermostat config (mode, setpoints, deadband, units, fan, occupancy, language,
brightness, calibration) is unchanged.

---

## 9. Object/register ↔ state mapping (pure, host‑testable)

Both protocols are thin adapters over the **same** `g_state` fields, so a BMS sees identical
data whichever is active. The mapping is implemented as pure functions:

- `mb_read_reg(state, addr) -> uint16` / `mb_write_reg(state, addr, val) -> result`
- `bacnet_get_pv(state, obj_type, inst) -> value` / `bacnet_set_pv(...) -> result`

These contain the scaling (0.1 °C ↔ 0.01 °C internal c100, %RH, enum re‑basing: Modbus
0‑based vs BACnet 1‑based multistate) and the clamps, and are unit‑tested on the host with
no hardware — the same pattern as `thermostat_core`/`sht4x` today.

---

## 10. Hardware BOM additions (over the Matter version)

- RS‑485 transceiver (isolated preferred) + its isolated DC‑DC if isolated.
- 120 Ω termination resistor (+ jumper), bias resistor pair (+ jumper).
- TVS diode array on A/B; optional common‑mode choke.
- 3‑pos (A/B/SC) pluggable terminal block.
- **Removed vs Matter build:** nothing electrically required to remove; the 802.15.4/BLE
  radio simply goes unused (or pick a cheaper non‑radio MCU — §12).

---

## 11. Build / toolchain

- ESP‑IDF v5.2+ (same as today).
- Managed component: `espressif/esp-modbus`.
- Vendored component: `bacnet-stack` (MS/TP + the object types above), added as a local
  component with an IDF `CMakeLists.txt` wrapper.
- No Thread/Matter components — smaller image, no `fctry`/OTA‑for‑Matter concerns (a plain
  OTA partition layout is still fine).

---

## 12. MCU note

Thread/BLE are unused, so the 802.15.4 radio isn't needed, but:

- **ESP32‑C6 — confirmed.** Kept for parts/library/pinout commonality with the Matter
  version; the radio simply goes idle. (ESP32‑C3 was the cheaper radio‑less alternative but
  is not being pursued.)

Either way RS‑485 uses **UART1** and the console stays on UART0.

---

## 13. Licensing ⚠️

- `esp-modbus`: **Apache‑2.0** — compatible with this project's Apache‑2.0 license.
- `bacnet-stack`: **GPL‑2.0 with a linking exception** (the "eCos" / "GPL + exception" that
  permits linking the stack into otherwise‑non‑GPL firmware). This generally allows shipping
  closed or Apache‑licensed firmware linked against it, **but the exception terms must be
  reviewed and honored** (notably: changes *to the stack itself* remain GPL). Decision
  needed before vendoring — see open decision 6. (If GPL is unacceptable, alternatives:
  a cleaner‑licensed MS/TP implementation, or a commercial BACnet stack.)

---

## 14. Testing

- **Host unit tests** (no hardware), same harness as today: register encode/decode, BACnet
  present‑value get/set, scaling, clamps, enum re‑basing, config validation.
- **Device bring‑up:**
  - Modbus: `mbpoll` / `modpoll` against the register map; a USB‑RS485 dongle as master.
  - BACnet: YABE (Yet Another BACnet Explorer) or VTS — Who‑Is → I‑Am discovery, then
    ReadPropertyMultiple of the object list, WriteProperty of setpoints/mode.
- **Bus‑level:** verify DE turnaround on a scope (no bus contention), termination/bias,
  multi‑node token passing (BACnet) at the target baud.

---

## 15. Open decisions

**Decided:** ① MCU = **ESP32‑C6**. ③ BACnet = **server / MS/TP Master node**; Modbus =
**slave**.

Still open (need your input before/early in build):

2. **Isolation:** isolated RS‑485 (field‑grade, costlier) or non‑isolated (bench/dev)?
4. **Bus config over the wire:** keep address/baud UI‑only (safer), or also expose as
   writable Modbus holding regs / BACnet AVs?
5. **Vendor IDs:** placeholder for dev now; do you intend to register an ASHRAE BACnet
   Vendor ID (and Modbus is vendor‑free) for production?
6. **bacnet‑stack GPL‑with‑exception:** acceptable to vendor, or do you want a different
   BACnet stack / license?
7. **Protocol/baud change UX:** reboot‑to‑apply (simple, proposed) vs hot re‑init.
8. **Register map / object instance numbering:** does your BMS or existing point list
   dictate specific addresses/instances I should match instead of the draft above?

---

## 16. Roadmap

- **Phase 0 — this spec.**
- **Phase 1 — scaffold + Modbus RTU:** new repo, reuse the pure components, `rs485` UART
  layer, `modbus_slave` + register map, Fieldbus UI + NVS + i18n, host tests. (Flashable,
  Modbus‑functional.)
- **Phase 2 — BACnet MS/TP:** vendor `bacnet-stack`, `bacnet_mstp` datalink, device + object
  list, Who‑Is/RP/RPM/WP. (Both protocols selectable.)
- **Phase 3 — hardening:** COV, DeviceCommunicationControl, isolation/biasing guidance,
  interop testing (YABE/VTS, mbpoll), owner's guide + point‑list docs, certification notes.
