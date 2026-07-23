import csv
import os
import re

from teams import TEAM_NAMES

HERE = os.path.dirname(os.path.abspath(__file__))
PER36_DIR = os.path.join(HERE, "per36s")
RATINGS_DIR = os.path.join(HERE, "netratings")
MANIFEST_PATH = os.path.join(HERE, "manifest.csv")

# Matches files like "bos2026.csv" -> ("bos", "2026").
FILE_RE = re.compile(r"^([a-z]{3})(\d{4})\.csv$")


def load_ratings(year):
    """Return {team_name: row_dict} for a season's net-rating file."""
    path = os.path.join(RATINGS_DIR, f"{year}netrating.csv")
    if not os.path.exists(path):
        return None
    with open(path, newline="") as f:
        rows = list(csv.reader(f))
    # Row 0 is the Unadjusted/Adjusted group row; row 1 is the real header.
    header = rows[1]
    out = {}
    for row in rows[2:]:
        if not row or not row[0]:
            continue
        record = dict(zip(header, row))
        out[record["Team"]] = record
    return out


def build():
    ratings_cache = {}
    records = []
    missing = []

    for fname in sorted(os.listdir(PER36_DIR)):
        m = FILE_RE.match(fname)
        if not m:
            continue
        code, year = m.group(1).upper(), m.group(2)

        team_name = TEAM_NAMES.get(code)
        if team_name is None:
            missing.append((fname, f"unknown team code {code}"))
            continue

        if year not in ratings_cache:
            ratings_cache[year] = load_ratings(year)
        ratings = ratings_cache[year]
        if ratings is None:
            missing.append((fname, f"no ratings file for {year}"))
            continue

        label = ratings.get(team_name)
        if label is None:
            missing.append((fname, f"{team_name} not in {year} ratings"))
            continue

        records.append({
            "per36_file": os.path.join("per36s", fname),
            "team_code": code,
            "year": year,
            "team_name": team_name,
            "NRtg": label["NRtg"],
            "NRtg_adj": label["NRtg/A"],
        })

    header = ["per36_file", "team_code", "year", "team_name", "NRtg", "NRtg_adj"]
    with open(MANIFEST_PATH, "w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=header)
        writer.writeheader()
        writer.writerows(records)

    print(f"Wrote {len(records)} rows to {MANIFEST_PATH}")
    for fname, reason in missing:
        print(f"  skipped {fname}: {reason}")


if __name__ == "__main__":
    build()
