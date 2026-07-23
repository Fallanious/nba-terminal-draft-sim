"""Export playerLR offense + defense weights for C / rank_players."""
import csv
import os

import numpy as np

from playerLR import (
    AGGREGATE,
    DEF_FEATURE_NAMES,
    DEF_TRUST,
    OFF_FEATURE_NAMES,
    SHRINK_K,
    TRAIN_SEASONS,
    USE_MINUTES,
    add_bias,
    aggregate_by_player,
    fit_weighted,
    load_seasons,
    shrink,
)

HERE = os.path.dirname(os.path.abspath(__file__))
PARAMS_PATH = os.path.join(HERE, "player_model_params.csv")


def fit_export(X, y, mp, feature_names):
    mean = X.mean(axis=0)
    std = X.std(axis=0)
    std[std == 0] = 1.0
    wts = mp if USE_MINUTES else np.ones(len(y))
    w = fit_weighted(add_bias((X - mean) / std), y, wts)
    rows = [("BIAS", 0.0, 1.0, w[0])]
    for i, col in enumerate(feature_names):
        rows.append((col, round(float(mean[i]), 6), round(float(std[i]), 6),
                     float(w[i + 1])))
    return rows


def main():
    X_off, X_def, y_off, y_def, mp, pids, meta = load_seasons(TRAIN_SEASONS)
    if AGGREGATE:
        X_off, X_def, y_off, y_def, mp, pids, meta = aggregate_by_player(
            X_off, X_def, y_off, y_def, mp, pids, meta)

    y_off_s = shrink(y_off, mp, SHRINK_K)
    y_def_s = shrink(y_def, mp, SHRINK_K)

    off_rows = fit_export(X_off, y_off_s, mp, OFF_FEATURE_NAMES)
    def_rows = fit_export(X_def, y_def_s, mp, DEF_FEATURE_NAMES)

    with open(PARAMS_PATH, "w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["side", "feature", "mean", "std", "weight"])
        for feat, mean, std, weight in off_rows:
            writer.writerow(["off", feat, mean, std, weight])
        for feat, mean, std, weight in def_rows:
            writer.writerow(["def", feat, mean, std, weight])
        writer.writerow(["meta", "DEF_TRUST", 0.0, 1.0, DEF_TRUST])

    print(f"Wrote {len(off_rows) + len(def_rows) + 1} rows to {PARAMS_PATH}")


if __name__ == "__main__":
    main()
