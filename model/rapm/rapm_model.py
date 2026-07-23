"""Head-to-head: predict box -> RAPM vs box -> on/off on the SAME 2022-23 players.

If RAPM (a cleaner, teammate-adjusted target) lifts CV R^2 above the ~0.31
on/off ceiling, the target was the bottleneck. If not, box stats themselves cap
out and we've found the real limit.
"""
import csv
import os
import re
import sys
import unicodedata

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
MODEL_DIR = os.path.dirname(HERE)  # the parent model/ dir holds the box-model code
sys.path.insert(0, MODEL_DIR)

from per36LR import add_bias
from playerLR import MODEL_FEATURES, cross_validate, fit_weighted, r2, shrink

RAPM_CSV = os.path.join(HERE, "data", "rapm_2223.csv")
FEATURES_2022 = os.path.join(MODEL_DIR, "player_features_2022.csv")

SUFFIX_RE = re.compile(r"\b(jr|sr|ii|iii|iv)\b")


def norm(name):
    s = unicodedata.normalize("NFKD", name).encode("ascii", "ignore").decode()
    s = s.lower()
    s = re.sub(r"[^a-z ]", "", s)
    s = SUFFIX_RE.sub("", s)
    return " ".join(s.split())


def load_rapm():
    out = {}
    with open(RAPM_CSV, newline="") as f:
        for r in csv.DictReader(f):
            if r["player_name"]:
                out[norm(r["player_name"])] = float(r["rapm"])
    return out


def main():
    rapm = load_rapm()
    with open(FEATURES_2022, newline="") as f:
        rows = list(csv.DictReader(f))

    X, y_rapm, y_off, mp, names, miss = [], [], [], [], [], 0
    for r in rows:
        key = norm(r["Player"])
        if key not in rapm:
            miss += 1
            continue
        X.append([float(r[c]) for c in MODEL_FEATURES])
        y_rapm.append(rapm[key])
        y_off.append(float(r["off_onoff"]))
        mp.append(float(r["MP"]))
        names.append(r["Player"])
    X = np.array(X); y_rapm = np.array(y_rapm)
    y_off = np.array(y_off); mp = np.array(mp)
    print(f"Matched {len(X)} players to RAPM ({miss} box rows unmatched).\n")

    s_rapm = cross_validate(X, shrink(y_rapm, mp, 1000.0), mp)
    s_off = cross_validate(X, shrink(y_off, mp, 1000.0), mp)
    print(f"box -> RAPM     5-fold R^2: mean={s_rapm.mean():.3f} "
          f"std={s_rapm.std():.3f} folds={np.round(s_rapm, 2)}")
    print(f"box -> on/off   5-fold R^2: mean={s_off.mean():.3f} "
          f"std={s_off.std():.3f} folds={np.round(s_off, 2)}\n")

    # Fit box->RAPM on all matched players, show top predicted.
    mean, std = X.mean(axis=0), X.std(axis=0)
    std[std == 0] = 1.0
    w = fit_weighted(add_bias((X - mean) / std), y_rapm, mp)
    pred = add_bias((X - mean) / std) @ w
    order = np.argsort(pred)[::-1]
    print("Top 15 by predicted RAPM (box-model, 2022-23):")
    for i in order[:15]:
        print(f"  pred {pred[i]:+5.2f}  actual {y_rapm[i]:+5.2f}  {names[i]}")


if __name__ == "__main__":
    main()
