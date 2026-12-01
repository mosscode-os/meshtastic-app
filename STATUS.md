# STATUS – Meshtastic-App (`os.mosscode.meshtastic`)

## Aktueller Stand
- Repo angelegt (01.12.2026), noch ohne Code. Konzept: `docs/meshtastic.md` im OS-Repo.

## Offene Aufgaben
- OS: Sync-Word in `mc_radio` (Meshtastic 0x2B), Dienst `mc_mtastic` (L3), Gate-Ops für C-Apps.
- App M1: Kanal-Chat (LongFast, Standardschlüssel), Knotenliste, Einstellungen (Name, Kurzname, Voreinstellung).
- Danach M2 (PKI-Direktnachrichten, Bestätigung) und M3.
- Als Submodul `apps/app_meshtastic` ins OS, sobald es baut; im Store als optionale eingebaute App neben MeshCore.

## Entscheidungen
- Eigene Umsetzung des Client-Teils statt Port der Meshtastic-Firmware (Begründung im Konzept).

## Bekannte Probleme
- Keine.
