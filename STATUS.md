# STATUS – Meshtastic-App (`os.mosscode.meshtastic`)

## Aktueller Stand
- Version 0.2.1 (für Mosscode 0.37.0, Gate-ABI 0.22): Zahlen mit den Mehrzahlformen der Sprache (`mc_gate_text_n`), z. B. polnisch 2 przeskoki, 5 przeskoków.
- Version 0.2.0 (für Mosscode 0.36.0, Gate-ABI 0.20): Nachrichten im mehrzeiligen Feld, bis 200 Bytes; zu lange werden mit Hinweis zurückgehalten statt abgeschnitten.
- Version 0.1.0 (für Mosscode 0.32.0, Gate-ABI 0.18): Chats, Chat, Nachricht, Knoten, Knotendetails mit Traceroute, Kanäle (neu, teilen per QR-Code/Link, aus Link übernehmen), Suche, Einstellungen mit eigener Seite für die Voreinstellung. Im Simulator mit dem Meshtastic-Echo-Partner `mc_mt_echo` getestet (Demo-Bilder 61–71 im OS).

## Offene Aufgaben
- Auf dem Gerät mit echten Meshtastic-Knoten und der Meshtastic-App (Android/iOS) prüfen, am besten am 40C3: Mitlesen im LongFast-Kanal, DM an ein Handy, Kanal-Link per QR-Code in die Meshtastic-App, Traceroute über fremde Router.
- Auf dem echten Panel: Länge der Texte, Lesbarkeit der Knotenliste.
- Französisch und Polnisch in den Sprachpaketen von Muttersprachlern gegenlesen lassen.
- Später: Karte als Grafik, Emoji-Reaktionen, Wegpunkte.

## Entscheidungen
- Eigene Umsetzung des Client-Teils statt Port der Meshtastic-Firmware (Begründung in `docs/meshtastic.md` im OS-Repo).
- Voreinstellungen auf einer eigenen Seite mit Erklärung statt einer Auswahlleiste: sieben Namen passen nicht nebeneinander.
- Neue Kanalschlüssel erzeugt das OS (`mc_gate_mt_channel_new`), weil Apps keine Zufallsquelle haben.
- Lange Kanal-Links passen nicht ins Eingabefeld (80 Zeichen): Übernehmen auch aus `clipboard.txt`, wie in der MeshCore-App.

## Bekannte Probleme
- Keine.
