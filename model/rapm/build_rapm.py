"""Build NET RAPM for 2022-23 from SCORE stint data (weighted ridge regression).

RAPM isolates a player's on-court impact from his teammates by regressing each
stint's point margin (per 100 poss) on a +1/-1 indicator of who was on the floor.
Ridge (the "R") shrinks noisy low-possession players toward zero.

  margin_s = sum_j  beta_j * X_sj   + noise,   weighted by possessions n_pos
  beta = (X^T W X + lambda I)^-1 X^T W margin

Each beta_j is player j's NET RAPM in points per 100 possessions. Net (not
split off/def) sidesteps the defense-signal problem: the scoreboard already
counts both ends.

Output: rapm/rapm_2223.csv with player_id, player_name, rapm.
"""
import csv
import gzip
import os

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
DATA_DIR = os.path.join(HERE, "data")
MATRIX = os.path.join(DATA_DIR, "nba_2223_season_rapm_data.csv.gz")
PLAYERS = os.path.join(DATA_DIR, "nba_2223_player_table.csv")
OUT = os.path.join(DATA_DIR, "rapm_2223.csv")

# Ridge penalty (possession units). Larger = more shrinkage toward 0.
LAMBDA = 2000.0

# Leading non-player columns in the design matrix.
META_COLS = ["game_id", "stint_id", "n_pos", "home_points",
             "away_points", "minutes", "margin"]


def load_matrix():
    with gzip.open(MATRIX, "rt", newline="") as f:
        reader = csv.reader(f)
        header = next(reader)
        player_ids = header[len(META_COLS):]
        n_meta = len(META_COLS)
        margin_i = META_COLS.index("margin")
        npos_i = META_COLS.index("n_pos")

        margins, weights, rows = [], [], []
        for row in reader:
            margins.append(float(row[margin_i]))
            weights.append(float(row[npos_i]))
            rows.append([np.int8(int(v)) for v in row[n_meta:]])
    X = np.array(rows, dtype=np.float64)
    return X, np.array(margins), np.array(weights), player_ids


def load_names():
    names = {}
    with open(PLAYERS, newline="") as f:
        for r in csv.DictReader(f):
            names[r["player_id"]] = r["player_name"]
    return names


def fit_rapm(X, y, w, lam):
    Xw = X * w[:, None]
    A = X.T @ Xw + lam * np.eye(X.shape[1])
    b = Xw.T @ y
    return np.linalg.solve(A, b)


def main():
    X, margin, npos, player_ids = load_matrix()
    print(f"Loaded {X.shape[0]} stints x {X.shape[1]} players. "
          f"Total possessions: {npos.sum():.0f}. lambda={LAMBDA}")

    beta = fit_rapm(X, margin, npos, LAMBDA)
    names = load_names()

    rows = sorted(zip(player_ids, beta), key=lambda t: t[1], reverse=True)
    with open(OUT, "w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["player_id", "player_name", "rapm"])
        for pid, val in rows:
            writer.writerow([pid, names.get(pid, ""), round(val, 3)])
    print(f"Wrote {len(rows)} player RAPMs to {OUT}\n")

    print("Top 20 NET RAPM (2022-23):")
    for pid, val in rows[:20]:
        print(f"  {val:+6.2f}  {names.get(pid, pid)}")


if __name__ == "__main__":
    main()
