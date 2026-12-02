# Themes

A qkrellm theme is one INI file with colours and sizes — no images (ADR 0016). Choose it in
Preferences → General → Theme, or with `theme=<name>` in `[General]` of `qkrellm.conf`.

## Where themes come from

| Name | File |
|---|---|
| `dark` (default) | built in (`src/ui/themes/dark.ini`) |
| `light` | built in (`src/ui/themes/light.ini`) |
| any other | `$XDG_DATA_HOME/qkrellm/themes/<name>/theme.ini` (usually `~/.local/share/qkrellm/themes/<name>/theme.ini`) |

A user theme named `dark` or `light` replaces the built-in one. A configured theme that no
longer exists falls back to `dark`, with a warning on stderr, and Preferences shows it as
"(missing)" so it is not lost.

## Format

```ini
[Colors]
windowBackground=#202326   ; frame and gaps between panels, header background
chartBackground=#101214
chartGrid=#2a2e33          ; also the window frame
text=#eef1f5               ; values
dimText=#b4bcc8            ; labels, chart scale
seriesPrimary=#4fb3ff      ; CPU user, memory used, rx, read
seriesSecondary=#ff8a3d    ; CPU system, swap, tx, write, temperature chart
seriesMuted=#3a5a78        ; memory cache

[Sizes]
panelWidth=70              ; px, 40-400
chartHeight=36             ; px, 4-200: default height of charts (per panel: chartHeight in qkrellm.conf)
panelPadding=2             ; px, 0-10: around header text
```

Colours are `#rrggbb` or `#aarrggbb`. Every key is optional: a missing or invalid one keeps
the `dark` value. An invalid value, an unknown key or section (a typo) and a syntax error are
reported on stderr; theme names `.` and `..` are not themes.

## Example: a wider theme

`~/.local/share/qkrellm/themes/wide/theme.ini`:

```ini
[Colors]
seriesPrimary=#69db7c

[Sizes]
panelWidth=100
```
