"""Fetch closest-defender DIFF% (PCT_PLUSMINUS) and map to bbref player ids.

Output: nba_defense/def{year}.csv

Usage:
  python scrape_nba_defense.py          # 2022..2026
  python scrape_nba_defense.py 2025
"""
import csv
import os
import sys
import time

from nba_api.stats.endpoints import leaguedashptdefend

from nba_idmap import bref_year_to_season, load_pool_index, map_nba_row
from nba_session import patch_nba_session

HERE = os.path.dirname(os.path.abspath(__file__))
OUT_DIR = os.path.join(HERE, "nba_defense")
YEARS = range(2022, 2027)
DELAY = 2


def fetch_ptdefend(season):
    patch_nba_session()
    r = leaguedashptdefend.LeagueDashPtDefend(
        season=season,
        season_type_all_star="Regular Season",
        defense_category="Overall",
        per_mode_simple="PerGame",
    )
    return r.get_data_frames()[0]


def scrape(year):
    season = bref_year_to_season(year)
    by_key, by_name = load_pool_index(year)
    df = fetch_ptdefend(season)

    os.makedirs(OUT_DIR, exist_ok=True)
    out_path = os.path.join(OUT_DIR, f"def{year}.csv")

    rows = []
    matched = 0
    for _, row in df.iterrows():
        pid, player, team = map_nba_row(
            row["PLAYER_NAME"], row["PLAYER_LAST_TEAM_ABBREVIATION"], by_key, by_name)
        if pid:
            matched += 1
        rows.append({
            "player_id": pid or "",
            "Player": player,
            "team": team,
            "nba_id": int(row["CLOSE_DEF_PERSON_ID"]),
            "DiffPct": round(float(row["PCT_PLUSMINUS"]), 4),
        })

    with open(out_path, "w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(
            f, fieldnames=["player_id", "Player", "team", "nba_id", "DiffPct"])
        writer.writeheader()
        writer.writerows(rows)

    print(f"{year} ({season}): {len(rows)} NBA rows, {matched} mapped -> {out_path}")


def main():
    years = [int(sys.argv[1])] if len(sys.argv) > 1 else list(YEARS)
    for i, year in enumerate(years):
        if i:
            time.sleep(DELAY)
        scrape(year)
    print("Done.")


if __name__ == "__main__":
    main()
