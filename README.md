# Camper control panel (Hymer E700)

Replaces the Schaudt control panel of a Hymer E700 with a 4" touch screen. The Schaudt
EBL 105-2 stays: it keeps the fuses, the charger and the relays.

The panel shows both batteries, fresh and waste water, gas (Mopeka), Victron SmartSolar,
Orion Smart and Phoenix, inside and outside temperature, graphs, date and time, and the
GPS position. Home Assistant at home shows the same data on a phone.

![Home page of the simulator](docs/images/home.png)

**Status: the software compiles and its logic is tested, but nothing has run on real
hardware yet.** Search the project for `TODO(survey)` to see what must be measured first.

## Two boards

| Board | File | Job |
|---|---|---|
| I/O node, always on | `io-node.yaml` | Reads all probes, keeps the history, watches alarms, sends data to the phone |
| Screen, sleeps when unused | `screen.yaml` (revision V4), `screen-v3.yaml` (V1 to V3) | Shows the pages, sends commands over RS485 |

The 12V main is switched only by a physical button. The boards show its state and have no
way to change it.

## Commands

Only `podman` is needed.

| Command | Does |
|---|---|
| `./test.sh` | Unit tests, then compiles all firmware (about 1 minute; longer the first time) |
| `./test.sh --unit` | Unit tests only |
| `./test.sh --coverage` | Unit tests with coverage |
| `./test.sh --screenshots` | Draws every page with simulated probes to `.build/screenshots/` |
| `./tools/make-update.sh io-node` | Prepares an update to download from the camper |

Before the first upload, copy `secrets.yaml.example` to `secrets.yaml` and fill it in.
Built firmware contains those passwords: never publish it.

## Where things are

| Path | Contents |
|---|---|
| `components/camper_core/` | All decisions and calculations, without hardware. Unit tested |
| `components/camper_io/` | Connects the core to the I/O node's hardware |
| `components/camper_ui/`, `camper_screen/` | The pages, and the screen node's hardware |
| `components/camper_upload/` | Keeps the development upload port closed |
| `components/camper_sim/` | Simulated camper for the screenshots |
| `packages/`, `packages/probes/` | Pins and settings, one file per probe |
| `tests/` | Unit tests |
| `homeassistant/` | Dashboard and alerts for the phone |
| `hardware/` | 3D-printed parts |

## Guides

- [EBL plug and survey](docs/ebl-pinout.md): what to measure before connecting anything
- [Wiring](docs/wiring.md)
- [Adding a probe](docs/adding-a-probe.md)
- [Phone access](docs/phone-access.md)
- [Updating](docs/updating.md)
- [Modbus registers](docs/modbus-map.md)

The Victron decoder (`esphome-victron_ble`, downloaded during the build) is GPL-3.0.
