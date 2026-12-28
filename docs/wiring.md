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
| 4 | Fresh water signal | Votronic electrode, see below |
| 5, 6, 7, 2 | Waste water contacts 25, 50, 75, 100 % | See below |
| 40, 41 | Waste water common wire, drive | |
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

### Fresh water: Votronic tank electrode 12-24 K

| Wire | Function | Goes to |
|---|---|---|
| White | Supply, 7 to 32 V, 4 to 7 mA | 12 V of the panel, after the 1 A fuse. **Not** 5 V or 3.3 V |
| Green | Signal, 0 to 2.2 V | GPIO4, through the resistors below |
| Brown | Minus | Minus of the panel |

```
green --- 10k --+-- GPIO4
                +-- 1M ---- 3.3 V    makes a broken wire a fault instead of "empty"
                +-- 100 nF - minus
```

- The 10 k resistor protects the board if the signal ever carries 12 V. The Votronic manual
  suggests touching the green wire to plus as a test: do not do that here.
- Disconnect any Votronic tank display from this electrode.
- Set the tank height on the electrode. For the best result, fill the tank and turn the
  adjuster until the panel has only just reached 100 %. Press "Read tanks every" down to
  1 min in Settings > Power while adjusting.
- TODO(survey): pull the green wire off once and check that the panel shows a fault, and
  that an empty tank shows about 0 %.

Source: [Votronic manual 5543](https://www.votronic.de/tankgeber/tankelektrode-14-24-k-und-15-50-k/), 01/2026.

### Waste water: four contacts at 25, 50, 75 and 100 %

```
GPIO40 (common) --- 1k --- common wire
each contact    --- 1k --+-- its own pin: GPIO5, 6, 7, 2 from the lowest to the highest
                         +-- 47k --- GPIO41 (drive), the same for all four
```

The board sends two short pulses in opposite directions, so the contacts do not corrode.
Disconnect the old display from this probe: both circuits would interfere.

**TODO(survey): do not connect this probe yet.** The tank has 4 rods in its side, and the old
panel sends 12 V through the water. It is not known where that current returns. Unplug the
old display, count the wires, check that no wire carries a voltage, then measure the
resistance between the lowest rod and the camper's minus with some water in the tank:

| Found | Shows | To do |
|---|---|---|
| A separate fifth wire is the common one | 0, 25, 50, 75, 100 % | Nothing: the circuit above |
| The lowest rod is the common one | 0, 33, 67, 100 % | Lowest rod to GPIO40; keep only three `contacts` in `packages/probes/waste-tank.yaml` |
| The water is connected to minus | 0, 25, 50, 75, 100 % | Change circuit and code first: this one would always show 0 % |

If a high contact is wet while a lower one is dry, the panel shows "Check wiring" instead of
a level. Dirt on a contact can cause this too: rinse the tank.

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
