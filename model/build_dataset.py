import os
import sys
import time

import scrape_per36
import scrape_ratings
from teams import TEAMS

YEARS = range(2017, 2027)  # 2017..2026 inclusive

# basketball-reference throttles ~20 requests/min. 4s keeps us under that.
DELAY = 4


def scrape_ratings_all():
    os.makedirs(scrape_ratings.OUT_DIR, exist_ok=True)
    for year in YEARS:
        out = os.path.join(scrape_ratings.OUT_DIR, f"{year}netrating.csv")
        if os.path.exists(out):
            print(f"skip (exists): {out}")
            continue
        try:
            scrape_ratings.scrape(year, out)
        except Exception as e:
            print(f"FAILED ratings {year}: {e}")
        time.sleep(DELAY)


def scrape_per36_all():
    os.makedirs(scrape_per36.OUT_DIR, exist_ok=True)
    for year in YEARS:
        for team in TEAMS:
            out = os.path.join(scrape_per36.OUT_DIR, f"{team.lower()}{year}.csv")
            if os.path.exists(out):
                print(f"skip (exists): {out}")
                continue
            try:
                scrape_per36.scrape(team, year, out)
            except Exception as e:
                print(f"FAILED {team} {year}: {e}")
            time.sleep(DELAY)


def main():
    scrape_ratings_all()
    scrape_per36_all()
    print("Done.")


if __name__ == "__main__":
    main()
