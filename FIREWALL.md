# Repeater firewall, self-opening config page and web update

This branch adds three things to the MeshCore **repeater + MQTT observer** firmware:

1. **Forwarding firewall**: rules that decide which packets this repeater retransmits.
2. **Config page that opens by itself** on your local network, so you can still manage a node whose radio stopped hearing.
3. **`start ota` from the config page**: update the firmware from a browser, without USB or radio access.

It is based on [agessaman/MeshCore](https://github.com/agessaman/MeshCore)'s `release/observer-1.19.0` branch (v1.19.0), a
fork of [meshcore-dev/MeshCore](https://github.com/meshcore-dev/MeshCore). This is an unofficial build. Please don't
report its problems to those projects.

> A v1.18.0 build of this same firewall also exists, on the
> [`observer-firewall`](https://github.com/hpaslar/MeshCore/tree/observer-firewall) branch.

## Status: experimental

| Part | Tested so far |
|---|---|
| Firewall rule logic | Unit tests on a PC (`test/test_firewall`) |
| Firewall build on hardware | An earlier build ran on a Heltec V4.3, **with no rules configured** |
| Rules on live radio traffic | **Not tested yet** |
| Self-opening page, `start ota` from the page | Compiles; **not tested on a board yet** |
| Xiao nRF52840 build | Compiles; **not tested on a board yet** |

Keep USB access to the board for the first install and the first web update. If an image doesn't boot, USB is the only
way back.

## Supported board

Prebuilt files are for the **Heltec WiFi LoRa 32 V4 (OLED)** only. Don't flash them on a V3 or any other board.

The build starts on the preset used in São Paulo, Brazil: **923.125 MHz, 62.5 kHz, SF8, CR 4/8**. If your network uses
other settings, change them before you connect to the mesh (see step 3 below). You are responsible for following your
local radio rules.

### Seeed XIAO nRF52840 build (firewall only)

A separate prebuilt file is also offered for the **Seeed XIAO nRF52840** repeater. This board has no WiFi, so it only
gets the **firewall**: there is no config page, no browser update, and no MQTT observer. Everything else in this
document (firewall commands, rule syntax, examples) is the same.

Flash it with [adafruit-nrfutil](https://pypi.org/project/adafruit-nrfutil/):

```bash
pip install adafruit-nrfutil
adafruit-nrfutil --verbose dfu serial --package xiao_nrf52_repeater.zip -p YOUR-SERIAL-PORT -b 115200 --singlebank --touch 1200
```

Replace `YOUR-SERIAL-PORT` with the board's serial port, such as `/dev/ttyACM0` or `COM5`. After flashing, set the
radio and admin password the same way as in [First setup](#first-setup), over a serial console.

## Install

Download from the [Releases page](https://github.com/hpaslar/MeshCore/releases):

| File | Use it for |
|---|---|
| `...-merged.bin` | A new board, or a clean start, over USB |
| `....bin` (without `merged`) | Updating a board that already runs this observer firmware |

**Always connect an antenna before powering the board.**

### New board (erases everything)

You need Python and `esptool` (`pip install esptool`). Replace `PORT` with your serial port, such as `COM5`,
`/dev/ttyACM0` or `/dev/cu.usbmodem101`, and `FILE` with the name of the file you downloaded.

```bash
esptool.py --chip esp32s3 --port PORT erase_flash
```

```bash
esptool.py --chip esp32s3 --port PORT write_flash 0x0 FILE-merged.bin
```

This deletes the node's name, keys and settings. The board starts with a new identity.

If the board isn't found, hold `BOOT` (`PRG`), press and release `RST`, then release `BOOT` and try again.

### Update over USB (keeps settings)

Only for a board that was installed over USB with this observer firmware and never updated over WiFi:

```bash
esptool.py --chip esp32s3 --port PORT write_flash 0x10000 FILE.bin
```

A board that was updated over WiFi may be running from its second firmware slot. In that case, update it over WiFi again.

## First setup

Open a serial console at **115200 baud** and send these commands one at a time, with your own values:

1. Change the admin password. The factory password is `password`, and **the config page will not open by itself until you
   change it**.

   ```text
   password YOUR-NEW-PASSWORD
   ```

2. Set the name and WiFi:

   ```text
   set name MY-REPEATER
   set wifi.ssid YOUR-WIFI
   set wifi.pwd YOUR-WIFI-PASSWORD
   ```

3. If you are not on the São Paulo preset, set your radio (frequency MHz, bandwidth kHz, SF, CR):

   ```text
   set radio 910.525,62.5,7,5
   ```

4. Restart:

   ```text
   reboot
   ```

For MQTT brokers and the other observer settings, see [MQTT_IMPLEMENTATION.md](./MQTT_IMPLEMENTATION.md).

## Config page

About 20 seconds after the board starts and joins WiFi, open `http://BOARD-IP/` and sign in with the admin password.
It has a **CLI** tab where every command in this document works.

| Command | Effect |
|---|---|
| `stop webconfig` | Closes the page until the next restart |
| `start webconfig` | Opens it again |

The page uses plain HTTP. Use it only on a network you trust, and **never expose port 80 to the internet**.

To build without the self-opening page, remove `-DWEBCONFIG_AUTO_LAN=1` from the environment in
`variants/heltec_v4/platformio.ini`.

## Update from the browser

1. In the page's CLI tab, send `start ota`. The page closes by itself.
2. Wait about 10 seconds and open `http://BOARD-IP/update`.
3. Choose **Firmware** and upload the file **without** `merged`. Don't use the Filesystem option.
4. The board restarts and the config page comes back.

If you upload nothing, the update screen closes after 15 minutes and the config page returns.

> **Warning:** the update screen has **no password** while it is open. Anyone on the same network can use it.

Don't use `ota update` on this build. That command is meant for the original project's releases and would replace this
firmware.

## Firewall

The firewall only controls what **this repeater retransmits**. The board still receives and logs every packet, and still
sends them to MQTT. Other repeaters keep forwarding as usual. With no rules, nothing is blocked.

### Commands

Send them over serial, in the config page's CLI tab, or remotely as admin.

| Command | Effect |
|---|---|
| `fw` or `fw status` | On or off, number of rules, packets blocked |
| `fw on` / `fw off` | Turns the whole firewall on or off. Rules are kept |
| `fw add <rule>` | Adds a rule and shows its number |
| `fw list` | Lists the rules that fit in one reply and counts the rest |
| `fw show <n>` | Shows rule `n` and how many packets it blocked |
| `fw del <n>` | Deletes rule `n` |
| `fw clear` | Deletes all rules |

You can have up to 16 rules. They are saved and survive a restart; their counters don't.

### Writing a rule

`fw add [filters] <action>`: a packet must match **all** the filters in a rule.

| Filter | Values |
|---|---|
| `type=` | `req`, `response`, `txt` (or `dm`), `ack`, `advert`, `grp_txt`, `grp_data`, `anon_req`, `path`, `trace`, `multipart`, `control`, `raw`, `any`, or a number from 0 to 15 |
| `route=` | `flood`, `direct` or `any` |
| `src=` | First byte of the sender's public key, as 2 hex digits. Only `req`, `response`, `txt`, `path` and `advert` packets show a sender |
| `via=` | 1 to 3 bytes, in hex, of a repeater already in the packet's path. Most useful with flood packets |
| `ttl=` | How long the rule lasts, such as `90m`, `24h` or `7d`. It then deletes itself |

| Action (one is required) | Effect |
|---|---|
| `drop` | Never retransmit matching packets |
| `limit=<seconds>/<minutes>` | Each sender may use up to that much airtime in each time window. The rest is dropped |

`limit` ignores packets that don't show a sender, such as group messages, because they would all share one budget. Use
`drop` for those. A `drop` rule with no filter by type, sender or repeater is refused, because it would block everything.

### Examples

Limit each sender to 2 seconds of flooded requests every 10 minutes:

```text
fw add type=req route=flood limit=2/10
```

At SF8 / 62.5 kHz / CR 4/8, a short request takes about 0.35 seconds, so this lets through about 5 per sender in each
window. An automation that floods one request every 20 seconds sends 30 in that time, so about 80% would be stopped.
With `limit=5/10`, about half would still pass.

Don't forward flooded group data, such as voice or images sent to a channel. Normal channel text is a different type
(`grp_txt`) and still passes:

```text
fw add type=grp_data route=flood drop
```

Limit private messages to 10 seconds of airtime per sender every 10 minutes:

```text
fw add type=txt limit=10/10
```

Block requests from senders whose key starts with `f0`, for 24 hours (other nodes that share this byte are blocked too):

```text
fw add src=f0 type=req drop ttl=24h
```

Don't forward anything that already passed through repeater `5c1d`, for 2 hours:

```text
fw add via=5c1d drop ttl=2h
```

### Use it carefully

- **One repeater can't stop a flood.** Other repeaters still carry the packets around yours. A rule helps most on the
  repeaters that hear the source first; elsewhere it only saves your own airtime.
- **Rules can hit other people.** One byte matches about 1 in every 256 nodes, so `src=` and one-byte `via=` filters can
  block people who did nothing wrong. Paths that use one-byte hashes only compare the first byte of `via=`.
- Prefer `limit` over `drop`, and add a `ttl=` to rules aimed at one sender.
- If your repeater is the only link for someone, a rule can cut them off.
- `ttl=` uses the board's clock. If the clock is corrected later, a rule can end early or late.
- To undo everything at once, send `fw off`.

## Build it yourself

With [PlatformIO](https://platformio.org/) installed:

```bash
git clone -b observer-firewall-1.19 https://github.com/hpaslar/MeshCore.git
```

```bash
cd MeshCore
```

```bash
pio run -e heltec_v4_repeater_observer_mqtt_sp
```

```bash
pio run -e heltec_v4_repeater_observer_mqtt_sp -t mergebin
```

The files are saved in `.pio/build/heltec_v4_repeater_observer_mqtt_sp/`. To run the firewall tests:

```bash
pio test -e native -f test_firewall
```

The firewall is part of the `simple_repeater` example, so it is included in every repeater build from this branch. Only
the Heltec V4 build above has been compiled.

## License

MIT, the same as MeshCore. See [license.txt](./license.txt).
