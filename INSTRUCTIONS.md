# DavMP3 instructions

## Features

- Plays MP3, FLAC, OGG, WAV and other audio with gapless playback and optional crossfade (1 to 12 s).
- 5-band or 10-band equalizer with presets and two custom slots, with separate presets for speaker and headphones.
- Library with artists, albums, tracks, search, favorites, playlists (M3U8) and a folder browser.
- Queue with reorder, shuffle, repeat, sleep timer, and resume where you stopped.
- Visualizers: spectrum, bars, oscilloscope, VU meter.
- Minimize to EmulationStation and keep playing. The music engine runs separately from the screen app.
- Music level (DavMP3-only volume) and mute, both independent of the system volume.
- Bluetooth: follows the system audio output, and headset buttons (play/pause, next, previous) work.
- Themes: built-in Default, Dark and Light, shipped DavAMP and DavTunes, and your own in `/roms/music/themes/` (see THEMING.md); a Pastel visualizer colour; 16 languages, battery in the header, dim on idle.

## Buttons

| Button | Action |
| --- | --- |
| D-pad | Move. Left/Right on the progress bar seek |
| A / B | Confirm / Back (they follow EmulationStation's A/B swap) |
| X | Random track (or the action shown in the footer) |
| Y | Favorite (or the action shown in the footer) |
| Start | Main Menu |
| Select (tap) | Visualizer |
| Select + A | Play / pause |
| Select + Start | Exit (stops the music) |
| Select + X / Y | Extra list actions, see the footer |
| L1 / R1 | Previous / next track (Settings > L1/R1 = Previous/Next). They change the preset or sort in some screens |
| Right stick up/down | Volume in 1% steps (Settings > Right stick = volume) |
| R3 | Mute / unmute DavMP3 (needs Right stick = volume On) |
| Left stick left/right | Seek, like the D-pad (Settings > Left stick = seek) |
| L3 | Play / pause (needs Left stick = seek On) |
| Power | Screen off / on |
| Fn or R3 + Power | Quick Shutdown (runs finish.sh) |
| Volume keys | System volume (handled by ogage). DavMP3 shows the level |

## Main Menu rows

Equalizer, Shuffle, Repeat Mode, Sleep Timer, Gapless Playback, Crossfade, Visualization, Visualizer Colour, Volume (slider, 1% steps), Dim (idle time), Music level, Library, Settings, Minimize, Exit.

## Minimize and Exit

- **Minimize** closes the screen and leaves the music playing. Start the launcher again to come back.
- **Exit** stops the music and closes everything.

## Settings you may want

- `settings.ini`: `dim_level` (10 to 95, default 95), `music_dir`, `playlists_dir`, `avrcp`, `language`, `logging`.
- Language is Auto (EmulationStation's language, then the system's) or any of the 16 supported.
- Button numbers are read from EmulationStation's `es_input.cfg` for your device, so each console variant gets its own layout. `controls.cfg` only holds overrides: remove the `#` in front of a line (`a`, `l3`, `r3`, `fn`, `axis_lx`, `axis_ry`...) to change it.
