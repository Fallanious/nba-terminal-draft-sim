# Player scoring

C implementation should mirror `model/rank_players.py`.

## What the rank means (user-facing)

Be transparent in the list and player card. The score is **not** a raw stat — it is a **model estimate** of how much a player moves team performance.

**Suggested label (list header or card footer):**

> Rank score: predicted **on/off net impact** (+/− per 100 possessions), from **per-36 minute** box stats.

Breakdown for curious users (tooltip, card footnote, or `?` help screen):

| Piece | Meaning |
|-------|---------|
| **Inputs** | Per-36 rates: 2P, 2PA, 3P, 3PA, FT, FTA, ORB, DRB, AST, STL, BLK, TOV, PF |
| **Target (training)** | On/off court splits from Basketball Reference — team ORtg and opp ORtg with the player on vs off the floor; **net** = combined impact |
| **Score** | Linear model: weighted sum of standardized per-36 inputs → one number; higher = better predicted impact |

Plain-language one-liner:

> "We rank players by predicting their on/off plus-minus from how they produce per 36 minutes."

Do **not** hide that this is a statistical estimate. Show the score with 1–2 decimal places and avoid implying it is actual RAPM or a single-season on/off result.

## Training pipeline (reference)

Two related models exist in `model/`:

| Script | Level | Target | Used for sim today? |
|--------|-------|--------|---------------------|
| `per36LR.py` | Team-season | Season net rating (`NRtg`) | Yes — `export_model.py` → `model_params.csv` |
| `playerLR.py` | Player | On/off offense & defense (`off_onoff`, `def_onoff`) | Planned — better match for user-facing copy above |

Before launch, either export weights from `playerLR.py` (recommended if copy mentions on/off) or adjust the label to say "predicted net-rating impact" until export catches up.

On/off data is scraped by `build_onoff.py` into `model/onoffratings/onoffYYYY.csv`.

## Formula

```
score = bias + Σ  ((raw[feature] - mean) / std) * weight
```

- Missing or empty stat → `0.0`
- `std == 0` → treat as `1.0` (Python export already avoids zero std)

## Features

From `per36LR.py` / `model_params.csv` (per-36 rates):

`2P, 2PA, 3P, 3PA, FT, FTA, ORB, DRB, AST, STL, BLK, TOV, PF`

Map CSV column names to feature indices when parsing the pool row.

## Loading params

Parse `model/model_params.csv`:

```c
// Pseudocode
while (read row) {
  if feature == "BIAS")
    params.bias = weight;
  else
    params.terms[n++] = { feature, mean, std, weight };
}
```

Keep term order consistent with CSV row order (excluding BIAS).

## Dedupe

Before scoring, collapse duplicate players:

```
key = Player-additional (fallback: Player name)
keep row with max(MP)
```

## Sort

`qsort` by `score` descending. Stable tie-break: alphabetical by name.

## Verification

```bash
python model/rank_players.py 2026 0 25
# compare to C rank command top 25
```

Scores should match within floating-point tolerance (~1e-4).

## Optional pre-export

Python one-liner extension to `rank_players.py`:

```python
# write data/players_2026_ranked.csv with score column
```

Useful while C parser is incomplete; remove once C scores natively.
