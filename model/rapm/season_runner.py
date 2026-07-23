"""Scrape a full season of games -> per-game stint tables + a player-name map.

Resumable: skips games whose stint file already exists. Polite delay keeps us
under basketball-reference's ~20 req/min (each game = 2 requests: box + pbp).

Usage: python season_runner.py [season_end_year]   (default 2023 = 2022-23)
"""
import csv
import os
import sys
import time

from build_stints import build_game
from pbp_lineups import fetch_game_ids

HERE = os.path.dirname(os.path.abspath(__file__))
STINTS_DIR = os.path.join(HERE, "data", "stints")
MONTHS = ["october", "november", "december", "january",
          "february", "march", "april"]
SCHED_URL = ("https://www.basketball-reference.com/leagues/"
             "NBA_{year}_games-{month}.html")
DELAY = 6.0  # seconds per game (2 requests) -> ~20 req/min


def all_game_ids(year):
    ids = []
    for month in MONTHS:
        url = SCHED_URL.format(year=year, month=month)
        try:
            ids.extend(fetch_game_ids(url))
        except Exception as e:
            print(f"  schedule {month} failed: {e}")
        time.sleep(2)
    # de-dupe, keep order
    seen = set()
    return [g for g in ids if not (g in seen or seen.add(g))]


def load_names(path):
    names = {}
    if os.path.exists(path):
        with open(path, newline="") as f:
            for r in csv.DictReader(f):
                names[r["player_id"]] = r["player_name"]
    return names


def save_names(path, names):
    with open(path, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["player_id", "player_name"])
        for pid, name in sorted(names.items()):
            w.writerow([pid, name])


def main():
    year = sys.argv[1] if len(sys.argv) > 1 else "2023"
    os.makedirs(STINTS_DIR, exist_ok=True)
    names_path = os.path.join(HERE, "data", f"player_names_{year}.csv")

    gids = all_game_ids(year)
    print(f"Season {year}: {len(gids)} games found.")
    names = load_names(names_path)
    done = {f[:-4] for f in os.listdir(STINTS_DIR) if f.endswith(".csv")}
    todo = [g for g in gids if g not in done]
    print(f"{len(done)} already built; {len(todo)} to scrape.\n")

    cols = ["away_lineup", "home_lineup", "n_pos",
            "away_points", "home_points", "margin"]
    for i, gid in enumerate(todo, start=1):
        try:
            _, away, home, stints, pid_name = build_game(gid)
            out = os.path.join(STINTS_DIR, f"{gid}.csv")
            with open(out, "w", newline="") as f:
                w = csv.DictWriter(f, fieldnames=cols, extrasaction="ignore")
                w.writeheader()
                w.writerows(stints)
            names.update(pid_name)
            if i % 25 == 0:
                save_names(names_path, names)
                print(f"  [{i}/{len(todo)}] {gid}: {len(stints)} stints "
                      f"({len(names)} players known)")
        except Exception as e:
            print(f"  FAILED {gid}: {e}")
        time.sleep(DELAY)

    save_names(names_path, names)
    print(f"\nDone. {len(names)} players, "
          f"{len(os.listdir(STINTS_DIR))} game stint files.")


if __name__ == "__main__":
    main()
