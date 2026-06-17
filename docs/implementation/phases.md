# Build phases

Incremental delivery. Each phase should compile and be demo-able.

## Phase 0 — Docs & rules ✓

- [x] `docs/` folder
- [ ] Lock [game rules](../specs/game-rules.md) (rounds, order, timer)

## Phase 1 — Scoring in C (no ncurses)

**Goal:** Load pool + params, print ranked top 25 to stdout.

- [ ] `model.c` — parse `model_params.csv`
- [ ] `player.c` — parse pool into structs, dedupe, score, sort
- [ ] Wire into `main.c` behind a `rank` command
- [ ] Spot-check top 10 vs `python model/rank_players.py 2026`

**Done when:** C rankings match Python for the same year.

## Phase 2 — ncurses list panel

**Goal:** Scroll ranked available players in terminal.

- [ ] `initscr`, split window into list + footer
- [ ] Arrow keys / j-k scroll, highlight row
- [ ] `/` filter by substring on name
- [ ] `q` quit

**Done when:** Can browse full pool smoothly.

## Phase 3 — Draft engine

**Goal:** Full 12-round draft without fancy card UI.

- [ ] Snake draft order for 30 teams × 12 rounds
- [ ] Team select at start
- [ ] Drafted set — remove picked players from list
- [ ] 30s timer on user picks (`timeout` + display)
- [ ] CPU picks with positional cap (max 2 per primary position)
- [ ] Text log of picks

**Done when:** Can complete a full draft solo vs CPU.

## Phase 4 — Player card panel

**Goal:** Fallout-style detail when highlighting a player.

- [ ] Right panel: bordered box, name, team, score, stat rows
- [ ] Placeholder bio line (archetype or static text)
- [ ] Enter confirms pick when user is on clock

See [player-card.md](player-card.md).

## Phase 5 — Face assets

**Goal:** Low-res face in card panel.

- [ ] Asset pipeline script (Python + jp2a or similar)
- [ ] `assets/faces/<id>.txt` per player
- [ ] Card panel loads file if exists, else silhouette fallback

See [faces.md](faces.md).

## Phase 6 — Polish & fit (later)

- [ ] Draft board panel (recent picks)
- [ ] Your roster panel
- [ ] CPU variance (not always #1 available)
- [ ] Team-fit adjustments using RAPM / archetypes
