# Modbus RTU register map

The thermostat is a **Modbus RTU slave** (server). A BMS master polls/writes it. Addresses
below are **0-based protocol addresses**. Framing default **8E1** (N/E/O selectable), baud
9600–115200. Registers are big-endian (Modbus standard). Scaling and clamps are implemented
in the pure `fieldbus_map` component and are host-tested (`test_fieldbus_map`).

Slave address 1–247 (default 1), baud, and parity are set on the device (Settings → FIELDBUS),
**not** writable over the wire (so a client can't lock itself out).

## Input Registers — FC 04 (read-only live data)

| Addr | Name | Type | Scale / units |
|---|---|---|---|
| 0 | Room temperature | int16 | 0.1 °C (235 = 23.5 °C) |
| 1 | Relative humidity | uint16 | 0.1 %RH (450 = 45.0 %); 0 if sensor invalid |
| 2 | Running state bitmap | uint16 | bit0 heat · bit1 cool · bit2 fan |
| 3 | Occupancy (resolved) | uint16 | 0 = Away, 1 = Home |
| 4 | Fault flags | uint16 | bit0 = sensor fault |
| 5 | Active fan level | uint16 | 0 = off … 3 = high |
| 6 | Firmware version | uint16 | BCD (0x0100 = v1.0) |

## Holding Registers — FC 03 read / FC 06·16 write (setpoints + config)

| Addr | Name | Type | Scale / range |
|---|---|---|---|
| 0 | System mode | uint16 | 0 Off · 1 Heat · 2 Cool · 3 Auto · 4 Fan |
| 1 | Occupied heating setpoint | int16 | 0.1 °C, clamp 7.0–30.0 |
| 2 | Occupied cooling setpoint | int16 | 0.1 °C, clamp 16.0–32.0 |
| 3 | Unoccupied heating setpoint | int16 | 0.1 °C, clamp 7.0–30.0 |
| 4 | Unoccupied cooling setpoint | int16 | 0.1 °C, clamp 16.0–32.0 |
| 5 | Fan speed | uint16 | 0 Auto · 1 Low · 2 Med · 3 High |
| 6 | Deadband / hysteresis | uint16 | 0.1 °C, 0–10.0 |
| 7 | Display units | uint16 | 0 = °C, 1 = °F |
| 8 | Occupancy manual pref | uint16 | 0 = Away, 1 = Home |
| 9 | Occupancy source | uint16 | 0 = manual, 1 = sensor |

Writes are range-clamped; an out-of-range *enum* (mode, fan) returns Modbus exception 03
(Illegal Data Value). Setpoint writes outside the limits are clamped to the nearest limit.

## Discrete Inputs — FC 02 (convenience mirror of running state)

| Addr | Name |
|---|---|
| 0 | Heat call |
| 1 | Cool call |
| 2 | Fan status |
| 3 | Occupied |

## Testing

```bash
# with the device on an RS-485 dongle as /dev/ttyUSB0, slave id 1, 19200 8E1:
mbpoll -m rtu -a 1 -b 19200 -P even -t 3 -r 1 -c 10 /dev/ttyUSB0   # read holding
mbpoll -m rtu -a 1 -b 19200 -P even -t 4 -r 1 -c 7  /dev/ttyUSB0   # read input
mbpoll -m rtu -a 1 -b 19200 -P even -t 3 -r 2 /dev/ttyUSB0 215     # write heat sp 21.5C
```
