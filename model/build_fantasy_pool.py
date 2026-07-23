"""Merge per-game team CSVs into one fantasy ranking pool.

Run after scrape_per_game.py:
  python3 model/scrape_per_game.py 2025
  python3 model/build_fantasy_pool.py 2025
"""
import csv
import os
import re
import sys

from textfix import fix_mojibake

HERE = os.path.dirname(os.path.abspath(__file__))
PER_GAME_DIR = os.path.join(HERE, "per_games")
ROSTER_DIR = os.path.join(HERE, "roster")
FILE_RE = re.compile(r"^([a-z]{3})(\d{4})\.csv$")

STAT_COLS = [
    "2P", "2PA", "3P", "3PA", "FT", "FTA",
    "ORB", "DRB", "AST", "STL", "BLK", "TOV", "PF", "PTS", "G",
]


def to_float(s):
    s = (s or "").strip()
    if not s:
        return 0.0
    try:
        return float(s)
    except ValueError:
        return 0.0


def load_roster(year):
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


def stint_volume(row):
    """Proxy for playing time when merging traded players."""
    return to_float(row.get("G")) * to_float(row.get("MP"))


def build(year, min_g=0.0):
    if not os.path.isdir(PER_GAME_DIR):
        print(f"Missing {PER_GAME_DIR}; run scrape_per_game.py {year} first")
        sys.exit(1)

    roster = load_roster(year)
    heights = [to_float(r.get("Height", 0)) for r in roster.values()
               if (r.get("Height") or "").strip()]
    mean_ht = sum(heights) / len(heights) if heights else 78.0

    best = {}
    for fname in sorted(os.listdir(PER_GAME_DIR)):
        m = FILE_RE.match(fname)
        if not m:
            continue
        code, yr = m.group(1).upper(), m.group(2)
        if yr != str(year):
            continue
        with open(os.path.join(PER_GAME_DIR, fname), newline="", encoding="utf-8") as f:
            for r in csv.DictReader(f):
                if to_float(r.get("G")) < min_g:
                    continue
                pid = r.get("Player-additional", "")
                if not pid:
                    continue
                pos = (r.get("Pos") or "").strip()
                if "-" in pos:
                    pos = pos.split("-")[0]
                ros = roster.get(pid, {})
                ht = (ros.get("Height") or "").strip()
                row = {
                    "player_id": pid,
                    "Player": fix_mojibake(r.get("Player", "")),
                    "team": code,
                    "MP": r.get("MP", ""),
                    "Age": r.get("Age", ""),
                    "Pos": pos,
                    "Height": ht if ht else str(int(mean_ht)),
                }
                for col in STAT_COLS:
                    row[col] = r.get(col, "")
                prev = best.get(pid)
                if prev is None or stint_volume(row) > stint_volume(prev):
                    best[pid] = row

    rows_out = sorted(best.values(), key=lambda r: r["Player"])
    out_path = os.path.join(HERE, f"player_fantasy_{year}.csv")
    header = ["player_id", "Player", "team", "MP", "Age", "Pos", "Height"] + STAT_COLS

    with open(out_path, "w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=header)
        writer.writeheader()
        writer.writerows(rows_out)

    print(f"Wrote {len(rows_out)} players to {out_path}")


def main():
    year = sys.argv[1] if len(sys.argv) > 1 else "2025"
    min_g = float(sys.argv[2]) if len(sys.argv) > 2 else 0.0
    build(year, min_g)


if __name__ == "__main__":
    main()
