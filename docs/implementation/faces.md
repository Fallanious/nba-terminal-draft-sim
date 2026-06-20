# Face assets

Low-res terminal portraits for the player card panel.

## ID convention

Filename = `Player-additional` slug from the pool CSV:

```
assets/faces/johnsja05.txt
assets/faces/alexani01.txt
```

Missing file → draw a generic silhouette (ASCII block or empty box).

## Target size

- **Width:** 24 characters
- **Height:** 14 lines (28 logical px tall via half-blocks)
- **Style:** 12-tone shading, shadow lift, soft edges (min tone floor — less pure black)
- Fits inside card panel without dominating the screen

## Generation pipeline (offline)

Recommended tool chain:

1. Source image — run `python model/scrape_headshots.py 2026` → `assets/headshots/{player_id}.jpg`
2. Convert with half-block Unicode (`▀▄█`) via `python3 scripts/render_faces.py --all`
3. Save as UTF-8 text, one terminal row per line (24 cols × 14 rows = 24×28 logical px)

Example:

```bash
python3 scripts/render_faces.py wembavi01
python3 scripts/render_faces.py --all
```

## Loading in C

```c
char **load_face_art(const char *player_id, int *line_count);
// fopen assets/faces/<id>.txt
// read lines into strdup'd array
// return NULL if missing
```

Call when highlighted player changes; cache last loaded id to avoid re-read every frame.

## UTF-8

Half-block faces require a UTF-8 terminal (`setlocale(LC_ALL, "")` is set in `ui_init`).

## Scope

Don't block draft sim on full league coverage. Ship with ~10 sample faces; batch-generate rest later.

## Legal note

Headshots may be subject to licensing if distributed. For personal/local use, pre-rendered assets in a private repo is typical.
