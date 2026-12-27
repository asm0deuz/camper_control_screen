# Phone access

```
I/O node --(TLS)--> hosted broker <--(TLS)-- Home Assistant at home --> iPhone app
```

The camper and your home both connect outwards to a small hosted MQTT broker. No port is
opened anywhere, and it works over 4G/5G. The camper only sends: its firmware subscribes to
nothing, so there is no way to control it from outside.

## 1. Broker

Choose a hosted MQTT broker with TLS on port 8883, a certificate from a public authority,
and rights per account. Create two accounts:

| Account | May publish | May subscribe |
|---|---|---|
| `camper` | `camper/#`, `homeassistant/+/camper/#` | nothing |
| `home` | nothing | `camper/#`, `homeassistant/+/camper/#` |

Use long random passwords. Put the broker address and the `camper` account in
`secrets.yaml`.

## 2. Home Assistant

Look at Settings > Devices & services first: **Home Assistant supports only one MQTT
connection.**

- **No MQTT yet:** add the MQTT integration with the broker address, port 8883, the `home`
  account and TLS. Switch off its birth and will messages, because `home` may not publish.
- **You already have a local broker** (often Mosquitto, for Zigbee): leave it as it is and
  let it fetch the camper's topics. For Mosquitto:

  ```
  connection camper
  address broker.example.com:8883
  bridge_capath /etc/ssl/certs
  remote_username home
  remote_password YOUR-PASSWORD
  topic camper/# in 1
  topic homeassistant/+/camper/# in 1
  notifications false
  ```

The device "Camper" then appears by itself, with an entity for every probe that is switched
on. A probe you switch off on the panel disappears.

## 3. Dashboard and alerts

- `homeassistant/dashboard.yaml`: create an empty dashboard and paste it in the raw
  configuration editor.
- `homeassistant/packages/camper.yaml`: copy to the `packages` folder of Home Assistant and
  set your phone's notify service in it.

Entity names follow from the probe names. Check them under the device "Camper" and correct
the files if they differ. These files have not been tried in a real Home Assistant yet.

## 4. iPhone

Install the official Home Assistant app. Away from home it needs Home Assistant Cloud or a
VPN to your home.

## Location

Off by default. After switching on "Send location" (GPS page), the camper appears on the
map. The company that runs the broker can technically see the position. Switching it off
deletes the stored position from the broker.
