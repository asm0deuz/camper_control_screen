# Modbus registers

RS485, 115200 baud, 8N1. The I/O node is server number 1, the screen is the client. The
layout is defined in `components/camper_core/protocol.h`; that file wins if they differ.
Numbers of 32 bits take two registers, high half first. Values are in 0.001 of the unit,
positions in 0.0000001 degree.

| Address | Registers | Contents |
|---|---|---|
| 0x0000 | 26 | Overview, see below |
| 0x0100 | 6 per channel | Status, age in s, value (2), correction (2) |
| 0x0400 | 21 per channel | Key, quantity and role, flags, probe name (10), channel name (8) |
| 0x0A00 | 2 per setting | Settings, in the order of `SettingId` |
| 0x0C00 | 4, write only | Command, argument a, argument b (2) |
| 0x1000 | 8, then 3 per point | Selected graph: key, range, number of points, end time (2); then average, minimum, maximum |

## Overview

| Register | Contents |
|---|---|
| 0 | 0xCA47, to recognise the I/O node |
| 1 | Protocol version, now 1 |
| 2 | Changes when a probe is switched on or off |
| 3 | Number of channels |
| 4 | Flags: 0 main on, 1 main known, 2 pump feature, 3 pump on, 4 low-battery saving, 5 Wi-Fi, 6 broker, 7 upload open |
| 5 | Alarms: 0 battery low, 1 waste full, 2 gas low, 3 frost |
| 6-7 | Time, UTC, 0 = unknown |
| 8 | Seconds until the pump stops |
| 9 | Update: 0 none, 1 available, 2 installing, 3 failed, 4 refused |
| 10-17 | Firmware version |
| 18-25 | Version of the available update |

## Commands

1 probe on/off, 2 correction, 3 setting, 4 pump, 5 screen sleeps, 6 select graph, 7 set the
time, 8 power preset, 9 restore defaults, 10 look for update, 11 install update,
12 development upload, 13 read all probes now.

The I/O node checks every command itself and answers with an error if it is not allowed,
such as a pump command while the pump feature is off.

**Changing the layout:** increase `PROTOCOL_VERSION` for every change an older node would
misread. The screen then shows that the versions differ instead of wrong values.
