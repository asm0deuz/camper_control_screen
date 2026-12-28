# Camper control panel (Hymer E700)

Replaces the Schaudt control panel of a Hymer E700 with a 5" touch screen. The Schaudt
EBL 105-2 stays: it keeps the fuses, the charger and the relays.

The panel shows both batteries, the PowerUrus battery's own level and current, fresh and waste water, gas (Mopeka), Victron SmartSolar,
Orion Smart and Phoenix, inside and outside temperature, graphs, date and time, and the
GPS position. Home Assistant at home shows the same data on a phone.

![Home page, drawn from the real display commands](docs/images/home.png)

**Status: the software compiles and its logic is tested, but nothing has run on real
hardware yet.** Search the project for `TODO(survey)` to see what must be measured first.

## Hardware

| Part | Job |
|---|---|
| ESP32-S3-DevKitC-1 N16R8, always on (`camper.yaml`) | Reads all probes, keeps the history, watches alarms, draws the pages, sends data to the phone |
| Nextion NX8048K050, sleeps when unused | Shows what the ESP32 draws, reports touches, keeps the time during a power cut |

The display needs a small file that you make once: see [nextion/](nextion/README.md).

The 12V main is switched only by a physical button. The panel shows its state and has no
way to change it.

## Commands

Only `podman` is needed.

| Command | Does |
|---|---|
| `./test.sh` | Unit tests, page pictures, then compiles the firmware (about 1 minute; longer the first time) |
| `./test.sh --unit` | Unit tests only |
| `./test.sh --coverage` | Unit tests with coverage |
| `./test.sh --screenshots` | Draws every page with simulated probes to `.build/screenshots/`, and checks that all text fits |
| `./tools/make-update.sh` | Prepares an update to download from the camper |

Before the first upload, copy `secrets.yaml.example` to `secrets.yaml` and fill it in.
Built firmware contains those passwords: never publish it.

The Wi-Fi network is chosen on the panel, which asks for it at the first start. Change it
in Settings > Wi-Fi. A new network is only kept if it works; otherwise the panel returns to
the old one after 45 seconds. Networks that only use 5 GHz are not listed, because the
ESP32 cannot use them. The network is kept when new firmware is installed.

## Where things are

| Path | Contents |
|---|---|
| `components/camper_core/` | All decisions, calculations and pages, without hardware. Unit tested |
| `components/camper_io/` | Connects the core to the hardware |
| `components/camper_roypow/` | Connects to the PowerUrus battery |
| `components/camper_upload/` | Keeps the development upload port closed |
| `components/camper_wifi/` | Remembers the Wi-Fi network chosen on the panel |
| `packages/`, `packages/probes/` | Pins and settings, one file per probe |
| `nextion/` | How to make the file for the display |
| `tests/` | Unit tests, a simulated display and the page pictures |
| `homeassistant/` | Dashboard and alerts for the phone |
| `hardware/` | 3D-printed parts |

## Guides

- [EBL plug and survey](docs/ebl-pinout.md): what to measure before connecting anything
- [Wiring](docs/wiring.md)
- [File for the display](nextion/README.md)
- [Adding a probe](docs/adding-a-probe.md)
- [Phone access](docs/phone-access.md)
- [Updating](docs/updating.md)

The Victron decoder (`esphome-victron_ble`, downloaded during the build) is GPL-3.0.
