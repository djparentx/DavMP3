#!/bin/bash
# CC0 1.0: public domain dedication, see licenses/CC0-1.0.txt
# DavMP3 launcher. App lives in /opt/davmp3; this script can be placed anywhere.
APP=/opt/davmp3
CFG=/home/ark/.emulationstation/es_settings.cfg
ORIG=/home/ark/.local/share/DavMP3/es_music.orig
cd "$APP" || exit 1
# Always hand the buttons back to ogage when the launcher ends, whatever the exit path.
# systemd-run detaches the restart from ES, so ES cannot kill it half way.
restore_ogage() { trap - EXIT; sudo systemd-run --no-block systemctl restart ogage >/dev/null 2>&1; }
trap restore_ogage EXIT
trap 'exit 1' INT TERM HUP
sudo chown -R ark:ark "$APP" 2>/dev/null
sudo chmod -R a+rX "$APP" 2>/dev/null
sudo chmod +x "$APP/davmp3" "$APP/davmp3d" "$APP/davmp3ctl" "$APP/es-music.sh" 2>/dev/null
# Same as /usr/local/bin/perfnorm (the Ports entry runs perfmax first), but without its loading image
# and console clear, so the loading screen is not shown a second time.
perfnorm_quiet() {
  sudo bash -c '
    rm -f /tmp/game-running
    if [[ -n "$(tr -d "\0" < /proc/device-tree/compatible | grep rk3326)" ]] && [[ $(tty) != *pts* ]]; then
      cp /home/ark/.asoundrcbak /home/ark/.asoundrc
      gpu=ff400000
    else
      gpu=fde60000
    fi
    echo simple_ondemand > /sys/devices/platform/${gpu}.gpu/devfreq/${gpu}.gpu/governor
    echo ondemand > /sys/devices/system/cpu/cpufreq/policy0/scaling_governor
    echo dmc_ondemand > /sys/devices/platform/dmc/devfreq/dmc/governor
  ' >/dev/null 2>&1
}
perfnorm_quiet
export HOME=/home/ark DAVMP3_ASSETS="$APP/assets" SDL_VIDEODRIVER=KMSDRM
export LD_LIBRARY_PATH="$APP/lib:$LD_LIBRARY_PATH"
mkdir -p "$(dirname "$ORIG")"
# make sure the music and playlists folders exist (the ones set in Settings, else the defaults)
SET=/home/ark/.local/share/DavMP3/settings.ini
MUSIC=$(grep -m1 '^music_dir=' "$SET" 2>/dev/null | cut -d= -f2-); MUSIC=${MUSIC:-/roms/music}
PLAYLISTS=$(grep -m1 '^playlists_dir=' "$SET" 2>/dev/null | cut -d= -f2-); PLAYLISTS=${PLAYLISTS:-$MUSIC/playlists}
sudo mkdir -p "$MUSIC" "$PLAYLISTS" 2>/dev/null
sudo chown ark:ark "$MUSIC" "$PLAYLISTS" 2>/dev/null
# The engine runs in its own systemd unit, not in ES's service group: when the launcher stops ES to switch its
# background music off (Minimize), systemd would otherwise kill the engine with it and the music would stop.
start_engine() {
  pgrep -x davmp3d >/dev/null && return
  sudo systemd-run --quiet --collect --unit=davmp3d --uid=ark --gid=ark --working-directory=/ \
    -E HOME=/home/ark -E DAVMP3_ASSETS="$APP/assets" -E LD_LIBRARY_PATH="$LD_LIBRARY_PATH" \
    -E PULSE_SERVER=unix:/run/user/1000/pulse/native "$ENGINE" >/dev/null 2>&1
  for i in $(seq 1 20); do pgrep -x davmp3d >/dev/null && break; sleep 0.25; done
}
ENGINE="$APP/davmp3d"; start_engine
if grep -qiE '^logging *= *(true|1|on|yes)' /home/ark/.local/share/DavMP3/settings.ini 2>/dev/null; then
  "$APP/davmp3" > /dev/null 2>> "$APP/davmp3.stderr.log"
else
  "$APP/davmp3" > /dev/null 2>&1   # logging is off by default (Settings > Logging)
fi
RC=$?   # 10 = Exit chosen in the app, 0 = Minimize, anything else = crash
WAIT=8; [ "$RC" = 10 ] && WAIT=40   # after Exit give the engine up to 10 s to quit
for i in $(seq 1 $WAIT); do pgrep -x davmp3d >/dev/null || break; sleep 0.25; done
printf "\033c" >> /dev/tty1
cur=$(grep -o 'audio.bgmusic" value="[a-z]*' "$CFG" | sed 's/.*"//')   # empty = key absent = music on
if [ "$RC" != 10 ] && pgrep -x davmp3d >/dev/null; then   # MINIMIZE: engine still playing (never after Exit)
  if [ ! -f "$ORIG" ]; then
    echo "${cur:-absent}" > "$ORIG"                     # remember the user's original state, once
    [ "$cur" != false ] && sudo systemd-run --no-block "$APP/es-music.sh" false
  fi
else                                                    # EXIT: engine stopped
  if [ -f "$ORIG" ]; then
    o=$(cat "$ORIG"); rm -f "$ORIG"
    [ "$o" != false ] && [ "$cur" = false ] && sudo systemd-run --no-block "$APP/es-music.sh" "$o"
  fi
fi
exit 0
