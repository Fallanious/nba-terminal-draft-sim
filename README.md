# Draft Sim

Terminal NBA draft simulator written in C (ncurses), with a Python data pipeline that scrapes and models player stats.

## Modes

| Command | Mode |
|---------|------|
| `sim` | 2026 full-league redraft — players ranked by a trained on/off impact model |
| `fantasy` | Yahoo 9-cat H2H fantasy draft — snake order, category tracker, punt-aware CPU teams |
| `rookie` | 2025 rookie class draft |
| `2025` | Legacy text-only replay of the 2025 NBA draft |
| `quit` | Exit |

## Build and run

Requires a C compiler and ncurses.

```bash
gcc -Wall -Wextra -o out main.c -lncurses
./out
```

Type a mode command at the prompt.

## Project layout

| Path | Role |
|------|------|
| `main.c` | Entry point and command loop |
| `sim_ui.c` | Draft engine + ncurses UI (all sim modes) |
| `filehelpers.c` | CSV loading |
| `set.c` | Drafted-player hash set |
| `model/` | Python scrapers (Basketball Reference, nba.com) and model builders |
| `assets/faces/` | Pre-rendered ASCII player headshots |
| `scripts/render_faces.py` | Generates face assets from headshots |
| `drafts/` | Historical draft CSVs |
| `docs/` | Architecture and implementation notes |

## Data pipeline

The C app reads pre-built CSVs from `model/`. To refresh them:

```bash
# Redraft sim (player_features_YYYY.csv)
python3 model/scrape_per36.py 2026
python3 model/build_player_features.py 2026

# Fantasy pool (player_fantasy_YYYY.csv)
python3 model/scrape_per_game.py 2025
python3 model/build_fantasy_pool.py 2025
```

Ranking weights come from a linear regression of box-score stats onto net on/off rating (`model/playerLR.py`, exported by `model/export_player_model.py`).

## Fantasy mode highlights

- Configurable team count (2-30), fixed snake order
- 9-cat category tracker comparing your roster averages to the other teams in the draft
- Realism-weighted board (stars rank near real ADP, not raw z-sum)
- CPU teams draft with punt-build awareness and pick-to-pick variance
- Three suggestion lenses (`c` to cycle): flip close categories, best marginal value, stack strengths
- Post-draft standings screen with per-category ranks for every team

## Docs

See [docs/README.md](docs/README.md) for the architecture index.
