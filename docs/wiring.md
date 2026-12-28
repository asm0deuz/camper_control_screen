# Wiring

Disconnect both batteries, the solar panel and 230 V before working on this. Keep the
original harness whole: build an adapter lead with a matching plug, so that the old panel
can always go back.

## Power

One cable from the EBL, block B "Grundlicht/Trittstufe" (11+/8-), through a **1 A fuse**.
That output does not pass the main relay, so the panel keeps running while the 12V main is
off. Do not use pins 3, 4 or 7 of the panel plug as a supply: it would falsify the
measurements. ESP32 and display both run on 5 V: use one 12 V to 5 V converter of **at
least 2 A** with a low idle current.

## 12V button

A spring-return on/off/on rocker: common to minus (pin 8), one side to pin 1, the other to
pin 2. It has no connection to the electronics. Test it first, with the panel unpowered.

## ESP32-S3-DevKitC-1 N16R8

| GPIO | Goes to | Notes |
|---|---|---|
| 4, 5, 6 | Fresh water rods 1/3, 2/3, full | See below |
| 38, 39 | Fresh water common rod, drive | |
| 7 | Waste water, second screw | |
| 40, 41 | Waste water first screw, drive | |
| 8, 9 | I2C data, clock | ADS1115 (0x48), INA226 (0x40), 3.3 V |
| 10 | Plug pin 5 | 100 k to the plug, 27 k to minus |
| 11 | Pump switch, optional | 10 k to minus. Not fitted today |
| 12 | Active buzzer | Through a transistor |
| 15, 16 | GPS: its RX, its TX | |
| 17, 18 | Display: its RX, its TX | See below |

### Analog inputs (ADS1115)

| Input | Signal | Circuit |
|---|---|---|
| A0 | Leisure battery, plug pin 7 | 100 k to the plug, 22 k to minus |
| A1 | Starter battery, plug pin 6 | 100 k to the plug, 22 k to minus |
| A2 | Inside temperature | Probe to minus, 10 k (1%) to 3.3 V |
| A3 | Outside temperature | Probe to minus, 10 k (1%) to 3.3 V |

Put 100 nF from each input to minus, and a surge protection diode on the 12 V supply.

### Tank probes

```
common pin --- 1k --- rod 0 (common)
rod n      --- 1k --+-- ADC pin
                    +-- 47k --- drive pin
```

The board sends two short pulses in opposite directions, so the rods do not corrode.
Disconnect the CBE MT214 display from the probes: both circuits would interfere.

## Nextion display

| Display wire | Goes to |
|---|---|
| Red, +5V | 5 V of the converter, directly and not through the ESP32 board |
| Black, GND | Minus of the converter, together with minus of the ESP32 |
| Yellow, RX | GPIO17 |
| Blue, TX | GPIO18 |

Follow the names printed on the display if the colours differ. Both sides use 3.3 V signals,
so nothing goes in between. Keep the cable short, up to about 30 cm. Mount the ESP32 so that
its antenna does not lie flat against the metal back of the display.

According to the maker the display uses about 410 mA at full brightness and 15 mA asleep, at
5 V. Put a CR1220 battery in its holder for the clock, and load its file first:
[nextion/README.md](../nextion/README.md).

## PowerUrus battery (Bluetooth)

No wires. It only needs the battery's Bluetooth address in `secrets.yaml` as `powerurus_mac`.
Close the RoyPow fish app everywhere, stand next to the battery, and either:

- on a Linux laptop, run `bluetoothctl --timeout 30 scan on`, or
- on an Android phone, use the app nRF Connect.

Look for a name starting with S12, B12, S24, B24 or UT, sometimes with a space in front. An
iPhone does not show addresses. TODO(survey): confirm the name and all values on the real
battery; other PowerUrus models may use different messages.

The battery accepts one connection at a time. If the panel shows no values, check that no
phone is connected. While the display is on, the panel stays connected to show live values,
so the app can only connect after the display has turned off. To use the app at any time,
switch the probe off in Settings > Probes.

## Optional pump

Not fitted. It would need a protected high-side MOSFET switch in the feed of EBL block A,
13+/10-, controlled by GPIO11, and a bypass switch across it. Enable it in Settings >
Features only when that hardware is present.
