#!/bin/bash
# CC0 1.0: public domain dedication, see licenses/CC0-1.0.txt
# Usage: es-music.sh false|true|absent
# Stops ES, sets audio.bgmusic in es_settings.cfg, starts ES.
CFG=/home/ark/.emulationstation/es_settings.cfg
systemctl stop emulationstation
sudo -u ark sed -i '/audio.bgmusic/d' "$CFG"
[ "$1" != absent ] && echo "<bool name=\"audio.bgmusic\" value=\"$1\" />" | sudo -u ark tee -a "$CFG" >/dev/null
systemctl start emulationstation
