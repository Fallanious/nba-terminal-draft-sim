"""Scrape USG% and TS% (advanced table) from team pages.

These are season-level rates per player. We merge them into player_features
as extra offensive signal the per-36 volume stats can't capture:
  USG% = how much offense runs through the player
  TS%  = scoring efficiency in one number

Batch mode (no args) scrapes every team for YEARS, resumable + polite.
Single mode: python scrape_advanced.py TEAM YEAR
"""
import csv
import os
import sys
import time

import requests
from bs4 import BeautifulSoup, Comment

from teams import TEAMS

URL = "https://www.basketball-reference.com/teams/{team}/{year}.html"
OUT_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "advanced")

YEARS = range(2022, 2027)  # 2022..2026
DELAY = 4  # bball-ref throttles ~20 req/min


def fetch_html(team, year):
    url = URL.format(team=team.upper(), year=year)
    headers = {"User-Agent": "Mozilla/5.0 (advanced-scraper)"}
    resp = requests.get(url, headers=headers, timeout=30)
    resp.raise_for_status()
    return resp.text


def find_advanced_table(html):
    soup = BeautifulSoup(html, "lxml")
    table = soup.find("table", id="advanced")
    if table is not None:
        return table
    # Most advanced tables live inside HTML comments.
    for comment in soup.find_all(string=lambda t: isinstance(t, Comment)):
        if "advanced" in comment:
            inner = BeautifulSoup(comment, "lxml").find("table", id="advanced")
            if inner is not None:
                return inner
    raise ValueError("Could not find advanced table on page.")


def parse_rows(table):
    """player_id -> {Player, TS%, USG%, mp}, keeping the largest-MP stint."""
    best = {}
    for tr in table.find("tbody").find_all("tr"):
        if tr.get("class") and "thead" in tr.get("class"):
            continue
        cells = tr.find_all(["th", "td"])
        if not cells:
            continue
        d = {c.get("data-stat"): c.get_text(strip=True) for c in cells}
        pid = ""
        for c in cells:
            if c.get("data-stat") in ("name_display", "player"):
                pid = c.get("data-append-csv", "")
        if not pid:
            continue
        try:
            mp = float(d.get("mp", "") or 0)
        except ValueError:
            mp = 0.0
        row = {
            "Player": d.get("name_display") or d.get("player", ""),
            "TS%": d.get("ts_pct", ""),
            "USG%": d.get("usg_pct", ""),
            "mp": mp,
        }
        if pid not in best or mp > best[pid]["mp"]:
            best[pid] = row
    return best


def scrape(team, year, out_path):
    html = fetch_html(team, year)
    table = find_advanced_table(html)
    rows = parse_rows(table)

    with open(out_path, "w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["player_id", "Player", "TS%", "USG%"])
        for pid, r in rows.items():
            writer.writerow([pid, r["Player"], r["TS%"], r["USG%"]])
    print(f"Wrote {len(rows)} players to {out_path}")


def batch():
    os.makedirs(OUT_DIR, exist_ok=True)
    for year in YEARS:
        for team in TEAMS:
            out = os.path.join(OUT_DIR, f"{team.lower()}{year}.csv")
            if os.path.exists(out):
                print(f"skip (exists): {out}")
                continue
            try:
                scrape(team, year, out)
            except Exception as e:
                print(f"FAILED {team} {year}: {e}")
            time.sleep(DELAY)
    print("Done.")


def main():
    if len(sys.argv) >= 3:
        team, year = sys.argv[1], sys.argv[2]
        os.makedirs(OUT_DIR, exist_ok=True)
        out = os.path.join(OUT_DIR, f"{team.lower()}{year}.csv")
        scrape(team, year, out)
    else:
        batch()


if __name__ == "__main__":
    main()
