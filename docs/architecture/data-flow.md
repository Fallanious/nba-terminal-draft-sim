# Data flow

## Files the simulator reads

### Player pool — `model/player_pool_YYYY.csv`

One row per player-team stint. Columns include:

```
Player, team, year, MP, Player-additional, Pos, 2P, 2PA, ...
```

- **`Pos`** — primary position for CPU draft logic (from `per36s/`; add via `build_player_pool.py`)
- **`Player-additional`** — Basketball-Reference slug; stable ID for dedupe and face assets.
- **`MP`** — minutes played; used to filter and to dedupe players who appear on multiple teams (keep highest-MP row).

Loaded via `initDraftCSV()` in `filehelpers.c` today. Long term: parse into a typed `Player` struct array instead of raw string grid.

### Model params — `model/model_params.csv`

Exported by `model/export_model.py`. One row per term:

```
feature, mean, std, weight
BIAS, 0.0, 1.0, <bias>
2P, <mean>, <std>, <weight>
...
```

C loads once at startup. Score formula (matches `rank_players.py`):

```
score = bias + Σ ((value[feat] - mean) / std) * weight
```

**User-facing meaning:** inputs are per-36 box stats; the score is presented as **predicted on/off net impact** (see [player-scoring.md](../implementation/player-scoring.md)). Training target for the player model is BBR on/off splits (`build_onoff.py`); current `model_params.csv` may still come from team-level `NRtg` until export is switched to `playerLR.py`.

### Optional pre-ranked export

Python can write `data/players_2026_ranked.csv` with a precomputed `score` column so C skips re-scoring during dev. Production path: score in C so a single pool + params pair is enough.

### Face assets — `assets/faces/<Player-additional>.txt`

Pre-rendered ASCII art, one file per player. See [faces](../implementation/faces.md).

## Python pipeline (offline)

```
per36 stats CSVs
    → build_player_pool.py / player_pool_YYYY.csv
    → per36LR.py (train)
    → export_model.py → model_params.csv
    → rank_players.py (verify rankings)
```

RAPM work in `model/rapm/` is separate; may feed future team-fit features, not the MVP ranker.

## C runtime flow

```
1. Load model_params.csv  → ModelParams struct
2. Load player_pool_YYYY.csv → Player[] via draftCSV or dedicated parser
3. Dedupe by Player-additional (keep max MP)
4. Score each player → sort descending
5. Init draft state (order, rosters, drafted set)
6. ncurses loop until draft complete
7. Free all heap
```

## Dedupe rule

A player on multiple teams in the source data gets one pool row: keep the stint with the largest `MP` (same as `rank_players.py` `dedupe_traded`).

## Year selection

User picks season year at start (default `2026`). Pool path: `model/player_pool_<year>.csv`.
