# Game rules

## Setup

1. User selects their team (3-letter abbrev, e.g. `PHI`)
2. Load player pool for chosen season (default `2026`)
3. All 30 teams start with empty rosters
4. Draft begins at pick 1

## Format

| Setting | Value |
|---------|-------|
| Teams | 30 (NBA abbreviations) |
| Rounds | 12 |
| Total picks | 360 |
| Draft order | Random shuffle (same order each round) |
| Player pool | All players in pool CSV, ranked by model score |
| Trades | Not supported — picks are final once made |

## Snake order

- **Round 1:** pick 1 → 30 (fixed team order)
- **Round 2:** pick 30 → 1
- **Round 3+:** alternates each round

Team order for round 1: alphabetical by abbrev (MVP). Random shuffle is an optional variant.

## User pick clock

- **30 seconds** when user's team is on the clock
- Timer visible in UI
- **On timeout:** auto-select highest-ranked available player (MVP)
- User can scroll/search while timer runs

## CPU teams

CPU GMs follow the same rank model as the user, but with a simple **positional bias** so rosters look intentional instead of "always take the best guy."

### Positions

- Each player has a **primary position** from Basketball Reference (`Pos` in `per36s/` — e.g. `PG`, `SG`, `SF`, `PF`, `C`).
- Multi-position labels (e.g. `PG-SG`, `PF-SF`) use the **first** listed slot as primary for MVP.
- **Data requirement:** `Pos` must be on the player pool CSV (add to `build_player_pool.py` when implementing).

### Roster cap per position

- A CPU team may draft **at most 2 players** at the same primary position.
- With 12 rounds, this nudges teams toward balance without hard quotas.

### Pick algorithm (MVP)

Given available players sorted by model score (best first):

1. Let **A** = highest-ranked undrafted player.
2. If the CPU roster has **fewer than 2** at **A**'s position → draft **A**.
3. Otherwise → draft the **highest-ranked undrafted player** whose position the CPU has **fewer than 2** of.
4. **Fallback:** if every remaining player would exceed a cap (unlikely with 12 picks), take **A** anyway.

```
Example: BOS has 2 PGs already. #1 overall is a PG → skip.
         Next pick: best available SG/SF/C/PF with < 2 on roster.
```

### What this does *not* do yet (later)

- Team-specific biases (e.g. OKC prefers length)
- Random reach / smoke picks
- User auto-pick on timeout uses the same algorithm (optional — can stay "best overall" for user)

### UX

When a CPU picks, briefly show why if useful: `"LAL selects [Player] (needs frontcourt)"` — optional for MVP.

## Drafted players

- Each player draftable once
- Duplicate pool rows (same player on multiple teams in source data) merged to highest-MP row

## Win / end condition

- Draft ends after pick 360
- Show final roster for user's team + full draft log
- No simulation of games or standings (out of scope)

## Open decisions

- [ ] Round 1 order: alphabetical vs random seed
- [ ] Timeout behavior: same positional algorithm as CPU vs always best overall
- [ ] Multi-position players: primary-only vs count toward all listed positions
- [ ] Allow quit mid-draft with partial save?
