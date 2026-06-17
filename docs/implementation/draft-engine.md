# Draft engine

## State

```c
#define TEAMS       30
#define ROUNDS      12
#define TOTAL_PICKS (TEAMS * ROUNDS)  // 360

typedef struct {
  int round;              // 1..ROUNDS
  int pick;               // 1..TOTAL_PICKS
  const char *user_team;  // 3-letter abbrev
  char *pick_order[TOTAL_PICKS];  // team on clock for each pick
  Player *rosters[TEAMS][ROUNDS];
  int roster_count[TEAMS];
  HashSet drafted_ids;    // Player-additional strings
} DraftState;
```

## Draft order

**Snake draft** for MVP — fair for a fantasy-style redraft:

| Round | Pick order |
|-------|------------|
| 1 | Team 0 → Team 29 |
| 2 | Team 29 → Team 0 |
| 3 | Same as round 1 |
| … | Alternates |

Team order within round 1: alphabetical by abbrev, or random shuffle seeded once at `draft_init`. Document choice in [game-rules.md](../specs/game-rules.md).

Pick index for round `r` (1-based), slot `s` (0..29):

```
if r is odd:  team = order[s]
if r is even: team = order[29 - s]
```

## Pick flow

```
loop while pick <= TOTAL_PICKS:
  team = team_on_clock(state)
  if team == user_team:
    show UI with timer = 30
    wait for: pick (Enter), scroll, search, or timeout
    on timeout: auto-pick best available (or random — TBD)
  else:
    cpu_pick = draft_cpu_pick(state, available)
  apply_pick(state, player)
  pick++
```

## CPU logic

Positional roster bias — see [game-rules.md](../specs/game-rules.md#cpu-teams) for full spec.

### `draft_cpu_pick`

```c
Player *draft_cpu_pick(DraftState *d, Player *pool, int n) {
  Player *best = first_undrafted_by_score(pool, n, d);
  if (best == NULL) return NULL;

  int team_ix = team_index(d->pick_order[d->pick - 1]);
  if (roster_count_at_pos(d, team_ix, best->pos) < 2)
    return best;

  for each undrafted player p in score order:
    if (roster_count_at_pos(d, team_ix, p->pos) < 2)
      return p;

  return best;  // fallback
}
```

### Helpers

```c
int roster_count_at_pos(DraftState *d, int team_ix, const char *pos);
```

Walk `d->rosters[team_ix][0..roster_count-1]`, count matching primary position.

### Player struct addition

```c
char *pos;   // primary: "PG", "SG", "SF", "PF", "C"
```

Load from pool CSV column `Pos` (strip combo suffix after `-` for MVP).

### Later (V2)

- Per-team personality weights
- Small random jitter on score so order isn't identical every sim
- Fit bonus from RAPM / archetypes

## Timer

- Use `timeout(100)` — 100ms tick
- Decrement remaining ms each loop iteration
- Redraw clock every tick
- On 0: commit auto-pick, advance

Non-blocking input: `getch()` returns `ERR` when no key; still update timer.

## Validation

- Reject pick if player already drafted
- Reject pick if not user's turn
- Ignore picks when CPU on clock (UI read-only except quit)

## Persistence

None for MVP. Optional later: save draft log to `drafts/sim_YYYYMMDD.csv`.
