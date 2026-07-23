import csv
import os
import re
import sys

from per36LR import FEATURES
from textfix import fix_mojibake

HERE = os.path.dirname(os.path.abspath(__file__))

# Extra offensive features merged from other tables (not per-36 box).
# Each entry: (subdir, [columns in those CSVs]).
EXTRA_SOURCES = [
    ("advanced", ["TS%", "USG%"]),
    ("shooting", ["Ast2%", "Ast3%", "RimFGA%", "3PFGA%"]),
]
EXTRA_FEATURES = [c for _, cols in EXTRA_SOURCES for c in cols]

# NBA tracking merged into defense model (separate scrape scripts).
DEF_EXTRA_FEATURES = ["ContShots36", "DiffPct"]

ADV_RE = re.compile(r"^([a-z]{3})(\d{4})\.csv$")


def to_float(s):
    s = (s or "").strip()
    if not s:
        return 0.0
    try:
        return float(s)
    except ValueError:
        return 0.0


def load_onoff(year):
    """player_id -> (off_onoff, def_onoff, net_onoff)."""
    path = os.path.join(HERE, "onoffratings", f"onoff{year}.csv")
    out = {}
    with open(path, newline="") as f:
        for r in csv.DictReader(f):
            out[r["player_id"]] = (r["off_onoff"], r["def_onoff"], r["net_onoff"])
    return out


def load_pool(year):
    """player_id -> pool row, keeping the largest-minutes stint for traded players."""
    path = os.path.join(HERE, f"player_pool_{year}.csv")
    best = {}
    with open(path, newline="") as f:
        for r in csv.DictReader(f):
            pid = r.get("Player-additional", "")
            if not pid:
                continue
            if pid not in best or to_float(r["MP"]) > to_float(best[pid]["MP"]):
                best[pid] = r
    return best


def load_extra(year):
    """player_id -> {extra feature: value} merged across all EXTRA_SOURCES,
    plus per-column means for imputing players missing a value."""
    merged = {}
    for subdir, cols in EXTRA_SOURCES:
        d = os.path.join(HERE, subdir)
        for fname in sorted(os.listdir(d)):
            m = ADV_RE.match(fname)
            if not m or m.group(2) != str(year):
                continue
            with open(os.path.join(d, fname), newline="") as f:
                for r in csv.DictReader(f):
                    pid = r["player_id"]
                    if not pid:
                        continue
                    merged.setdefault(pid, {})
                    for c in cols:
                        merged[pid][c] = r.get(c, "")
    means = {}
    for c in EXTRA_FEATURES:
        vals = [to_float(v[c]) for v in merged.values() if (v.get(c) or "").strip()]
        means[c] = sum(vals) / len(vals) if vals else 0.0
    return merged, means


def load_def_tracking(year):
    """player_id -> tracking cols; column means for imputation."""
    out = {}
    sources = [
        (os.path.join(HERE, "nba_hustle", f"hustle{year}.csv"), ["ContShots36"]),
        (os.path.join(HERE, "nba_defense", f"def{year}.csv"), ["DiffPct"]),
    ]
    for path, cols in sources:
        if not os.path.exists(path):
            continue
        with open(path, newline="") as f:
            for r in csv.DictReader(f):
                pid = r.get("player_id", "")
                if not pid:
                    continue
                out.setdefault(pid, {})
                for c in cols:
                    out[pid][c] = r.get(c, "")
    means = {}
    for c in DEF_EXTRA_FEATURES:
        vals = [to_float(v[c]) for v in out.values() if (v.get(c) or "").strip()]
        means[c] = sum(vals) / len(vals) if vals else 0.0
    return out, means


def build(year):
    onoff = load_onoff(year)
    pool = load_pool(year)
    advanced, adv_means = load_extra(year)
    hustle, hustle_means = load_def_tracking(year)

    out_path = os.path.join(HERE, f"player_features_{year}.csv")
    header = (["player_id", "Player", "team", "MP", "Age", "Pos", "Height"]
              + FEATURES + EXTRA_FEATURES + DEF_EXTRA_FEATURES
              + ["off_onoff", "def_onoff", "net_onoff"])

    rows = []
    for pid, targets in onoff.items():
        if pid not in pool:
            continue
        p = pool[pid]
        row = {
            "player_id": pid,
            "Player": fix_mojibake(p["Player"]),
            "team": p["team"],
            "MP": p["MP"],
            "Age": p.get("Age", ""),
            "Pos": p.get("Pos", ""),
            "Height": p.get("Height", ""),
            "off_onoff": targets[0],
            "def_onoff": targets[1],
            "net_onoff": targets[2],
        }
        for col in FEATURES:
            row[col] = p[col]
        adv = advanced.get(pid)
        for col in EXTRA_FEATURES:
            val = (adv or {}).get(col, "")
            row[col] = val if (val or "").strip() else round(adv_means[col], 4)
        hust = hustle.get(pid)
        for col in DEF_EXTRA_FEATURES:
            val = (hust or {}).get(col, "")
            row[col] = val if (val or "").strip() else round(hustle_means[col], 4)
        rows.append(row)

    with open(out_path, "w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=header)
        writer.writeheader()
        writer.writerows(rows)

    print(f"Wrote {len(rows)} player rows to {out_path}")


def main():
    year = sys.argv[1] if len(sys.argv) > 1 else "2026"
    build(year)


if __name__ == "__main__":
    main()
