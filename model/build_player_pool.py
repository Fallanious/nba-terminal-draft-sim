import csv
import os
import re
import sys

from per36LR import FEATURES
from textfix import fix_mojibake

HERE = os.path.dirname(os.path.abspath(__file__))
PER36_DIR = os.path.join(HERE, "per36s")
ROSTER_DIR = os.path.join(HERE, "roster")
FILE_RE = re.compile(r"^([a-z]{3})(\d{4})\.csv$")


def to_float(s):
    s = (s or "").strip()
    if not s:
        return 0.0
    try:
        return float(s)
    except ValueError:
        return 0.0


def load_roster(year):
    """player_id -> {Height, Weight, Pos from roster page}."""
    out = {}
    if not os.path.isdir(ROSTER_DIR):
        return out
    for fname in sorted(os.listdir(ROSTER_DIR)):
        m = FILE_RE.match(fname)
        if not m or m.group(2) != str(year):
            continue
        with open(os.path.join(ROSTER_DIR, fname), newline="") as f:
            for r in csv.DictReader(f):
                pid = r.get("player_id", "")
                if pid:
                    out[pid] = r
    return out


def build(year, min_mp=0.0):
    """Merge every team's per-36 file for `year` into one player pool CSV.

    Feature columns are written in the exact FEATURES order the model uses,
    so the C side can line them up with the weights directly. Values are the
    RAW per-36 numbers; standardize them with model_params.csv before scoring.
    """
    out_path = os.path.join(HERE, f"player_pool_{year}.csv")
    header = (["Player", "team", "year", "MP", "Age", "Pos", "Height",
               "Player-additional"] + FEATURES)
    roster = load_roster(year)
    heights = [to_float(r.get("Height", 0)) for r in roster.values()
               if (r.get("Height") or "").strip()]
    mean_ht = sum(heights) / len(heights) if heights else 78.0

    rows_out = []
    for fname in sorted(os.listdir(PER36_DIR)):
        m = FILE_RE.match(fname)
        if not m:
            continue
        code, yr = m.group(1).upper(), m.group(2)
        if yr != str(year):
            continue
        with open(os.path.join(PER36_DIR, fname), newline="") as f:
            for r in csv.DictReader(f):
                if to_float(r.get("MP")) < min_mp:
                    continue
                pos = (r.get("Pos") or "").strip()
                if "-" in pos:
                    pos = pos.split("-")[0]
                pid = r.get("Player-additional", "")
                ros = roster.get(pid, {})
                ht = (ros.get("Height") or "").strip()
                row = {
                    "Player": fix_mojibake(r.get("Player", "")),
                    "team": code,
                    "year": yr,
                    "MP": r.get("MP", ""),
                    "Age": r.get("Age", ""),
                    "Pos": pos,
                    "Height": ht if ht else str(int(mean_ht)),
                    "Player-additional": pid,
                }
                for col in FEATURES:
                    row[col] = r.get(col, "")
                rows_out.append(row)

    with open(out_path, "w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=header)
        writer.writeheader()
        writer.writerows(rows_out)

    print(f"Wrote {len(rows_out)} players to {out_path}")


def main():
    year = sys.argv[1] if len(sys.argv) > 1 else "2026"
    min_mp = float(sys.argv[2]) if len(sys.argv) > 2 else 0.0
    build(year, min_mp)


if __name__ == "__main__":
    main()
