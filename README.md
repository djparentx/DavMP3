# DavMP3

Custom MP3 player for DavOS (arm64, Debian Trixie). Two programs:

- `davmp3d`: playback engine (FFmpeg decode, gapless, crossfade, 5-band EQ, sleep timer, resume, headphone route). Keeps playing when the UI closes.
- `davmp3`: SDL2 interface. Talks to the engine over a Unix socket (tab-separated text lines).

Install: unpack the CI tarball to `/opt/davmp3/`, run `/opt/davmp3/davmp3.sh`.

Test the engine by hand: `davmp3ctl STATUS`, `davmp3ctl QADD /roms/music/a.mp3`, `davmp3ctl PLAY`.

Build: `cmake -S . -B build && cmake --build build && ctest --test-dir build`.

Status: milestones M0 to M4 (engine, EQ, library, UI base, Now Playing, Main Menu, Equalizer, Playlist, basic Library browsing). See the project thread for what is left.
