# DavMP3 theming

Themes are folders in `/roms/music/themes/` (set `themes_dir` in `settings.ini` to use another place).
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

### [fonts]

`role = file.ttf` and `role_size = design units`. Files are looked up in the assets folder.
Roles: `title`, `pixel`, `pixel_small`, `body`, `list`, `body_bold`, `small`, `time`, `batt`, `batt_small`.
A missing file or size keeps the built-in one. Built-in fallback fonts still cover CJK text.

### Views

The Equalizer (`eq`) and Folders (`folders`) views may override colours and fonts for that view only.
Anything they do not set comes from the main interface.

```ini
[colors.eq]
slider_fill = #ffd54f

[fonts.folders]
list_size = 34
```

See `themes-example/` for two complete examples.
