# 0016 — Themes are colours and sizes, without images

- **Status:** Accepted (supersedes the image and SVG part of ADR 0007)
- **Date:** 2026-12-01
- **Deciders:** maintainer + agent session

## Context

ADR 0007 planned themes as `theme.ini` plus PNG/SVG assets, with SVG "pre-rendered or decided
in M3". Loading SVG needs QtSvg (a new Qt module, ADR 0002) or a renderer of our own; images
in general add decoding work at startup and memory, and qkrellm draws nothing but rectangles
and bitmap text. GKrellM-style textured or bevelled skins are explicitly not a goal
(ADR 0009). The maintainer chose simple themes (M3 design, section 6.9).

## Decision

- A theme is a single `theme.ini` with the `ui::Theme` values: eight colours (`#rrggbb` or
  `#aarrggbb`) and three sizes (panel width, default chart height, padding). No images.
- Built-in themes `dark` (the defaults) and `light` are compiled in as resources; user themes
  live in `$XDG_DATA_HOME/qkrellm/themes/<name>/theme.ini` (a user theme may replace a
  built-in name). Missing or invalid keys keep the default theme's values, with a warning.
- The application icon stays a pre-rendered PNG (ADR 0014): not a theme asset.

## Consequences

- No new dependency, no image decoding on the default path; a theme costs one small INI read.
- No textures, gradients or bevels. If images are ever wanted, PNG through QtGui needs no new
  module; that would be a new ADR.
- Format reference: `docs/themes.md`.
