# DavMP3

Custom MP3 player for DavOS (arm64, Debian Trixie). Two programs:

- `davmp3d`: playback engine (FFmpeg decode, gapless, crossfade, 5-band EQ, sleep timer, resume, headphone route). Keeps playing when the UI closes.
- `davmp3`: SDL2 interface. Talks to the engine over a Unix socket (tab-separated text lines).

Install: unpack the CI zip to `/opt/davmp3/`. The launcher `davmp3.sh` can be copied anywhere (e.g. the Tools menu); it always uses `/opt/davmp3`. On Minimize it silences ES background music (`audio.bgmusic`) while the engine plays and restores your original setting on Exit (via `es-music.sh`, which restarts ES).

Test the engine by hand: `davmp3ctl STATUS`, `davmp3ctl QADD /roms/music/a.mp3`, `davmp3ctl PLAY`.

Build: `cmake -S . -B build && cmake --build build && ctest --test-dir build`.

Status: milestones M0 to M4 (engine, EQ, library, UI base, Now Playing, Main Menu, Equalizer, Playlist, basic Library browsing). See the project thread for what is left.
