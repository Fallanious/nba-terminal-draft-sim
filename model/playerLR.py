"""Player impact model: box stats -> on/off offense and defense.

Reuses the regression pieces from per36LR.py. Adds two reliability tools:
  - minutes-weighting (weighted least squares): trust high-minute players more
  - shrinkage: pull low-minute targets toward the mean before fitting
Trains offense + defense models, reports CV R^2, ranks by net impact.
"""
import csv
import os

import numpy as np

from per36LR import FEATURES, add_bias
from position import POS_BUCKETS, encode as pos_encode

HERE = os.path.dirname(os.path.abspath(__file__))

# Per-36 box stats plus extra offensive features merged from other tables:
OFF_EXTRA = ["TS%", "USG%", "Ast2%", "Ast3%", "RimFGA%", "3PFGA%"]
# NBA tracking (defense model only). Toggle for experiments.
DEF_EXTRA = ["DiffPct"]
# Role context: height (inches) + guard/wing/big one-hot.
PROFILE_FEATURES = ["Height"] + list(POS_BUCKETS)
USE_PROFILE = True

OFF_FEATURE_NAMES = FEATURES + OFF_EXTRA + (PROFILE_FEATURES if USE_PROFILE else [])
DEF_FEATURE_NAMES = FEATURES + DEF_EXTRA + (PROFILE_FEATURES if USE_PROFILE else [])

# Train on these seasons; rank players from RANK_YEAR.
TRAIN_SEASONS = ["2022", "2023", "2024", "2025", "2026"]
RANK_YEAR = "2026"

# Knobs to experiment with.
USE_MINUTES = True   # weight the regression by minutes played
SHRINK_K = 1000.0    # shrink targets toward mean; larger = more shrink; 0 = off
AGGREGATE = True
DEF_TRUST = 0.25


def _profile_vals(r):
    if not USE_PROFILE:
        return []
    vals = [float(r.get("Height") or 78)]
    vals.extend(pos_encode(r.get("Pos", "")))
    return vals


def off_row_features(r):
    vals = [float(r[c]) for c in FEATURES + OFF_EXTRA]
    vals.extend(_profile_vals(r))
    return vals


def def_row_features(r, include_def_extra=True):
    cols = FEATURES + (DEF_EXTRA if include_def_extra else [])
    vals = [float(r[c]) for c in cols]
    vals.extend(_profile_vals(r))
    return vals


def load_year(year):
    path = os.path.join(HERE, f"player_features_{year}.csv")
    if not os.path.exists(path):
        return None
    with open(path, newline="") as f:
        rows = list(csv.DictReader(f))
    X_off = np.array([off_row_features(r) for r in rows])
    X_def = np.array([def_row_features(r) for r in rows])
    y_off = np.array([float(r["off_onoff"]) for r in rows])
    y_def = np.array([float(r["def_onoff"]) for r in rows])
    mp = np.array([float(r["MP"]) for r in rows])
    pids = [r["player_id"] for r in rows]
    meta = [(r["Player"], r["team"], r["MP"], year,
             r.get("Pos", ""), r.get("Height", "")) for r in rows]
    return X_off, X_def, y_off, y_def, mp, pids, meta


def load_seasons(years):
    parts = [load_year(y) for y in years]
    parts = [p for p in parts if p is not None]
    X_off, X_def, offs, defs, mps, pidss, metas = zip(*parts)
    return (np.vstack(X_off), np.vstack(X_def),
            np.concatenate(offs), np.concatenate(defs),
            np.concatenate(mps),
            [p for pids in pidss for p in pids],
            [m for meta in metas for m in meta])


def aggregate_by_player(X_off, X_def, y_off, y_def, mp, pids, meta):
    order = {}
    for i, pid in enumerate(pids):
        order.setdefault(pid, []).append(i)

    X_off_a, X_def_a, offa, defa, mpa, metaa = [], [], [], [], [], []
    for pid, idx in order.items():
        w = mp[idx]
        tot = w.sum()
        X_off_a.append((X_off[idx] * w[:, None]).sum(axis=0) / tot)
        X_def_a.append((X_def[idx] * w[:, None]).sum(axis=0) / tot)
        offa.append((y_off[idx] * w).sum() / tot)
        defa.append((y_def[idx] * w).sum() / tot)
        mpa.append(tot)
        last = idx[int(np.argmax([meta[j][3] for j in idx]))]
        name, team, _, _, pos, ht = meta[last]
        metaa.append((name, team, str(int(tot)), "career", pos, ht))
    return (np.array(X_off_a), np.array(X_def_a),
            np.array(offa), np.array(defa),
            np.array(mpa), list(order.keys()), metaa)


def shrink(y, mp, k):
    if k <= 0:
        return y
    m = y.mean()
    return m + (y - m) * (mp / (mp + k))


def fit_weighted(Xb, y, wts):
    if wts is None:
        wts = np.ones(len(y))
    XtW = Xb.T * wts
    return np.linalg.inv(XtW @ Xb) @ XtW @ y


def r2(y_true, y_pred):
    ss_res = np.sum((y_true - y_pred) ** 2)
    ss_tot = np.sum((y_true - y_true.mean()) ** 2)
    return 1 - ss_res / ss_tot


def fit_full(X, y, mp):
    mean, std = X.mean(axis=0), X.std(axis=0)
    std[std == 0] = 1.0
    wts = mp if USE_MINUTES else None
    w = fit_weighted(add_bias((X - mean) / std), y, wts)

    def predict_fn(Xnew):
        return add_bias((Xnew - mean) / std) @ w

    return predict_fn


def cross_validate(X, y, mp, k=5, seed=0):
    rng = np.random.default_rng(seed)
    idx = rng.permutation(len(y))
    folds = np.array_split(idx, k)
    scores = []
    for i in range(k):
        test_idx = folds[i]
        train_idx = np.concatenate([folds[j] for j in range(k) if j != i])
        Xtr, Xte = X[train_idx], X[test_idx]
        ytr, yte = y[train_idx], y[test_idx]
        mean, std = Xtr.mean(axis=0), Xtr.std(axis=0)
        std[std == 0] = 1.0
        wts = mp[train_idx] if USE_MINUTES else None
        w = fit_weighted(add_bias((Xtr - mean) / std), ytr, wts)
        pred = add_bias((Xte - mean) / std) @ w
        scores.append(r2(yte, pred))
    return np.array(scores)


def report(name, X, y, mp):
    s = cross_validate(X, y, mp)
    print(f"{name:<22} 5-fold R^2: mean={s.mean():.3f} std={s.std():.3f} "
          f"folds={np.round(s, 2)}")


def aggregate_X(X, mp, pids):
    order = {}
    for i, pid in enumerate(pids):
        order.setdefault(pid, []).append(i)
    Xa = []
    for idx in order.values():
        w = mp[idx]
        tot = w.sum()
        Xa.append((X[idx] * w[:, None]).sum(axis=0) / tot)
    return np.array(Xa)


def aggregate_y_mp(y, mp, pids):
    order = {}
    for i, pid in enumerate(pids):
        order.setdefault(pid, []).append(i)
    ya, mpa = [], []
    for idx in order.values():
        w = mp[idx]
        tot = w.sum()
        ya.append((y[idx] * w).sum() / tot)
        mpa.append(tot)
    return np.array(ya), np.array(mpa)


def load_def_matrix(years, include_def_extra):
    parts_X, parts_y, parts_mp, parts_pids = [], [], [], []
    for year in years:
        path = os.path.join(HERE, f"player_features_{year}.csv")
        if not os.path.exists(path):
            continue
        with open(path, newline="") as f:
            rows = list(csv.DictReader(f))
        parts_X.append(np.array([def_row_features(r, include_def_extra) for r in rows]))
        parts_y.append(np.array([float(r["def_onoff"]) for r in rows]))
        parts_mp.append(np.array([float(r["MP"]) for r in rows]))
        parts_pids.extend(r["player_id"] for r in rows)
    if not parts_X:
        return None, None, None
    X = np.vstack(parts_X)
    y = np.concatenate(parts_y)
    mp = np.concatenate(parts_mp)
    if AGGREGATE:
        X = aggregate_X(X, mp, parts_pids)
        y, mp = aggregate_y_mp(y, mp, parts_pids)
    return X, shrink(y, mp, SHRINK_K), mp


def main():
    X_off, X_def, y_off, y_def, mp, pids, meta = load_seasons(TRAIN_SEASONS)
    if AGGREGATE:
        X_off, X_def, y_off, y_def, mp, pids, meta = aggregate_by_player(
            X_off, X_def, y_off, y_def, mp, pids, meta)
        profile = "Height+position" if USE_PROFILE else "box-only"
        print(f"Aggregated to {len(meta)} unique players ({profile}). "
              f"off={X_off.shape[1]} feat  def={X_def.shape[1]} feat  "
              f"minutes_weight={USE_MINUTES} shrink_k={SHRINK_K}\n")

    y_off_s = shrink(y_off, mp, SHRINK_K)
    y_def_s = shrink(y_def, mp, SHRINK_K)

    report("offense", X_off, y_off_s, mp)

    X_def_base, y_def_base, mp_base = load_def_matrix(TRAIN_SEASONS, include_def_extra=False)
    if X_def_base is not None:
        report("defense (box only)", X_def_base, y_def_base, mp_base)
    report("defense (+DiffPct)", X_def, y_def_s, mp)

    off_model = fit_full(X_off, y_off_s, mp)
    def_model = fit_full(X_def, y_def_s, mp)

    Xr_off, Xr_def, _, _, mpr, _, metar = load_year(RANK_YEAR)
    off_pred = off_model(Xr_off)
    def_pred = def_model(Xr_def)
    def_adj = def_pred.mean() + (def_pred - def_pred.mean()) * DEF_TRUST
    net_pred = off_pred - def_adj

    order = np.argsort(net_pred)[::-1]
    print(f"\nTop 25 by predicted net impact ({RANK_YEAR}):\n")
    print(f"{'#':>3}  {'net':>6}  {'off':>6}  {'def':>6}  {'MP':>5}  {'Pos':<3}  {'Ht':>3}  player")
    for rank, i in enumerate(order[:25], start=1):
        name, team, mp_s, _, pos, ht = metar[i]
        print(f"{rank:>3}  {net_pred[i]:>6.1f}  {off_pred[i]:>6.1f}  {def_adj[i]:>6.1f}  "
              f"{mp_s:>5}  {pos:<3}  {ht:>3}  {name}")


if __name__ == "__main__":
    main()
