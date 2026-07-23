"""Repair Player name encoding in scraped CSV files."""
import csv
import glob
import os
import sys

from textfix import fix_mojibake

HERE = os.path.dirname(os.path.abspath(__file__))

NAME_COLUMNS = ("Player", "player_name")


def fix_file(path):
    with open(path, newline="", encoding="utf-8") as f:
        reader = csv.DictReader(f)
        if not reader.fieldnames:
            return 0
        cols = [c for c in NAME_COLUMNS if c in reader.fieldnames]
        if not cols:
            return 0
        rows = list(reader)
        fieldnames = reader.fieldnames

    changed = 0
    for row in rows:
        for col in cols:
            old = row[col]
            new = fix_mojibake(old)
            if new != old:
                row[col] = new
                changed += 1

    if changed:
        with open(path, "w", newline="", encoding="utf-8") as f:
            writer = csv.DictWriter(f, fieldnames=fieldnames)
            writer.writeheader()
            writer.writerows(rows)

    return changed


def main():
    patterns = [
        os.path.join(HERE, "per36s", "*.csv"),
        os.path.join(HERE, "onoffratings", "*.csv"),
        os.path.join(HERE, "player_pool_*.csv"),
        os.path.join(HERE, "player_features_*.csv"),
    ]
    total = 0
    for pattern in patterns:
        for path in sorted(glob.glob(pattern)):
            n = fix_file(path)
            if n:
                print(f"fixed {n} names in {os.path.basename(path)}")
                total += n
    print(f"done ({total} name fields updated)")


if __name__ == "__main__":
    main()
