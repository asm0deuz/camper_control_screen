# Wiring

Disconnect both batteries, the solar panel and 230 V before working on this. Keep the
original harness whole: build an adapter lead with a matching plug, so that the old panel
can always go back.

## Power

One cable from the EBL, block B "Grundlicht/Trittstufe" (11+/8-), through a **1 A fuse**.
That output does not pass the main relay, so the boards keep running while the 12V main is
off. Do not use pins 3, 4 or 7 of the panel plug as a supply: it would falsify the
measurements. The screen takes 7 to 36 V directly; the I/O node needs a 12 V to 5 V
converter with a low idle current.

## 12V button

A spring-return on/off/on rocker: common to minus (pin 8), one side to pin 1, the other to
pin 2. It has no connection to either board. Test it first, with both boards unpowered.

## I/O node (ESP32-S3-DevKitC-1 N16R8)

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
| 17, 18, 21 | RS485: DI, RO, DE and RE together | 3.3 V transceiver |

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

## RS485 between the boards

A to A, B to B, and minus to minus, with twisted wire. 120 ohm at both ends if the cable is
longer than a few metres. If the screen says "No connection to the I/O board", swap A and
B first, then `tx_pin` and `rx_pin` in `packages/screen-common.yaml`.

## Optional pump

Not fitted. It would need a protected high-side MOSFET switch in the feed of EBL block A,
13+/10-, controlled by GPIO11, and a bypass switch across it. Enable it in Settings >
Features only when that hardware is present.
