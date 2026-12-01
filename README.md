# Meshtastic-App für Mosscode

Eingebaute C-App für [Mosscode](https://github.com/mosscode-os/mosscode): Chat
und Knoten im [Meshtastic](https://meshtastic.org)-Netz über das LoRa-Modul des
PaperMono, als Alternative zur MeshCore-App. Es läuft immer nur eines der beiden
Netze; gewählt wird im Store unter „Eingebaut“.

Noch in Planung. Konzept und Stufen (M1 Kanal und Knoten, M2 Direktnachrichten
mit PKI, M3 eigene Kanäle, Position, Telemetrie, Traceroute):
[`docs/meshtastic.md`](https://github.com/mosscode-os/mosscode/blob/main/docs/meshtastic.md)
im OS-Repo. Das Protokoll setzt der OS-Dienst `mc_mtastic` um; die App spricht
wie jede App nur über das Gate mit dem OS.

Die App kommt wie die MeshCore-App als Git-Submodul ins OS
(`apps/app_meshtastic`), sobald sie baut.

Lizenz: MIT (`LICENSE`).
