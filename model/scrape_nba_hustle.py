"""Fetch NBA hustle stats (contested shots per-36) and map to bbref player ids.

One API call per season. Output: nba_hustle/hustle{year}.csv

Usage:
  python scrape_nba_hustle.py          # 2022..2026
  python scrape_nba_hustle.py 2025     # single season
"""
import csv
import os
import sys
import time

from nba_api.stats.endpoints import leaguehustlestatsplayer

from nba_idmap import bref_year_to_season, load_pool_index, map_nba_row
from nba_session import patch_nba_session

HERE = os.path.dirname(os.path.abspath(__file__))
OUT_DIR = os.path.join(HERE, "nba_hustle")
YEARS = range(2022, 2027)
DELAY = 2


def fetch_hustle(season):
    patch_nba_session()
    r = leaguehustlestatsplayer.LeagueHustleStatsPlayer(
        season=season,
        season_type_all_star="Regular Season",
        per_mode_time="Per36",
    )
    return r.get_data_frames()[0]


def scrape(year):
    season = bref_year_to_season(year)
    by_key, by_name = load_pool_index(year)
    df = fetch_hustle(season)

    os.makedirs(OUT_DIR, exist_ok=True)
    out_path = os.path.join(OUT_DIR, f"hustle{year}.csv")

    rows = []
    matched = 0
    for _, row in df.iterrows():
        pid, player, team = map_nba_row(
            row["PLAYER_NAME"], row["TEAM_ABBREVIATION"], by_key, by_name)
        if pid:
            matched += 1
        rows.append({
            "player_id": pid or "",
            "Player": player,
            "team": team,
            "nba_id": int(row["PLAYER_ID"]),
            "ContShots36": round(float(row["CONTESTED_SHOTS"]), 4),
        })

    with open(out_path, "w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(
            f, fieldnames=["player_id", "Player", "team", "nba_id", "ContShots36"])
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
