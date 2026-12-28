# Adding a probe

Screen, graphs, alarms and phone all work from the list of probes. A new probe
needs no change in any of them.

## A type that ESPHome supports

Example: a DS18B20 thermometer in the fridge.

1. Create `packages/probes/fridge.yaml`:

   ```yaml
   # fridge.yaml - probe 12: DS18B20 thermometer in the fridge, on GPIO13 with
   # 4.7 kOhm to 3.3 V.

   one_wire:
     - platform: gpio
       id: fridge_bus
       pin: GPIO13

   sensor:
     - platform: dallas_temp
       id: fridge_temperature
       one_wire_id: fridge_bus
       update_interval: never  # read by camper_io, see `schedule`

   camper_io:
     probes:
       - number: 12
         name: Fridge
         schedule: fast
         poll: [fridge_temperature]
         channels:
           - {name: Fridge, quantity: temperature, min: -30, max: 50, on_home: true, sensor: fridge_temperature}
   ```

2. Add it to `packages:` in `camper.yaml`:

   ```yaml
   fridge: !include packages/probes/fridge.yaml
   ```

3. Run `./test.sh`, raise `version` and install the update.

### The fields

| Field | Meaning |
|---|---|
| `number` | 1 to 31. **Never reuse one:** settings and history are stored under it. In use: 1 to 11 |
| `name` | At most 19 characters (a channel: 15) |
| `schedule` | Which interval of Settings > Power to follow: `fast` (wired probes, 10 s by default), `tank`, `bluetooth`, `gas` (a Bluetooth gas sensor) or `gps` |
| `poll` | Components to read at that moment. Leave out for sensors that send by themselves |
| `quantity` | `voltage`, `current`, `power`, `energy`, `temperature`, `level`, `contact`, `state`, `speed`, `altitude`, `count`, `charge` (Ah), `duration` (h) |
| `role` | Optional: what alarms look for, such as `leisure_voltage`. Only one probe per role |
| `min`, `max` | A value outside is shown as a fault. Choose them so that a broken wire falls outside |
| `on_home` | Show a tile on the home page |
| `history` | Record for the graphs, on by default |

At most 8 channels per probe.

## A new kind of measurement

Put the calculation in `components/camper_core/sensors.h` as a function without hardware
access, with a test in `tests/`. Then use it in a `filters:` lambda, as in
`packages/probes/temperature.yaml`.

If a probe needs its own timing or control, write a class that implements `Probe` from
`components/camper_core/probe.h` and add it to the shared tests in `tests/test_probes.cpp`,
which every probe type must pass. A Bluetooth device that must be connected to is a further
case: `components/camper_roypow` is the example.

## A new quantity

Append it to `Quantity` in `probe.h`, with its unit, decimals and `history_scale()`, and to
the list in `components/camper_io/__init__.py`.
