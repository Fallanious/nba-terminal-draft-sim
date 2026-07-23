"""Scrape self-creation + shot-location from the team 'shooting' table.

Unlike USG%/TS% (which are algebraic functions of box totals we already have),
these CANNOT be reconstructed from per-36 counting stats, so they add real signal:
  Ast2% / Ast3% = share of makes that were assisted (low = creates own shot)
  RimFGA%       = share of attempts at the rim (0-3 ft)
  3PFGA%        = share of attempts from three
Mid-range is the implied baseline (rim + three don't sum to 1), so no dummy trap.

Batch mode (no args) scrapes every team for YEARS, resumable + polite.
Single mode: python scrape_shooting.py TEAM YEAR
"""
import csv
import os
import sys
import time

import requests
from bs4 import BeautifulSoup, Comment

from teams import TEAMS

URL = "https://www.basketball-reference.com/teams/{team}/{year}.html"
OUT_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "shooting")

YEARS = range(2022, 2027)
DELAY = 4

# data-stat in the shooting table -> our output column name.
COLS = [
    ("pct_ast_fg2", "Ast2%"),
    ("pct_ast_fg3", "Ast3%"),
    ("pct_fga_00_03", "RimFGA%"),
    ("pct_fga_fg3a", "3PFGA%"),
]


def fetch_html(team, year):
    url = URL.format(team=team.upper(), year=year)
    headers = {"User-Agent": "Mozilla/5.0 (shooting-scraper)"}
    resp = requests.get(url, headers=headers, timeout=30)
    resp.raise_for_status()
    return resp.text


def find_shooting_table(html):
    soup = BeautifulSoup(html, "lxml")
    table = soup.find("table", id="shooting")
    if table is not None:
        return table
    for comment in soup.find_all(string=lambda t: isinstance(t, Comment)):
        if 'id="shooting"' in comment:
            inner = BeautifulSoup(comment, "lxml").find("table", id="shooting")
            if inner is not None:
                return inner
    raise ValueError("Could not find shooting table on page.")


def parse_rows(table):
    """player_id -> {our cols, mp}, keeping the largest-MP stint."""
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
        row = {out: d.get(src, "") for src, out in COLS}
        row["Player"] = d.get("name_display") or d.get("player", "")
        row["mp"] = mp
        if pid not in best or mp > best[pid]["mp"]:
            best[pid] = row
    return best


def scrape(team, year, out_path):
    html = fetch_html(team, year)
    table = find_shooting_table(html)
    rows = parse_rows(table)

    out_cols = [out for _, out in COLS]
    with open(out_path, "w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["player_id", "Player"] + out_cols)
        for pid, r in rows.items():
            writer.writerow([pid, r["Player"]] + [r[c] for c in out_cols])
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
