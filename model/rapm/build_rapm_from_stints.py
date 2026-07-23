"""Build NET RAPM from OUR scraped stint files (data/stints/*.csv).

Same weighted-ridge math as build_rapm.py, but constructs the +1/-1 design
matrix ourselves from the home/away lineups instead of reading SCORE's matrix.

  beta = (X^T W X + lambda I)^-1 X^T W margin

Usage: python build_rapm_from_stints.py [season_end_year]   (default 2023)
"""
import csv
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
STINTS_DIR = os.path.join(HERE, "data", "stints")
LAMBDA = 2000.0


def load_stints():
    rows = []
    for fname in sorted(os.listdir(STINTS_DIR)):
        if not fname.endswith(".csv"):
            continue
        with open(os.path.join(STINTS_DIR, fname), newline="") as f:
            for r in csv.DictReader(f):
                rows.append(r)
    return rows


def load_names(year):
    path = os.path.join(HERE, "data", f"player_names_{year}.csv")
    names = {}
    if os.path.exists(path):
        with open(path, newline="") as f:
            for r in csv.DictReader(f):
                names[r["player_id"]] = r["player_name"]
    return names


def main():
    year = sys.argv[1] if len(sys.argv) > 1 else "2023"
    stints = load_stints()
    print(f"Loaded {len(stints)} stints from {STINTS_DIR}")

    players = sorted({p for s in stints for side in ("home_lineup", "away_lineup")
                      for p in s[side].split("_") if p})
    idx = {pid: j for j, pid in enumerate(players)}
    n, p = len(stints), len(players)
    print(f"{p} unique players across {n} stints.")

    X = np.zeros((n, p))
    y = np.zeros(n)
    w = np.zeros(n)
    for i, s in enumerate(stints):
        for pid in s["home_lineup"].split("_"):
            if pid:
                X[i, idx[pid]] = 1.0
        for pid in s["away_lineup"].split("_"):
            if pid:
                X[i, idx[pid]] = -1.0
        y[i] = float(s["margin"])
        w[i] = float(s["n_pos"])

    Xw = X * w[:, None]
    beta = np.linalg.solve(X.T @ Xw + LAMBDA * np.eye(p), Xw.T @ y)

    names = load_names(year)
    out = os.path.join(HERE, "data", f"our_rapm_{year}.csv")
    order = np.argsort(beta)[::-1]
    with open(out, "w", newline="") as f:
        wr = csv.writer(f)
        wr.writerow(["player_id", "player_name", "rapm"])
        for j in order:
            wr.writerow([players[j], names.get(players[j], ""), round(beta[j], 3)])
    print(f"Wrote {p} RAPMs to {out}\n")

    print("Top 20 NET RAPM (our pipeline):")
    for j in order[:20]:
        print(f"  {beta[j]:+6.2f}  {names.get(players[j], players[j])}")


if __name__ == "__main__":
    main()
