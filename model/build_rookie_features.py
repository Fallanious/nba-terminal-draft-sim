"""Build a rookie-only feature CSV for draft sim (join draft class to NBA features).

Usage:
  python3 model/build_rookie_features.py 2025

Reads drafts/nba{year}.csv for prospect names. Joins model/player_features_2026.csv
when available; otherwise builds rows from player_pool_2026.csv with imputed extras.
"""
import csv
import os
import re
import sys
import unicodedata

from per36LR import FEATURES
from textfix import fix_mojibake

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)

EXTRA_FEATURES = ["TS%", "USG%", "Ast2%", "Ast3%", "RimFGA%", "3PFGA%"]
DEF_EXTRA_FEATURES = ["ContShots36", "DiffPct"]
ONOFF_FEATURES = ["off_onoff", "def_onoff", "net_onoff"]


def norm_name(s):
    s = fix_mojibake((s or "").strip())
    s = unicodedata.normalize("NFKD", s)
    s = "".join(c for c in s if not unicodedata.combining(c))
    s = s.lower()
    s = re.sub(r"[^a-z0-9 ]+", "", s)
    s = re.sub(r"\s+", " ", s).strip()
    return s


def to_float(s):
    s = (s or "").strip()
    if not s:
        return 0.0
    try:
        return float(s)
    except ValueError:
        return 0.0


def load_features(path):
    with open(path, newline="", encoding="utf-8") as f:
        reader = csv.DictReader(f)
        rows = list(reader)
        fieldnames = reader.fieldnames
    by_name = {}
    for row in rows:
        key = norm_name(row.get("Player", ""))
        if key:
            by_name[key] = row
    return fieldnames, by_name, rows


def load_pool(path):
    best = {}
    with open(path, newline="", encoding="utf-8") as f:
        for row in csv.DictReader(f):
            key = norm_name(row.get("Player", ""))
            if not key:
                continue
            if key not in best or to_float(row.get("MP")) > to_float(best[key].get("MP")):
                best[key] = row
    return best


def column_means(rows, cols):
    means = {}
    for col in cols:
        vals = [to_float(r.get(col)) for r in rows if (r.get(col) or "").strip()]
        means[col] = sum(vals) / len(vals) if vals else 0.0
    return means


def pool_to_feature_row(pool_row, means):
    pid = pool_row.get("Player-additional", "")
    row = {
        "player_id": pid,
        "Player": fix_mojibake(pool_row.get("Player", "")),
        "team": pool_row.get("team", ""),
        "MP": pool_row.get("MP", "0"),
        "Age": pool_row.get("Age", ""),
        "Pos": pool_row.get("Pos", ""),
        "Height": pool_row.get("Height", ""),
    }
    for col in FEATURES:
        row[col] = pool_row.get(col, "0")
    for col in EXTRA_FEATURES + DEF_EXTRA_FEATURES + ONOFF_FEATURES:
        row[col] = str(round(means.get(col, 0.0), 4))
    return row


def load_draft_class(path):
    out = []
    with open(path, newline="", encoding="utf-8") as f:
        for row in csv.DictReader(f):
            name = (row.get("Player") or "").strip()
            if name:
                pk = int(float(row.get("Pk") or 0))
                out.append((name, pk))
    return out


def main():
    if len(sys.argv) < 2:
        print("Usage: python3 model/build_rookie_features.py YEAR", file=sys.stderr)
        sys.exit(1)

    year = sys.argv[1]
    draft_path = os.path.join(ROOT, "drafts", f"nba{year}.csv")
    feat_path = os.path.join(HERE, "player_features_2026.csv")
    pool_path = os.path.join(HERE, "player_pool_2026.csv")
    out_path = os.path.join(HERE, f"player_features_rookie{year}.csv")

    if not os.path.exists(draft_path):
        print(f"Missing {draft_path}", file=sys.stderr)
        sys.exit(1)
    if not os.path.exists(feat_path):
        print(f"Missing {feat_path}", file=sys.stderr)
        sys.exit(1)
    if not os.path.exists(pool_path):
        print(f"Missing {pool_path}", file=sys.stderr)
        sys.exit(1)

    fieldnames, by_feat, feat_rows = load_features(feat_path)
    by_pool = load_pool(pool_path)
    means = column_means(feat_rows, EXTRA_FEATURES + DEF_EXTRA_FEATURES + ONOFF_FEATURES)
    draft_class = load_draft_class(draft_path)

    if "draft_pk" not in fieldnames:
        fieldnames = list(fieldnames) + ["draft_pk"]

    matched = []
    from_pool = []
    missing = []
    for name, pk in draft_class:
        key = norm_name(name)
        row = by_feat.get(key)
        if row:
            row = dict(row)
            row["draft_pk"] = str(pk)
            matched.append(row)
            continue
        pool_row = by_pool.get(key)
        if pool_row:
            from_pool.append(name)
            row = pool_to_feature_row(pool_row, means)
            row["draft_pk"] = str(pk)
            matched.append(row)
        else:
            missing.append(name)

    with open(out_path, "w", newline="", encoding="utf-8") as f:
        w = csv.DictWriter(f, fieldnames=fieldnames)
        w.writeheader()
        w.writerows(matched)

    print(f"Wrote {out_path} ({len(matched)} players)")
    if from_pool:
        print(f"From pool fallback ({len(from_pool)})")
    if missing:
        print(f"No data ({len(missing)}):")
        for name in missing:
            print(f"  - {name}")


if __name__ == "__main__":
    main()
