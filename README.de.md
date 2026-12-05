# Meshtastic-App für Mosscode

[English](README.md) · **Deutsch**

> [!WARNING]
> **Noch nie auf echter Hardware getestet.** Mosscode lief bisher nur im Simulator auf dem PC und in Host-Tests. Die Treiber für das M5Stack PaperMono (E-Paper, Touch, LoRa, NFC, Energie) liefen noch auf keinem echten Gerät; die Inbetriebnahme beginnt Mitte Dezember 2026. Flashen kann fehlschlagen oder das Gerät in einen Zustand bringen, der eine Wiederherstellung braucht. Nutzung auf eigene Gefahr.

Eingebaute C-App für [Mosscode](https://github.com/mosscode-os/mosscode): Chat
und Knoten im [Meshtastic](https://meshtastic.org)-Netz über das LoRa-Modul des
PaperMono, als Alternative zur MeshCore-App. Es läuft immer nur eines der beiden
Netze; gewählt wird im Store unter „Eingebaut“ (Meshtastic installieren ersetzt
MeshCore, dessen Daten bleiben erhalten).

Das Protokoll setzt der OS-Dienst `mc_mtastic` um (eigene Umsetzung des
Client-Teils, kein Port der Firmware); die App spricht wie jede App nur über
das Gate (`mc_gate_mt_*`, Gate-ABI 0.18) mit dem OS. Beschreibung von Dienst,
Protokoll und Tests:
[`docs/meshtastic.md`](https://github.com/mosscode-os/mosscode/blob/main/docs/meshtastic.md)
im OS-Repo.

## Bilder

*Bilder aus dem Simulator, deutsche Oberfläche.*

<table>
<tr>
<td align="center"><img src="docs/images/61-meshtastic-im-store.png" width="200" alt="Im Store"><br>Im Store</td>
<td align="center"><img src="docs/images/62-startbildschirm-mit-meshtastic.png" width="200" alt="Startbildschirm"><br>Startbildschirm</td>
<td align="center"><img src="docs/images/63-meshtastic-chats.png" width="200" alt="Chats"><br>Chats</td>
<td align="center"><img src="docs/images/64-meshtastic-kanal.png" width="200" alt="Kanal"><br>Kanal</td>
</tr>
</table>

<table>
<tr>
<td align="center"><img src="docs/images/65-meshtastic-knoten.png" width="200" alt="Knoten"><br>Knoten</td>
<td align="center"><img src="docs/images/66-meshtastic-traceroute.png" width="200" alt="Traceroute"><br>Traceroute</td>
<td align="center"><img src="docs/images/67-meshtastic-direktchat.png" width="200" alt="Direktchat"><br>Direktchat</td>
<td align="center"><img src="docs/images/68-meshtastic-nachricht.png" width="200" alt="Nachricht"><br>Nachricht</td>
</tr>
</table>

<table>
<tr>
<td align="center"><img src="docs/images/69-meshtastic-neuer-kanal-qr.png" width="200" alt="Neuer Kanal als QR-Code"><br>Neuer Kanal als QR-Code</td>
<td align="center"><img src="docs/images/70-meshtastic-einstellungen.png" width="200" alt="Einstellungen"><br>Einstellungen</td>
<td align="center"><img src="docs/images/71-meshtastic-voreinstellungen.png" width="200" alt="Voreinstellungen"><br>Voreinstellungen</td>
</tr>
</table>

## Was die App kann

- **Chats:** Kanäle zuerst (der öffentliche LongFast-Kanal mit dem
  Standardschlüssel ist immer da), dann Direktchats nach der neuesten
  Nachricht, mit Ungelesen-Zählern und Filter „nur ungelesene“.
- **Chat:** Tages- und Ungelesen-Trenner, Schnellnachrichten, Entwürfe; unter
  jeder eigenen Nachricht ihr Zustand: gesendet, weitergegeben (Kanal: jemand
  hat sie weitergesendet), zugestellt (direkt: der Empfänger hat bestätigt)
  oder nicht zugestellt (mit Grund).
- **Direktnachrichten** sind Ende-zu-Ende verschlüsselt (PKI mit X25519, wie
  Meshtastic ab 2.5). Fehlt der Schlüssel eines Knotens, fragt die App seine
  Knoteninfo an.
- **Knoten:** Filter (alle, Favoriten, online, mit Schlüssel), Sortierung
  (zuletzt gehört, Name, Entfernung), Suche nach Name oder `!id`. Details mit
  Signal, Gerät, Akku, Position (Entfernung und Richtung von der eigenen),
  Schlüssel-Fingerabdruck, Favorit/stumm/ignorieren, Traceroute mit Hin- und
  Rückweg und SNR je Sprung, Knoteninfo oder Position anfordern, vergessen.
- **Kanäle:** neuer Kanal mit zufälligem 256-Bit-Schlüssel, Teilen als QR-Code
  und Link (`https://meshtastic.org/e/#…`, mit der Meshtastic-App scannbar),
  Übernehmen aus einem Link (Eingabefeld oder `clipboard.txt` im Ordner der
  App auf der SD-Karte), Mitteilungen je Kanal, umbenennen, entfernen.
- **Einstellungen:** langer und kurzer Name, Voreinstellung (LongFast u. a.,
  EU 868 MHz), Weiterleiten an/aus, Sprünge, eigene Position (von Hand, nur
  wenn „mitsenden“ an ist), automatische Knoteninfo, Sendezeit der letzten
  Stunde (10 % erlaubt), Schnellnachrichten.

Texte auf Deutsch und Englisch in `strings.tsv` (erzeugt mit
`tools/lang/gen_strings.py` aus dem OS-Repo).

*Meshtastic® ist eine eingetragene Marke der Meshtastic LLC. Mosscode ist ein unabhängiges Projekt: Der Client-Teil ist eine eigene Umsetzung in C und keine Portierung der Meshtastic-Firmware.*

Stand: Version 0.2.1, umgesetzt und bisher nur im Simulator geprüft.

Lizenz: MIT (`LICENSE`).
