# Visualizer plugins

A visualizer plugin is a folder placed in `visualizers/` beside the `davmp3` folder (or in `<music folder>/visualizers`).
DavMP3 only hosts it: the plugin's Lua script does all the drawing. The Main Menu lists it under **Visualization**.

```
visualizers/MyPlugin/
  plugin.lua        required: the whole plugin (Lua 5.4 source)
  images, fonts...  whatever plugin.lua loads, relative to this folder
```

## The script

It runs once when DavMP3 starts (top level: build tables; no drawing yet) and must return a table:

| Field | |
|---|---|
| `name` | required. The name shown in the Visualization list. |
| `draw(ctx)` | required. Draws the full screen. |
| `on_open(options)` | optional. Called each time the full screen is opened (or switched to), before the first `draw`, with the chosen value of each option. Good for picking a random look. |
| `draw_bar(ctx)` | optional. Draws the small version in the Now Playing box; return `true` when it drew. |
| `options` | optional. Menu rows under Visualization: `{ {key="type", title="Cassette Type", icon="disc", values={"A","B"}}, ... }`. `icon` is `disc`, `list`, `note` or `bars`. The choice is saved as `visualizer_<key>` in settings.ini. |
| `buttons`, `default_focus` | optional. Button actions of the full screen (`prev`, `play`, `pause`, `next`): Left/Right move the focus (1-based), A presses it. The script draws the highlight. |
| `seek_step_ms`, `seek_ramp_ms`, `seek_max_ms`, `seek_delay_ms`, `seek_rate_ms` | optional numbers for left-stick seeking on the full screen. First step (default 1000 ms, 100 to 60000), extra ms added per held repeat (1500, 0 to 20000), largest step (60000, up to 600000), hold time before repeating starts (380 ms, 0 to 5000) and time between repeats (80 ms, 20 to 2000). Out-of-range values are clamped. |

`ctx`: `x y w h` (area to draw in), `artist title source` (source = playlist or folder the queue came from, may be empty),
`spin` (1 playing, 0 still, negative = reverse while seeking), `playing`, `left right` (output levels 0-255), `focus` (1-based or nil),
`now` (ms), `pastel` (the Visualizer Colour setting), `options` (chosen value of each option; the first when unset).

## The `dav` API

Coordinates are screen pixels; colours are 0-255.

| | |
|---|---|
| `dav.log(text)` | writes to the log |
| `dav.exists(file)` | true when the file exists in the plugin folder (to find optional files, e.g. `font1.ttf` or `font1.otf`) |
| `dav.image(file)` -> `id, w, h` | loads once (nil if missing). Paths are relative to the plugin folder; no `..` |
| `dav.draw(id, x, y, w, h [, alpha, r, g, b, add])` | draws an image (colour tint; `add` = additive light) |
| `dav.animation(file)` -> `id, w, h, total_ms` | animated GIF, decoded once |
| `dav.animation_draw(id, t_ms, x, y, w, h)` | frame at time `t_ms` (wraps) |
| `dav.fill(x, y, w, h, r, g, b [, a])`, `dav.rrect(x, y, w, h, radius, r, g, b [, a])` | rectangles |
| `dav.clip(x, y, w, h)`, `dav.unclip()` | clip rectangle |
| `dav.glow(kind, x, y, w, h, r, g, b, a)` | soft light, `kind` 1 round, 2 square |
| `dav.font(file, size)` -> `id` | TrueType/OpenType font |
| `dav.text_size(font, text)` -> `w, h`; `dav.has_glyphs(font, text)` | measuring |
| `dav.text(font, text, x, y, r, g, b [, a])` | draws text, top-left at x, y |
| `dav.ui_text(text, x, y, w, h, r, g, b)` | the player's own font, centred, shortened to fit (for CJK) |

## Sandbox

The script has `string`, `table`, `math`, `utf8` and the basic functions only: no `io`, `os`, `debug`, `load`, `require` or `dofile`.
It can read files only through `dav` and only from its own folder. It is limited to 96 MB of memory and a fixed number of Lua instructions per call.
A script that errors or runs too long is switched off, the error goes to the log, and the built-in Spectrum is shown instead.
