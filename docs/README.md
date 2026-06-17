# Draft Simulator — Documentation

Terminal NBA draft simulator in C (ncurses). Python in `model/` trains ranking weights; C runs the draft UI and game loop.

## Index

### Architecture
- [Overview](architecture/overview.md) — vision, layers, what exists today
- [Data flow](architecture/data-flow.md) — files, formats, Python → C handoff
- [Module map](architecture/module-map.md) — planned C modules and responsibilities

### Implementation
- [Phases](implementation/phases.md) — build order from MVP to polish
- [Draft engine](implementation/draft-engine.md) — pick order, timer, CPU, rosters
- [Player scoring](implementation/player-scoring.md) — model formula in C
- [ncurses UI](implementation/ncurses-ui.md) — panels, input, refresh
- [Player card](implementation/player-card.md) — Fallout-style detail panel
- [Faces](implementation/faces.md) — low-res / ASCII headshot assets

### Specs
- [Game rules](specs/game-rules.md) — rounds, timer, draft order, teams
- [UI layout](specs/ui-layout.md) — screen regions and wireframe

## Quick links (repo)

| Path | Role |
|------|------|
| `main.c` | Entry point, command loop (prototype) |
| `filehelpers.c` | CSV load / free |
| `set.c` | Drafted-player hash set |
| `model/rank_players.py` | Reference scoring + ranking |
| `model/export_model.py` | Writes `model_params.csv` |
| `model/player_pool_YYYY.csv` | Player stats per season |
| `model/model_params.csv` | Bias + feature weights for C |
