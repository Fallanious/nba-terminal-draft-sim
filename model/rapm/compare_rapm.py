"""Validate our pipeline: correlate OUR 2022-23 RAPM against SCORE's.

Matches players by normalized name (we use bbref IDs, SCORE uses NBA IDs).
A high correlation (>~0.9) means our scrape -> lineups -> possessions -> ridge
pipeline reproduces the reference, so we can trust it on new seasons.

Usage: python compare_rapm.py
"""
import csv
import os
import re
import unicodedata

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
OURS = os.path.join(HERE, "data", "our_rapm_2023.csv")
SCORE = os.path.join(HERE, "data", "rapm_2223.csv")
SUFFIX_RE = re.compile(r"\b(jr|sr|ii|iii|iv)\b")


def norm(name):
    s = unicodedata.normalize("NFKD", name).encode("ascii", "ignore").decode()
    s = re.sub(r"[^a-z ]", "", s.lower())
    s = SUFFIX_RE.sub("", s)
    return " ".join(s.split())


def load(path):
    out = {}
    with open(path, newline="") as f:
        for r in csv.DictReader(f):
            if r["player_name"]:
                out[norm(r["player_name"])] = (r["player_name"], float(r["rapm"]))
    return out


def main():
    ours = load(OURS)
    score = load(SCORE)
    keys = sorted(set(ours) & set(score))
    a = np.array([ours[k][1] for k in keys])
    b = np.array([score[k][1] for k in keys])
    print(f"Matched {len(keys)} players "
          f"(ours {len(ours)}, SCORE {len(score)}).\n")
    print(f"Pearson correlation: {np.corrcoef(a, b)[0, 1]:.3f}")
    print(f"Mean abs diff: {np.abs(a - b).mean():.2f} pts/100\n")

    diffs = sorted(keys, key=lambda k: abs(ours[k][1] - score[k][1]), reverse=True)
    print("Biggest disagreements:")
    for k in diffs[:12]:
        print(f"  {ours[k][0]:<24} ours {ours[k][1]:+5.2f}  SCORE {score[k][1]:+5.2f}")


if __name__ == "__main__":
    main()
