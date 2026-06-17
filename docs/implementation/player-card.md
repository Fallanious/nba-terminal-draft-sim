# Player card

Fallout-inspired detail panel shown when a player is highlighted in the list.

## Content

| Field | Source |
|-------|--------|
| Name | `Player` |
| Team / year | `team`, `year` |
| Model score | computed `score` (see rank transparency below) |
| Minutes | `MP` |
| Scoring | `2P`, `3P`, `FT` (per 36) |
| Rebounding | `ORB`, `DRB` |
| Playmaking / defense | `AST`, `STL`, `BLK` |
| Misc | `TOV`, `PF` |

## Layout (example)

```
┌─────────────────────────────────────┐
│  ┌────────┐                         │
│  │  face  │  JALEN JOHNSON          │
│  │  art   │  ATL · 2026             │
│  └────────┘  SCORE: +8.21           │
│                                     │
│  Rank: per-36 stats → predicted     │
│  on/off net impact (+/− per 100)    │
│                                     │
│  OFFENSE          DEFENSE           │
│  2P   6.8         STL  1.3          │
│  3P   1.7         BLK  0.4          │
│  FT   4.3         DRB  9.1          │
│  AST  8.0                           │
│                                     │
│  "Versatile forward with..."        │
└─────────────────────────────────────┘
```

## Rank transparency

Always show how the score is built. Minimum on the card:

```
Rank: per-36 box stats → predicted on/off net impact
```

Optional expand (second line or `?` key):

```
Inputs: 2P/2PA, 3P/3PA, FT/FTA, ORB, DRB, AST, STL, BLK, TOV, PF (per 36 min)
Target: on-court vs off-court team +/- (BBR on/off splits)
```

In the **list panel**, column header `Score` with a footnote in the footer:

```
Score = predicted on/off impact from per-36 stats
```

Use a `+` prefix for positive scores when space allows (`+8.21`).

## Bio text (MVP)

No prose database yet. Options:

1. **Static template** by top stat (high AST → "Playmaker")
2. **Placeholder** — `"No scouting report."`
3. **Later** — CSV column or generated blurbs

## Drawing

```c
void draw_player_card(WINDOW *win, Player *p, const char *face_lines[], int face_h) {
  box(win, 0, 0);
  // title row
  mvwprintw(win, 1, 2, "%s", p->name);
  // stats in two columns
  // face: mvwprintw for each line at fixed col/row
}
```

Uppercase name is optional stylistic choice (Fallout vibe).

## When user is not on clock

Card still updates on scroll — preview only. Enter does nothing (or shows "Not your pick").

## Pick confirmation

On Enter when on clock:

1. Flash footer: `"Draft Jalen Johnson? [Enter yes / any key no]"`
2. Or immediate pick with undo disabled for MVP
