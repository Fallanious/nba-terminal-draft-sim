# Overview

## Vision

A terminal NBA draft simulator where the user picks a team and drafts from a ranked player pool. Everyone starts from scratch — no real-world draft order. Players are ranked by a linear model trained in Python; the sim runs in C with an ncurses UI.

Core experience:

- Scroll or search a ranked list of available players
- View a Fallout-style terminal card (stats + optional face art)
- 30-second pick clock when you're on the clock
- 12 rounds, all 30 teams
- CPU teams pick using the same ranking model

## Two layers

```
┌─────────────────────────────────────┐
│  model/  (Python)                   │
│  Train weights, build player pools  │
│  Export model_params.csv            │
└─────────────────┬───────────────────┘
                  │ data files
                  ▼
┌─────────────────────────────────────┐
│  C + ncurses  (simulator)           │
│  Load pool, score, sort, draft UI   │
└─────────────────────────────────────┘
```

Python owns experimentation and retraining. C owns runtime: fast loads, interactive UI, deterministic draft loop.

## What exists today

| Component | Status |
|-----------|--------|
| `filehelpers.c` — `draftCSV` struct, load/free | Working |
| `set.c` — hash set for drafted names | Working |
| `main.c` — text menu, ncurses hello-world, CSV debug | Prototype |
| `main.c` `2025` command — replay real 2025 draft order | Prototype |
| `model/rank_players.py` — score + rank players | Working |
| `model/export_model.py` — export weights to CSV | Working |
| Draft engine (12 rounds, timer) | Not started |
| ncurses list / card UI | Not started |
| Face assets | Not started |

## Design principles

1. **Precompute in Python when convenient** — weights, optional pre-scored CSV. Keep C scoring simple and auditable.
2. **Stable player IDs** — use `Player-additional` (e.g. `johnsja05`) for faces, dedupe, and roster keys.
3. **One screen, many panels** — single ncurses window split into regions; no nested subwindows until needed.
4. **Phased delivery** — ranked list in terminal first, then ncurses, then card, then faces.

## Out of scope (for now)

- Team-fit / lineup synergy (RAPM interactions)
- Multiplayer networking
- Real NBA draft lottery logic

See [phases](../implementation/phases.md) for build order.
