import csv
import os

HERE = os.path.dirname(os.path.abspath(__file__))
MANIFEST_PATH = os.path.join(HERE, "manifest.csv")
FEATURES_PATH = os.path.join(HERE, "features.csv")

# Volume (counting) per-36 stats. Percentages are excluded on purpose:
# efficiency is implicit in the make/attempt pairs.
VOLUME_COLS = [
    "FG", "FGA", "3P", "3PA", "2P", "2PA", "FT", "FTA",
    "ORB", "DRB", "TRB", "AST", "STL", "BLK", "TOV", "PF", "PTS",
]
WEIGHT_COL = "MP"


def to_float(s):
    s = (s or "").strip()
    if not s:
        return 0.0
    try:
        return float(s)
    except ValueError:
        return 0.0


def team_vector(per36_path):
    """Minutes-weighted average of each volume stat = the team's per-36 rate."""
    with open(per36_path, newline="") as f:
        rows = list(csv.DictReader(f))

    total_mp = sum(to_float(r[WEIGHT_COL]) for r in rows)
    if total_mp == 0:
        raise ValueError(f"No minutes in {per36_path}")

    vector = {}
    for col in VOLUME_COLS:
        weighted = sum(to_float(r[col]) * to_float(r[WEIGHT_COL]) for r in rows)
        vector[col] = round(weighted / total_mp, 4)
    return vector


def build():
    with open(MANIFEST_PATH, newline="") as f:
        manifest = list(csv.DictReader(f))

    header = ["team_code", "year", "NRtg"] + VOLUME_COLS
    out_rows = []
    for entry in manifest:
        per36_path = os.path.join(HERE, entry["per36_file"])
        vec = team_vector(per36_path)
        row = {
            "team_code": entry["team_code"],
            "year": entry["year"],
            "NRtg": entry["NRtg"],
        }
        row.update(vec)
        out_rows.append(row)

    with open(FEATURES_PATH, "w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=header)
        writer.writeheader()
        writer.writerows(out_rows)

    print(f"Wrote {len(out_rows)} feature rows to {FEATURES_PATH}")


if __name__ == "__main__":
    build()
