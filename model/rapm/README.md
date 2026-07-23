# RAPM pipeline (from Basketball-Reference play-by-play)

Build multi-year RAPM from scratch: scrape bbref box + PBP, reconstruct
on-court lineups, count possessions per stint, run weighted ridge regression.

## Layout

```
rapm/
  pbp_lineups.py          # parse PBP, infer period starters, validate lineups
  build_stints.py         # one game -> stint table (possessions + margin)
  season_runner.py        # batch scrape a full season (resumable)
  build_rapm_from_stints.py   # ridge on OUR stint files -> our_rapm_{year}.csv
  build_rapm.py           # ridge on SCORE reference matrix (sanity check)
  compare_rapm.py         # correlate our RAPM vs SCORE
  rapm_model.py           # box stats -> RAPM vs on/off (uses parent model/)
  data/
    stints/{game_id}.csv  # per-game stint tables
    player_names_{year}.csv
    our_rapm_{year}.csv   # output from our pipeline
    rapm_2223.csv         # SCORE reference (2022-23)
    nba_2223_*            # SCORE raw files (optional baseline)
```

## Quick start

```bash
cd model/rapm

# 1. Validate lineup reconstruction (should be ~0 violations)
python3 pbp_lineups.py --batch 10

# 2. Build stints for one game
python3 build_stints.py 202210180BOS

# 3. Scrape a full season (long; resumable)
python3 season_runner.py 2023

# 4. Fit RAPM from scraped stints
python3 build_rapm_from_stints.py 2023

# 5. Compare against SCORE reference (needs full season for high correlation)
python3 compare_rapm.py
```

## Stint format

Each row = one span where the same 10 players are on the floor:

| column | meaning |
|--------|---------|
| away_lineup / home_lineup | bbref player IDs, sorted, joined by `_` |
| n_pos | possessions (FGA + 0.44*FTA + TOV - OREB) |
| away_points / home_points | points scored in the stint |
| margin | (home - away) / n_pos * 100 |

## Notes

- Lineup inference handles quarter-break returns (validated 99.98% on early games).
- Partial-season stints produce noisy RAPM; finish `season_runner` before trusting ranks.
- `rapm_model.py` imports box-model code from the parent `model/` directory.
