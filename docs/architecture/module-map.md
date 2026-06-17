# Module map

Target layout for the C simulator. Files marked *(exists)* are in the repo today.

```
draft/
├── main.c                    *(exists)* entry, menu → draft session
├── filehelpers.c             *(exists)* generic CSV grid load/free
├── set.c                     *(exists)* drafted-player hash set
├── src/                      (planned split from main.c)
│   ├── player.c              Player struct, parse pool, dedupe, sort
│   ├── model.c               load model_params.csv, score_player()
│   ├── draft.c               order, clock, rosters, CPU pick, advance
│   └── ui/
│       ├── draft_screen.c    layout, main loop glue
│       ├── list_panel.c      scrollable ranked list + search
│       ├── card_panel.c      Fallout-style detail view
│       └── timer.c             30s countdown via ncurses timeout
├── assets/faces/             ASCII headshots by player id
├── data/                     optional pre-exported ranked CSVs
├── model/                    Python training (unchanged)
└── docs/                     this folder
```

## Module responsibilities

### `main.c`
- Parse CLI or show team-select prompt
- Call `player_pool_load`, `model_load`, `draft_run`
- Handle errors, cleanup on exit

### `filehelpers.c`
- Generic `draftCSV` for any CSV grid
- May stay as low-level helper; player-specific parsing moves to `player.c`

### `player.c`
```c
typedef struct {
  char *name;
  char *id;       // Player-additional
  char *team;
  char *pos;      // primary position (PG/SG/SF/PF/C) for CPU draft logic
  int year;
  double mp;
  double score;
  double stats[N_FEATURES];  // or named fields matching FEATURES
} Player;
```
- `player_pool_load(path, ModelParams *) → Player[]`
- `player_dedupe(players)`
- `player_sort_by_score(players)`

### `model.c`
```c
typedef struct {
  double bias;
  FeatureTerm terms[N_FEATURES];  // name, mean, std, weight
} ModelParams;
```
- `model_load(path) → ModelParams`
- `score_player(Player *, ModelParams *) → double`

### `draft.c`
```c
typedef struct {
  int round;           // 1..12
  int pick_index;      // 0..359
  char *order[360];    // team abbrev per pick
  char *user_team;
  Player *rosters[30][12];
  HashSet drafted;     // by player id
} DraftState;
```
- `draft_init(user_team, num_rounds)`
- `draft_on_clock(DraftState *) → team abbrev`
- `draft_apply_pick(DraftState *, Player *)`
- `draft_cpu_pick(DraftState *, Player available[]) → Player *` — positional cap (max 2 per primary position)

### `ui/*.c`
- No business logic; read `DraftState` + `Player[]`, draw panels, return user actions
- `ui_list_panel`: cursor, page up/down, `/` search filter
- `ui_card_panel`: draw box + stats + face file if present
- `ui_timer`: non-blocking countdown using `timeout(100)` + `getch()`

## Dependencies

- **ncurses** — UI
- **libc** — FILE, malloc, strtod
- No JSON/XML libs; CSV only

## Python modules (reference only)

| File | Use |
|------|-----|
| `rank_players.py` | Canonical scoring + sort |
| `export_model.py` | Regenerate `model_params.csv` |
| `per36LR.py` | Feature list + training |

When implementing `model.c`, keep feature column order identical to `per36LR.FEATURES`.
