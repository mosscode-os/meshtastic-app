# Meshtastic-App für Mosscode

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

Meshtastic® ist eine Marke von Meshtastic LLC. Diese App und der Dienst sind
eine eigene, unabhängige Umsetzung.

Lizenz: MIT (`LICENSE`).
