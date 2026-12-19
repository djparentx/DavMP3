# DavMP3 theming

Themes are folders in `/roms/music/themes/` (set `themes_dir` in `settings.ini` to use another place) or in a `themes` folder next to the app folder (for example `/opt/themes`, where themes shipped with a build live).
Each theme folder holds a `theme.ini`. Pick one in Settings > Theme. Default, Dark and Light are built in.

Anything a theme leaves out, or gets wrong, falls back to the Default theme for that item.
Mistakes are written to the log (when logging is on) and never stop the app.

## theme.ini

Lines starting with `;` or `#` are comments. Names are not case sensitive.

```ini
[info]
name = My Theme
author = You
version = 1
assets = assets/        ; where fonts (and later images) live; relative to this folder, or an absolute path
```

### [colors]

`key = #RRGGBB` or `#RRGGBBAA`.

| Key | Used for |
|---|---|
| bg, bg_panel, bg_deep, footer | screen, list/queue panel, popups, footer bar |
| accent, line, rule, menu_sep | header line, progress, separators |
| sel, sel_text, play_row | selected row and its text, playing row |
| text, text_dim, artist | normal, secondary, artist text |
| btn_fill, btn_border, btn_focus, btn_focus_border | buttons |
| cursor_border, focus_ring, pick_border | focus outlines (queue, EQ, "moving" highlight) |
| track, progress_fill, progress_handle | progress bar |
| slider_track, slider_fill, slider_fill_off, knob, knob_border, knob_off, eq_tick | EQ and volume sliders |
| popup_border, field | popups, text entry box |
| heart | favourite mark |
| warn | warnings |
| vis_panel, vis_grid, vis_bg, meter_bg, meter_peak | visualizer |
| art_frame, art_bg | album art frame and empty background |
| bat_low, bat_mid, bat_ok, bat_bolt | battery indicator |
| glyph_ring, glyph_face, glyph_bg, glyph_text | A/B/X/Y button glyphs and the START pill |
| mute | mute icon |
| header_line | line under the top bar (`#00000000` hides it) |
| title_text, album_text, time_text | Now Playing track title, album line and elapsed / total times |

### [fonts]

`role = file.ttf` and `role_size = design units`. Files are looked up in the assets folder.
Roles: `title` (Now Playing track title), `pixel` (artist), `pixel_small` (album), `body`, `list`, `body_bold`, `small`, `time` (screen headings), `clock` (Now Playing times), `batt`, `batt_small`.
A missing file or size keeps the built-in one. Built-in fallback fonts still cover CJK text.

### [images]

PNG or JPG files (up to 2560 px on a side and 8 MB each), looked up in the assets folder.
Pictures are drawn for the 1448x1086 design screen and scale with the UI. A theme without a picture keeps the built-in drawing.
A picture can be set per screen shape too: the lookup order is `[images.<view>.<shape>]`, `[images.<view>]`, `[images.<shape>]`, `[images]`,
where shape is `square`, `standard` or `wide`. The value `none` cancels a picture set further down the list.

| Key | Used for |
|---|---|
| background | whole screen, scaled to cover it and cropped to fit (`background_fit = stretch` stretches it instead) |
| background_nohelp | optional; used instead of `background` while On-Screen Help is hidden |
| header, footer | stretched behind the top bar and the help bar |
| panel | list and queue panels (9-slice) |
| button, button_focus | the button row (9-slice). With only `button`, focus adds an outline in `btn_focus_border` |
| art_frame | frame drawn over the album art; it reaches `art_frame_slice` outside the art |
| icon_note, icon_speaker, icon_headphones, icon_prev, icon_next, icon_play, icon_pause, icon_folder, icon_list, icon_gear, icon_eq, icon_shuffle, icon_repeat, icon_clock, icon_gapless, icon_crossfade, icon_bars, icon_library, icon_minimize, icon_exit, icon_heart, icon_search, icon_disc, icon_up, icon_mute | replaces that icon, fitted into its box |

`<key>_slice = N` gives the corner size in image pixels for a 9-slice picture (for example `button_slice = 28`).

### [layout.<view>]

Moves or hides parts of a view. Each line is `element = x,y,w,h` or `element = hidden`.
Positions are in design units: the design screen is always 1086 units tall, and as wide as the screen's shape
requires (1448 for 4:3, about 1931 for 16:9, 1086 for square). Rectangles are clamped to the screen.
What you leave out keeps its built-in position. A section named `[layout.<view>.square]`, `.standard` or `.wide` applies only to square (narrower than 1200 units),
standard (about 4:3) or wide (wider than 1700 units) screens, and wins over the plain one.

| View | Elements |
|---|---|
| nowplaying | art, title, artist, album, line, progress, time_left, time_right, spectrum, queue, buttons, button1 to button5 |
| playlist | art, list, scroll, progress, spectrum, buttons, button1 to button4 |
| list | panel (Library, Settings and other lists) |
| eq | buttons, button1 to button4 (the Equalizer view only moves its button row) |

`buttons = x,y,w,h` is the whole button row, split evenly with `gap` between buttons; `buttonN` places a single button.
Any layout key can also be given as `<key>_nohelp` (for example `buttons_nohelp`); it is used instead while On-Screen Help is hidden.
Hidden elements are not drawn and cannot be focused. The Folders view cannot be re-laid-out.

### [buttons]

How the button row looks: `radius`, `border`, `border_focus` (design units), `gap` (used by `buttons`),
`icon_scale` (percent, 100 = normal) and `labels = hide` for icon-only buttons.

### [footer]

The on-screen help bar (shown or hidden by Settings > On-Screen Help):
`y` and `height` (design units), `align = left|center|right`, `x` (side margin), `gap` (between hints),
`glyph_radius` (size of the A/B/X/Y circles) and `menu = hide` to drop the Menu hint.
Pictures: `glyph_a`, `glyph_b`, `glyph_x`, `glyph_y` replace the button circles (any hint key: `glyph_<letter>`),
`start_pill` replaces the START pill, `footer` is the bar's background.

### Views

Views are `nowplaying`, `playlist`, `list` (Library, Settings and other lists), `eq`, `folders` and `visualizer`.
Each may override colours, fonts and images for that view only.
Anything they do not set comes from the main interface.

```ini
[colors.eq]
slider_fill = #ffd54f

[fonts.folders]
list_size = 34

[images.eq]
background = eq-background.png
```

### [nowplaying]

`queue_style = numbered` shows the queue as `01  Title  03:37` rows like the Playlist screen, and `queue_row` sets the row height (design units, default 50).

More options (all off unless set):
- `queue_header = show` adds a heading row inside the queue panel ("Playlist (12 Tracks)"); `queue_header_height` sets its height.
- `sel_radius = N` rounds the highlighted row; `progress_radius = N` rounds the progress bar.
- `reflection = on` draws a faded mirror image under the album art and under the spectrum bars.

### [header]

`text = #RRGGBB` sets the text colour of the top bar (for a light header picture); `shuffle = always` shows the shuffle icon even when shuffle is off.
`[footer]` accepts `text = #RRGGBB` the same way.

### [info]

`vis_color = Default|Pastel` is the visualizer colour the theme starts with. The Visualizer Colour row in the main menu overrides it.

A `;` after a space ends a value, so you can comment a line. See `themes-example/` for complete examples: Amber (colours), Terminal (fonts), Neon (pictures), Compact (layout, buttons, footer). DavAMP (in `themes/DavAMP`) and DavTunes (in `themes/DavTunes`, assets drawn by `make-assets.py`) are the full examples that ship with DavMP3.
