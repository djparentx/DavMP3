# DavMP3

A music player for DavOS and Ubuntu-based images such as arkos4clone (arm64, R36-class handhelds). Two programs work together:

- `davmp3d` is the playback engine. It decodes with FFmpeg, applies the equalizer, handles gapless playback and crossfade, keeps the queue, runs the sleep timer, and switches speaker/headphone output. It keeps playing when the screen app closes.
- `davmp3` is the SDL2 screen app. It talks to the engine over a Unix socket (tab-separated text lines).

See also [INSTRUCTIONS.md](INSTRUCTIONS.md): a short feature list and the button table (it is also in the output folder next to the app).

## Contents

1. [Install](#install)
2. [Starting, minimizing and exiting](#starting-minimizing-and-exiting)
3. [Controls](#controls)
4. [Screens](#screens)
5. [Features in detail](#features-in-detail)
6. [Files and settings](#files-and-settings)
7. [Logs and troubleshooting](#logs-and-troubleshooting)
8. [Developer notes](#developer-notes)

## Install

> **Compatibility build.** This branch is for Ubuntu-based images (such as arkos4clone, glibc about 2.30) and also runs on DavOS. It is built inside a Debian Buster container (glibc 2.28), only so the binaries run on those older systems. FFmpeg 7.1 (audio decoders only, LGPL), SDL2_ttf and FreeType are bundled in `davmp3/lib/` and SQLite is built in. The device must provide its own SDL2 (2.0.18 or newer, for `SDL_RenderGeometry`), ALSA and zlib. Check the SDL2 version with `dpkg -l | grep libsdl2-2`. The artifact is `davmp3-arm64-compatibility-build`. The launcher checks the system libraries on every launch; if one is missing and apt cannot install it, it shows which library is missing.

This is the Ports build: the player lives in the Ports folder, next to its launcher.

1. Download the `davmp3-arm64-compatibility-build` artifact from the GitHub Actions run (a file called `davmp3-arm64-compatibility-build.zip`) and unzip it. Inside are `DavMP3.sh` and a folder called `davmp3`, side by side.
2. Copy both into the `ports` folder of your games card, for example `/roms/ports/` (or `/roms2/ports/`). You then have `/roms/ports/DavMP3.sh` and `/roms/ports/davmp3/`.
3. Make the launcher executable once: `chmod +x /roms/ports/DavMP3.sh`, then refresh the game list in EmulationStation. DavMP3 appears in the Ports menu.
4. Put music in `/roms/music` (or change the folder in Settings).

The launcher finds the app from its own folder (the `davmp3` folder beside it), so `/roms` or `/roms2` does not matter. It makes the programs in `davmp3` executable by itself, because the GitHub zip does not keep the execute bit.

The `davmp3` folder contains: `davmp3`, `davmp3d`, `davmp3ctl`, `es-music.sh` and the `assets` folder (fonts).

## Starting, minimizing and exiting

**Dependency check.** On every launch `DavMP3.sh` runs `ldd` on `davmp3` and `davmp3d`. FFmpeg, SDL2_ttf, FreeType and SQLite come with the app. Only SDL2, zlib and ALSA are taken from the system: if one is missing the launcher installs the matching package with `sudo -n apt-get install` (needs internet and passwordless sudo). If it can't, it shows the reason on the console for 10 seconds, writes it to `davmp3/dependency-error.txt`, and exits. If a bundled library is reported missing, copy the whole `davmp3` folder again.

Start DavMP3 from the Ports menu in EmulationStation (`DavMP3.sh`). The screen app starts the engine if it is not already running.

- **Minimize** (Menu, then Minimize): the screen app closes and you return to EmulationStation. The engine keeps playing. EmulationStation's own background music is switched off while DavMP3 plays (see [EmulationStation music](#emulationstation-background-music)).
- **Exit** (Menu, then Exit, or Select+Start): stops the music, closes the screen app and the engine. Your EmulationStation music setting is restored.
- Start the launcher again at any time to come back to the player while the engine is still playing.

When the player starts again it brings back your queue and track position, paused. Press play to continue.

## Controls

The names below are the default labels. If EmulationStation has A/B swapped (`InvertButtons`), DavMP3 follows it, so "A" always means the button that confirms and "B" the one that goes back.

### Everywhere

| Button | Action |
| --- | --- |
| D-pad | Move the highlight |
| A | Confirm / press the highlighted button |
| B | Back |
| X | Play a random track (in some lists it has another job, shown in the footer) |
| Y | Add or remove the current track as a Favorite (in some screens another job, shown in the footer) |
| Start (Menu) | Open the Main Menu |
| Select (tap) | Open the Visualizer (tap again to close) |
| Select + A | Play / pause |
| Select + Start | Exit (stops the music) |
| Select + Y, Select + X | Extra actions in lists, shown in the screen's footer |
| L1 / R1 | Previous / next track, **only if** Settings > "L1/R1 = Previous/Next" is On (it is On by default). In lists with a sort order they change the sort. In the Equalizer they change the preset. |
| Power button | Turn the screen off and lock the buttons. Press again to wake and unlock. |
| Right stick up/down | Volume in 1% steps (Settings > Right stick = volume) |
| R3 | Mute / unmute DavMP3 only (needs Right stick = volume On); a crossed-out speaker shows in the header |
| Left stick left/right | Seek, like the D-pad (Settings > Left stick = seek) |
| L3 | Play / pause (needs Left stick = seek On) |
| Fn (or R3) + Power | Quick Shutdown: runs `finish.sh`, the same as EmulationStation's power menu |

Holding a D-pad direction repeats it.

A is never a play/pause shortcut by itself. Play/pause is the Play/Pause button on the Now Playing screen, or Select + A anywhere.

### Hardware volume keys

The volume keys are handled by the system (`ogage`), not by DavMP3. The player shows the current level in the Main Menu.

## Screens

### Now Playing (home screen)

Shows cover art (from the file's embedded picture), title, artist, album, a heart if the track is a Favorite, elapsed and total time, the progress bar, a spectrum, a peek at the queue, and the buttons: Previous, Play / Pause, Next, Folders, Playlist. The header shows the EQ state, Repeat mode and battery level with a percentage.

- D-pad moves between the progress bar, the queue peek and the buttons.
- **Progress bar**: when it is highlighted, Left/Right seek. A short press jumps 5 seconds. Holding speeds up, up to 60 seconds per step.
- **Queue peek**: highlight it, move Up/Down, and press A to jump to that track. Y favorites the highlighted queue track.
- **Previous / Next**: press A on the button. Holding A does not keep skipping.
- **Long titles**: if the title, artist or album is wider than its space, it scrolls (waits 1.5 s, scrolls to the end, waits 1.5 s, repeats). Shorter text stays still. Turn this off in Settings > Scroll long titles.
- **Folders**: opens the folder browser. **Playlist**: opens the queue screen.

### Main Menu (Start)

A pop-up list. Up/Down move, A activates, Left/Right change the value of the highlighted row.

| Row | What it does |
| --- | --- |
| Equalizer | Opens the Equalizer screen. The On/Off switch for the equalizer is here only. |
| Shuffle | On / Off |
| Repeat Mode | Off, All, One |
| Sleep Timer | Opens the Sleep Timer screen (Left/Right cycle quick values) |
| Gapless Playback | On / Off |
| Crossfade | Off, or 1 to 12 seconds |
| Visualization | Spectrum, Bars, Oscilloscope, VU Meter |
| Visualizer Colour | Default (red to magenta) or Pastel (soft blue to pink). A theme can choose which one it starts with. |
| Volume | Opens a slider (Left/Right, 1% steps) |
| Dim | Idle time before the screen dims (Off, 30 s steps up to 5 min). How far it dims is `dim_level` in `settings.ini` |
| Music level | DavMP3's own output level, 5% to 100% in 5% steps |
| Library | Opens the Library |
| Settings | Opens Settings |
| Minimize | Close the screen app, keep playing |
| Exit | Stop the music and close everything |

### Equalizer

Two modes, chosen in Settings > Equalizer bands (default 5):
- **5 bands**: 60 Hz (Bass), 250 Hz (Low Mid), 1 kHz (Mid), 4 kHz (High Mid), 12 kHz (Treble).
- **10 bands**: 31, 62, 125, 250, 500 Hz, 1, 2, 4, 8, 16 kHz (one octave per band). The built-in presets are the 5-band curves interpolated onto the 10 bands. Custom 1 and Custom 2 are kept separately for each mode.

Each band goes from -12 to +12 dB.

- **D-pad** moves between the sliders, the preset box, the preset list and the buttons.
- **Up/Down** on a slider changes it by 1 dB. The preset becomes "Custom".
- **Presets**: Flat, Speaker, Headphones, Rock, Pop, Classical, Jazz, Custom 1, Custom 2. Left/Right on the blue preset box, X (next preset) and L1 / R1 (previous / next) change the preset immediately. In the **preset list** on the right, Up/Down only move the cursor (an orange frame) and change nothing; press **A** to apply the highlighted preset.
- **Y** or the **Save Preset** button opens "Save preset to...": choose Custom 1, Custom 2 or Cancel (B). A stores the current sliders in the chosen slot (for the current band mode) and makes it the active preset.
- **Reset** returns the sliders to Flat.
- If the equalizer is switched off, a note on the screen tells you to turn it on in Menu > Equalizer.
- Which preset is used on the speaker and which on headphones is chosen in Settings. The default is Flat. The player switches the preset when the output changes.

### Queue / Playlist screen

The list of tracks that are playing next. The playing track is highlighted.

- **A** plays the highlighted track.
- **L1** picks up the highlighted track, Up/Down move it, **A** or L1 drops it (reordering).
- **Select + Y** removes the highlighted track.
- **Select + X** clears the whole queue (asks first).
- **Y** saves the queue as a new playlist (asks for a name).
- **X** plays a random track.

### Library (Menu > Library)

- **All Tracks**, **Artists**, **Albums**: browse the scanned library. Choosing a track replaces the queue with that list and starts playing at that track.
- **Folders**: browse the music folder on disk (see below).
- **Search**: type with the on-screen keyboard; matches artist, album and track names.
- **Favorites**: the tracks you marked with Y.
- **Playlists**: your saved playlists.
- **Rescan Library** / **Full Rescan**: see [Library scan](#library-scan).

In track lists, **L1 / R1** change the sort (Title, Artist, Album, Track number) and the current sort is shown in the note at the top. **Y** adds or removes a Favorite. **Left/Right** page the list.

### Folders

A file browser for the real filesystem, like a file manager. It always starts in the music folder from Settings (`/roms/music` by default) and stays on one screen. You can go up as far as `/`. Only folders and compatible audio files (`.mp3 .flac .ogg .opus .wav .aac .m4a`) are shown; names starting with a dot are hidden. The title shows the current path.

- **A** on a folder opens it. **A** on `.. (up one level)` or **X** goes up one folder. The cursor lands on the folder you just left. At `/` there is nothing above, so X only shows a message.
- **B** leaves Folders (back to the previous screen). Moving through folders never leaves the screen.
- **A** on a track plays it; the queue becomes all the audio files in that folder, starting at that track. You stay in Folders.
- **`<Play Folder>`** plays every audio file in this folder and all subfolders (up to 5000), in path order.
- **Y** adds the highlighted track, or the whole folder (with subfolders) when a folder is highlighted, to a playlist you pick (or a new one).
- Titles and artists come from the library when the file has been scanned; otherwise the file name is shown.

### Playlists

- **A** opens a playlist, **A** on a track plays the playlist from that track.
- `+ New playlist from queue` creates a playlist from what is in the queue.
- **Select + X** renames, **Select + Y** deletes (asks first).
- Inside a playlist, **Select + Y** removes the highlighted track from it.
- **Favorites** is the first playlist and works like the others.

### Visualizer

Full-screen animation of the music. Left/Right change the style (Spectrum, Bars, Oscilloscope, VU Meter). **L1 / R1** skip tracks when that setting is on. Select or B go back. Start opens the menu.

### Sleep Timer (Menu > Sleep Timer)

Choose 15, 30, 45, 60, 90 or 120 minutes, End of current track, or Custom duration (1 to 1440 minutes). "Turn timer off" cancels it. "Turn display off when done" decides whether the screen also turns off when the timer ends. The timer is in the engine, so it keeps running when the screen app is minimized. When it ends the music fades out and pauses.

### Themes

Pick a theme in Menu > Settings > Theme. Default, Dark and Light are built in. DavAMP (WinAMP style) and DavTunes (light and glossy) ship in the `themes` folder next to `davmp3/`. Your own themes are folders in `/roms/music/themes/` (or the `themes_dir` set in `settings.ini`), each with a `theme.ini`. Anything a theme leaves out falls back to Default. See [THEMING.md](THEMING.md) for the format: colours, fonts, pictures, layout, the button row and the help bar.

Visualizer plugins are folders in `visualizers/` next to `davmp3/` (or `<music folder>/visualizers`); a Lua script in each does the drawing. None ship with the player. See [VISUALIZERS.md](VISUALIZERS.md).

Long lists (Library, Folders, Settings, Playlist and the queue on Now Playing) show a scrollbar on the right. Its pill follows the cursor row. Nothing is drawn when the whole list fits.

### Settings (Menu > Settings)

Left/Right or A change the highlighted row.

| Row | What it does |
| --- | --- |
| Music folder | Where the library is scanned. Type a full path. Changing it starts a scan. |
| Scan on start | Scan for new files each time the player starts |
| L1/R1 = Previous/Next | Use the shoulder buttons for previous / next track |
| Equalizer bands | 5 or 10 band equalizer (see Equalizer) |
| Theme | The look of the player (see Themes) |
| Scroll long titles | On (default): long title, artist and album scroll on Now Playing. Off: they are cut off with "..." |
| Speaker EQ preset | Preset used on the speakers (default Flat) |
| Headphone EQ preset | Preset used on headphones (default Flat) |
| Sleep timer turns display off | On / Off |
| Playlists folder | Where playlist files (`.m3u8`) are kept |
| Audio device (ALSA) | ALSA device name (default `default`). Takes effect after Exit and a restart. |
| Rescan library | Scan new and changed files |
| Full rescan | Re-read every file |
| Logging | Off by default. When On, `davmp3d.log` and `davmp3.log` (and `davmp3.stderr.log`) are written to the `davmp3` folder |
| About | Version |

## Features in detail

- **Formats**: anything FFmpeg can decode. MP3 is the main target. Tags and embedded cover art are read by FFmpeg.
- **Gapless playback**: the next track is prepared in advance and starts with no gap. Switch it off in the menu to have a short pause between tracks.
- **Crossfade**: Off, or 1 to 12 seconds. It applies only when a track ends by itself, not when you skip, and never with Repeat One. When on, it replaces gapless. Default Off.
- **Equalizer**: 5 band peaking filters, applied before the output. On/Off is in the Main Menu.
- **Shuffle and Repeat** (Off, All, One).
- **Resume**: queue, position, shuffle, repeat, equalizer and sleep settings are saved and restored (paused) at the next start.
- **Favorites**: a built-in playlist called Favorites.
- **Playlists**: standard `.m3u8` files in the playlists folder, so other players can read them.
- **Output routing**: the engine sets the system's `Playback Path` itself. Speakers use `SPK_HP` (plain `SPK` is silent on this device), headphones use `HP`. The headphone jack switch is watched and the output changes when you plug in or out. You can override the two values in `settings.ini` (`route_speaker`, `route_headphones`).
- **Resolutions**: the screen scales to 640x480, 1024x768, 1280x720 and 720x720.
- **Battery**: the header shows an icon and percentage.
- **Power button**: DavMP3 takes over the power button while it runs. A press turns the screen off and locks the buttons; another press wakes it. Fn (or R3) + Power runs `finish.sh`.

### Library scan

- The scanner walks the music folder and stores titles, artists, albums, track numbers and durations in `library.db`.
- A normal scan only reads new and changed files. A full rescan re-reads everything.
- It runs on start (Settings > Scan on start) and whenever you press Rescan.

### EmulationStation background music

EmulationStation keeps its settings in memory, so the launcher has to restart EmulationStation to change them.

- On **Minimize**, the launcher saves your current `audio.bgmusic` setting. If it was on, it restarts EmulationStation with it off, so it stays silent while DavMP3 plays. If it was already off, nothing is touched.
- On **Exit**, if the launcher had turned it off, it restores your original setting and restarts EmulationStation. If you changed the setting yourself in the meantime, it is left alone.
- If the engine stops by itself while minimized (sleep timer, end of the queue), EmulationStation is not touched. The saved setting is restored at the next full Exit.
- When nothing needs changing, EmulationStation is not restarted; it just resumes.

## Files and settings

| Path | Purpose |
| --- | --- |
| `/roms/ports/davmp3/` | The program (see Install; `/roms2/ports/` works the same) |
| `/roms/ports/DavMP3.sh` | Launcher, beside the `davmp3` folder |
| `/roms/ports/davmp3/es-music.sh` | Helper that changes the EmulationStation music setting |
| `/roms/music/` | Default music folder |
| `/roms/music/playlists/` | Default playlists folder (`.m3u8`) |
| `/home/ark/.local/share/DavMP3/settings.ini` | Settings (below) |
| `/home/ark/.local/share/DavMP3/controls.cfg` | Button numbers (below) |
| `/home/ark/.local/share/DavMP3/library.db` | Library database |
| `/home/ark/.local/share/DavMP3/state.ini`, `queue.tsv` | Saved playback state |
| `/home/ark/.local/share/DavMP3/es_music.orig` | The saved EmulationStation music state while minimized |

### settings.ini keys

`music_dir`, `playlists_dir`, `scan_on_start` (true/false), `l1r1_tracks` (true/false, default true), `scroll_titles` (true/false, default true), `theme`, `themes_dir`, `vis_color` (Default or Pastel), `logging` (true/false, default false), `audio_device` (`auto` = follow the system output, Bluetooth included; or an ALSA device name), `dim_seconds` (0 = off), `visualization` (Spectrum, Bars, Oscilloscope, VU Meter), `route_speaker`, `route_headphones`. The Settings screen writes these. You can also edit the file with the player closed.

### controls.cfg

Written the first time the player starts. Each line is `name=number`, where the number is the SDL joystick button index. Names: `a b x y l1 r1 l2 r2 up down left right select start r3 fn`. Defaults: b=0, a=1, x=2, y=3, l1=4, r1=5, l2=6, r2=7, up=8, down=9, left=10, right=11, select=12, start=13, r3=15, fn=16. Change a number if your buttons differ. The D-pad also works through the hat.

### Environment variables (for testing)

`DAVMP3_DATA`, `DAVMP3_CACHE`, `DAVMP3_SOCK`, `DAVMP3_LOGDIR`, `DAVMP3_ASSETS`, `DAVMP3_AUDIO` (`alsa:<dev>`, `null`, `raw:<file>`), `DAVMP3_NO_JACK`, `DAVMP3_NO_ROUTE`, `DAVMP3_NO_POWER`, `DAVMP3_SOFTWARE`, `DAVMP3_BACKLIGHT`.

## Logs and troubleshooting

**Logging is off by default**, so no log files are written. To report a problem, first turn it on in Settings > Logging (the `logging` key in `settings.ini`), repeat the problem, then send the log files. Switching it on takes effect at once for both programs. Turn it off again afterwards.

When on, logs are written to the `davmp3` folder (for example `/roms/ports/davmp3/`):

- `davmp3d.log`: engine (audio output, route changes, memory use, visualizer timing).
- `davmp3.log`: screen app.
- `davmp3.stderr.log`: errors from the launcher.

Send these three files with a problem report. (`davmp3.stderr.log` is only written by the launcher when logging was on at launch.)

- **Nothing happens when launching**: check `davmp3.stderr.log`. "Permission denied" means the program files lost their execute bit; the launcher fixes this, but the launcher itself must be executable.
- **No sound**: check the route lines in `davmp3d.log`. The output path can be changed with `route_speaker` and `route_headphones` in `settings.ini`.
- **Test the engine by hand**: `/roms/ports/davmp3/davmp3ctl STATUS`, `davmp3ctl QADD /roms/music/a.mp3`, `davmp3ctl PLAY`.

## Developer notes

- C++17, CMake. Libraries: SDL2, SDL2_ttf, FFmpeg (libav*, swresample, swscale), SQLite, ALSA, zlib.
- Build: `cmake -S . -B build && cmake --build build && ctest --test-dir build`.
- The CI workflow (`.github/workflows/build.yml`) builds on an arm64 runner inside Debian Buster (glibc 2.28) with `dist/compat/build.sh`, which also builds the bundled FFmpeg, SDL2_ttf and FreeType, runs the tests, renders screenshots at the four resolutions, and uploads the `davmp3-arm64-compatibility-build` and `screenshots` artifacts.
- Fonts: Pixel Operator (CC0) for titles and M PLUS Rounded 1c (OFL) for text. See `assets/fonts/LICENSES.md`.

## Languages

DavMP3 follows EmulationStation's language (`Language` in `~/.emulationstation/es_settings.cfg`), then the system `LANG`, else English. Change it in Settings > System > Language (Auto or any of the 16 below; applies at once, saved as `language=` in `settings.ini`).

Available: Português (Brasil) `br`, Deutsch, Ελληνικά, Español, Français, Italiano, 日本語, 한국어, Polski, Português, Русский, Svenska, Українська (`uk`, also `ua`), Tiếng Việt, 简体中文, 繁體中文.

The text in the code is English and is the lookup key. Each language is `assets/lang/<code>.tsv` with one `English<TAB>translation` per line (`{1}`, `{2}` are filled in by the program). A missing line shows the English text. The translations are machine-made and have not been checked by native speakers; corrections are welcome. Korean and Chinese text, and track titles in those scripts, use subset Noto Sans CJK fonts (`assets/fonts/`).

## Bluetooth headset buttons

The engine watches `/dev/input` for a device whose name contains "AVRCP" (BlueZ creates one when a headset connects, e.g. "J90 Pro (AVRCP)") and maps its play/pause, play, pause, next, previous, stop, fast-forward and rewind keys to the player. It follows the headset as it connects and disconnects and works while the UI is minimized. The user running DavMP3 must be able to read the device (group `input`). Turn it off in Settings > Controls > Bluetooth headset buttons (`avrcp=false` in `settings.ini`). With logging on, `davmp3d.log` shows `avrcp:` lines.

## Music level and mute

Main menu > Music level sets DavMP3's own output level (5% to 100%, 5% steps, saved). It is a software gain after the equalizer inside the engine, so it only affects DavMP3 and never the system volume or other apps. Pressing R3 mutes and unmutes DavMP3 only (not saved; the player always starts unmuted) and shows a crossed-out speaker in the header. R3 mute follows Settings > Controls > Right stick = volume, and R3 still works as Fn in the Fn+Power chord (mute happens on release, and only if Power was not pressed meanwhile).

## Dim and L3

Main menu > Dim sets the idle time. How far the screen dims is `dim_level` in `settings.ini` (10 to 95, default 95: the backlight drops by that percent). L3 (SDL button 14, change with `l3=` in `controls.cfg`) toggles play/pause while Settings > Controls > Left stick = seek is On.

## License

DavMP3, Copyright (c) 2026 djparentx. Source code, translations, build scripts and documentation are licensed under [CC BY-NC-ND 4.0](LICENSE) (attribution, non-commercial, no derivatives). The launcher scripts `dist/DavMP3.sh` and `dist/es-music.sh` are CC0 1.0 so they can be adapted by packagers. FFmpeg (LGPL), SDL2, SDL2_ttf, FreeType, SQLite and the fonts keep their own licenses: see [licenses/THIRD-PARTY.md](licenses/THIRD-PARTY.md).

## Button layout per console

DavMP3 finds the gamepad's button and stick numbers in EmulationStation's `es_input.cfg` (`~/.emulationstation/` first, then `/etc/emulationstation/`), matching the joystick by GUID and then by name. R36 numbers are the fallback for anything missing. `controls.cfg` in the data folder only holds your overrides (commented template, `config_version=2`); an older file with the former R36 defaults is replaced by the template, an edited one is kept.
