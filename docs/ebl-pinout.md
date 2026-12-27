# EBL 105-2: panel plug and survey

From the Schaudt drawing of 19.01.1995 (art. 911.189). **Nothing here has been measured
yet.** Fill in the tables below before connecting anything.

## Panel plug, 8 pins

| Pin | Label | Meaning | New connection |
|---|---|---|---|
| 1 | 12V Ein | Main relay, "on" coil | Physical button, "on" side |
| 2 | 12V Aus | Main relay, "off" coil | Physical button, "off" side |
| 3 | Shunt Batt. | Shunt, battery side | INA226 IN+, through a fuse |
| 4 | Shunt Verbr. | Shunt, consumer side | INA226 IN-, through a fuse |
| 5 | 12V-Kontrolle | Output of the main relay | Divider to GPIO10, through a fuse |
| 6 | Batt.1 | Starter battery | Divider to ADS1115 A1, through a fuse |
| 7 | Fühler B2 | Leisure battery | Divider to ADS1115 A0, through a fuse |
| 8 | Minus | Minus | Minus of both boards |

- Pins 1 and 2 are switched to **minus** by the button. Never put 12 V on them.
- Pins 3, 4, 5 and 6 are only protected by 30 A fuses. Fit a small fuse (for example
  250 mA) in each wire, right at the plug.
- Do not open the EBL: it contains 230 V parts.

## Survey

| # | Check | Expected | Measured |
|---|---|---|---|
| 1 | Label on the EBL | EBL 105-2, 911.189 | |
| 2 | Panel unplugged: pins 1 and 2 to minus | Battery voltage | |
| 3 | Old switch pulls pin 1 or 2 low only briefly | Yes | |
| 4 | 12V stays on or off after releasing the switch | Yes | |
| 5 | Pin 5 follows the main | 12 V / 0 V | |
| 6 | Coil current of pins 1 and 2 | | |
| 7 | mV between pins 3 and 4, with the current from a clamp meter | Below 80 mV at full load | |
| 8 | Anything on the pump output (block A, 13+/10-) | Nothing | |
| 9 | Free 12 V output for the boards (block B, 11+/8-), on while the main is off | Yes | |
| 10 | 70 A split-charge relay still active with the Orion fitted | Should be disabled | |

**Check 10 matters:** if that relay still joins both batteries while the engine runs, the
Orion's output can flow back to its own input.

### Values to enter

| Value | Where |
|---|---|
| Shunt: mV of check 7 divided by A = milliohm | `shunt_mohm` in `packages/probes/ebl-current.yaml` |
| Temperature probes: ohm in ice water, at room temperature and at about 40 °C | `temperature_points` in `packages/probes/temperature.yaml` |
| Voltage that the old panel puts on those probes | Only a check |
| Height of the gas when full and empty | `packages/probes/mopeka.yaml` |

### Dimensions for the printed parts

See [hardware/README.md](../hardware/README.md).
