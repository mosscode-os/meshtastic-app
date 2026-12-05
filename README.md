# Meshtastic app for Mosscode

**English** · [Deutsch](README.de.md)

> [!WARNING]
> **Never tested on real hardware.** Mosscode has so far only run in the desktop simulator and in host tests. The drivers for the M5Stack PaperMono (e-paper, touch, LoRa, NFC, power) have not run on a real device yet; hardware bring-up starts in mid-December 2026. Flashing may fail or leave the device in a state that needs recovery. Use at your own risk.

Built-in C app for [Mosscode](https://github.com/mosscode-os/mosscode): chat
and nodes in the [Meshtastic](https://meshtastic.org) network over the
PaperMono's LoRa module, as an alternative to the MeshCore app. Only one of the
two networks runs at a time; you choose in the store under "Built-in"
(installing Meshtastic replaces MeshCore, whose data is kept).

The OS service `mc_mtastic` implements the protocol (own implementation of the
client part, not a port of the firmware); like every app, the app talks to the
OS only through the gate (`mc_gate_mt_*`, gate ABI 0.18). A description of the
service, the protocol and the tests is in
[`docs/meshtastic.md`](https://github.com/mosscode-os/mosscode/blob/main/docs/meshtastic.md)
in the OS repo.

## Screenshots

*Screenshots from the simulator, German UI.*

<table>
<tr>
<td align="center"><img src="docs/images/61-meshtastic-im-store.png" width="200" alt="In the store"><br>In the store</td>
<td align="center"><img src="docs/images/62-startbildschirm-mit-meshtastic.png" width="200" alt="Home screen"><br>Home screen</td>
<td align="center"><img src="docs/images/63-meshtastic-chats.png" width="200" alt="Chats"><br>Chats</td>
<td align="center"><img src="docs/images/64-meshtastic-kanal.png" width="200" alt="Channel"><br>Channel</td>
</tr>
</table>

<table>
<tr>
<td align="center"><img src="docs/images/65-meshtastic-knoten.png" width="200" alt="Nodes"><br>Nodes</td>
<td align="center"><img src="docs/images/66-meshtastic-traceroute.png" width="200" alt="Traceroute"><br>Traceroute</td>
<td align="center"><img src="docs/images/67-meshtastic-direktchat.png" width="200" alt="Direct chat"><br>Direct chat</td>
<td align="center"><img src="docs/images/68-meshtastic-nachricht.png" width="200" alt="Message"><br>Message</td>
</tr>
</table>

<table>
<tr>
<td align="center"><img src="docs/images/69-meshtastic-neuer-kanal-qr.png" width="200" alt="New channel as QR code"><br>New channel as QR code</td>
<td align="center"><img src="docs/images/70-meshtastic-einstellungen.png" width="200" alt="Settings"><br>Settings</td>
<td align="center"><img src="docs/images/71-meshtastic-voreinstellungen.png" width="200" alt="Presets"><br>Presets</td>
</tr>
</table>

## What the app can do

- **Chats:** channels first (the public LongFast channel with the default key
  is always there), then direct chats by newest message, with unread counters
  and an "unread only" filter.
- **Chat:** day and unread dividers, quick messages, drafts; below each of your
  own messages its state: sent, relayed (channel: someone rebroadcast it),
  delivered (direct: the recipient acknowledged it) or not delivered (with the
  reason).
- **Direct messages** are end-to-end encrypted (PKI with X25519, as in
  Meshtastic since 2.5). If a node's key is missing, the app requests its node
  info.
- **Nodes:** filters (all, favorites, online, with key), sorting (last heard,
  name, distance), search by name or `!id`. Details with signal, device,
  battery, position (distance and direction from your own), key fingerprint,
  favorite/mute/ignore, traceroute with outbound and return path and SNR per
  hop, request node info or position, forget.
- **Channels:** new channel with a random 256-bit key, share as QR code and
  link (`https://meshtastic.org/e/#…`, scannable with the Meshtastic app),
  import from a link (input field or `clipboard.txt` in the app's folder on
  the SD card), notifications per channel, rename, remove.
- **Settings:** long and short name, preset (LongFast and others, EU 868 MHz),
  relaying on/off, hops, own position (manual, only if "share" is on),
  automatic node info, airtime of the last hour (10 % allowed), quick
  messages.

Texts in German and English in `strings.tsv` (generated with
`tools/lang/gen_strings.py` from the OS repo).

*Meshtastic® is a registered trademark of Meshtastic LLC. Mosscode is an independent project and not affiliated with or endorsed by Meshtastic LLC; the client part is an own implementation in C, not a port of the Meshtastic firmware.*

Status: version 0.2.1, implemented and so far tested only in the simulator.

License: MIT (`LICENSE`).
