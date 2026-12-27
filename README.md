# MeshCore: hpaslar's fork

Unofficial [MeshCore](https://github.com/meshcore-dev/MeshCore) builds for Heltec boards. This page covers only what this
fork changes. For everything else, see the [official project](https://github.com/meshcore-dev/MeshCore) and its
[documentation](https://docs.meshcore.io).

| Build | Boards | What it adds | Get it |
|---|---|---|---|
| **Repeater + observer with firewall (v1.19)** (experimental) | Heltec V4 (OLED) | Firewall, config page that opens by itself, browser updates | [Download](https://github.com/hpaslar/MeshCore/releases/tag/observer-firewall-v1.19.0) · [Instructions](https://github.com/hpaslar/MeshCore/blob/observer-firewall-1.19/FIREWALL.md) · [Code](https://github.com/hpaslar/MeshCore/tree/observer-firewall-1.19) |
| Repeater + observer with firewall (v1.18) | Heltec V4 (OLED) | Same as above, on the older v1.18 base | [Download](https://github.com/hpaslar/MeshCore/releases/tag/observer-firewall-v1.18.0) · [Instructions](https://github.com/hpaslar/MeshCore/blob/observer-firewall/FIREWALL.md) · [Code](https://github.com/hpaslar/MeshCore/tree/observer-firewall) |
| Repeater with firewall (no WiFi) | Seeed XIAO nRF52840 | Firewall only; no config page, OTA or MQTT observer (no WiFi on this board) | [Download](https://github.com/hpaslar/MeshCore/releases/tag/observer-firewall-v1.19.0-xiao-nrf52) · [Instructions](https://github.com/hpaslar/MeshCore/blob/observer-firewall-1.19/FIREWALL.md#seeed-xiao-nrf52840-build-firewall-only) · [Code](https://github.com/hpaslar/MeshCore/tree/observer-firewall-1.19) |
| **Companion with web update** | Heltec V4 (OLED), Heltec V3 | Browser updates over WiFi | [Download and instructions](https://github.com/hpaslar/MeshCore/releases/tag/companion-v1.19.0-ota) · [Code](https://github.com/hpaslar/MeshCore/tree/companion-ota) |

## Repeater + observer with firewall

Based on [agessaman/MeshCore](https://github.com/agessaman/MeshCore)'s `release/observer-1.19.0` branch, which adds the
MQTT observer.

- **Firewall:** choose which packets your repeater retransmits. Block them, or limit the airtime each sender can use.
- **Config page that opens by itself:** manage the node over WiFi even if its radio stops hearing.
- **Browser updates:** send `start ota` from the config page and upload the new file.

For example, this limits each sender to 2 seconds of flooded requests every 10 minutes:

```text
fw add type=req route=flood limit=2/10
```

This exact build has not been tested on a board yet. It starts on the São Paulo radio preset (923.125 MHz, 62.5 kHz,
SF8, CR 4/8), so check the [instructions](https://github.com/hpaslar/MeshCore/blob/observer-firewall-1.19/FIREWALL.md)
before flashing.

## Companion with web update

Official MeshCore companion v1.19.0 (Bluetooth + WiFi) with one addition: the `start ota` command.

1. Send `start ota` in the companion's CLI.
2. Open `http://DEVICE-IP/update`, or join the `MeshCore-OTA` WiFi network and open `http://192.168.4.1/update`.
3. Upload the `.bin` file **without** `merged`, then restart the device.

## Before you flash

- Use only the file made for your exact board.
- Files with `merged` in the name are full images: they erase the node's name, keys and settings.
- The first install needs a USB cable. Keep one at hand in case an update fails.
- The update page has no password while it is open.

## License

MIT, the same as MeshCore. See [license.txt](./license.txt).
