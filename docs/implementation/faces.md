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

- **Width:** 16–24 characters
- **Height:** 8–12 lines
- Fits inside card panel without dominating the screen

## Generation pipeline (offline)

Recommended tool chain:

1. Source image — Basketball-Reference headshot URL or manual PNG
2. Convert with **jp2a**, **ascii-image-converter**, or custom Python (Pillow + threshold)
3. Save as plain text, one row per line
4. Optional: map to half-block Unicode (`▀▄`) for 2× vertical resolution

Example script location (to create): `scripts/render_faces.py`

```bash
jp2a --width=20 headshots/johnsja05.png > assets/faces/johnsja05.txt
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

If using half-blocks, ensure terminal UTF-8 and ncurses wide-char support (`ncursesw`). MVP can stick to ASCII `.#@` shades for compatibility.

## Scope

Don't block draft sim on full league coverage. Ship with ~10 sample faces; batch-generate rest later.

## Legal note

Headshots may be subject to licensing if distributed. For personal/local use, pre-rendered assets in a private repo is typical.
