# Updating

## First time: by USB

Later updates need no cable, but the first one does.

```
cp secrets.yaml.example secrets.yaml     # and fill it in
podman run --rm -it --security-opt label=disable --device /dev/ttyACM0 --group-add keep-groups \
  -v camper-esphome-cache:/root/.cache -v "$PWD:/config" ghcr.io/esphome/esphome:2026.12.2 \
  run io-node.yaml --device /dev/ttyACM0
```

Then the same with `screen.yaml`. Your user needs access to the serial port, on Fedora with
`sudo usermod -aG dialout $USER` and logging in again. TODO(survey): this command has not
been tried with a real board.

## From anywhere

The camper fetches updates itself; nothing connects to it.

1. Raise `version` in `io-node.yaml` or `screen.yaml`.
2. Run `./test.sh`, then `./tools/make-update.sh io-node` (or `screen`, `screen-v3`).
3. Copy both files from `.build/update/` to your private address.
4. On the panel: Settings > Updates. The I/O node also looks once a day by itself.

If a change concerns both, update the I/O node first.

### The private address

Any web server with HTTPS, a valid certificate and a user name and password. Put the full
address with the login in `secrets.yaml`:
`https://user:password@example.com/camper/io-node.json`

**Never use a public address or a GitHub release.** The firmware contains the Wi-Fi
password, the broker login and the Victron keys.

### Safety

- An update is refused while the pump runs or the leisure battery is low.
- New firmware is written next to the old one. If it does not start properly, the board goes
  back to the old one. TODO(survey): try this on the bench with a broken firmware.
- After 10 failed starts in a row, the board only offers the upload below, protected by its
  password.
- "Install automatically" is off by default. It is meant for updating while you are away,
  and applies to the I/O node only.

## Development upload, on the camper's Wi-Fi

Settings > Updates > Development upload restarts both boards and accepts uploads for
10 minutes, protected by `dev_upload_password`. They then restart again, which closes the
port. In normal use nothing listens on the network.
