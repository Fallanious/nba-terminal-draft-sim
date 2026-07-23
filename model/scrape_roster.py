"""Scrape height (and weight) from the team roster table on bbref.

Height is stored as inches in the output (e.g. 6-10 -> 82) for easy modeling.
Merged into player_pool / player_features via build_player_pool.py.

Batch: python scrape_roster.py
Single: python scrape_roster.py BOS 2026
"""
import csv
import os
import re
import sys
import time

import requests
from bs4 import BeautifulSoup, Comment

from teams import TEAMS

URL = "https://www.basketball-reference.com/teams/{team}/{year}.html"
OUT_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "roster")

YEARS = range(2022, 2027)
DELAY = 4


def fetch_html(team, year):
    url = URL.format(team=team.upper(), year=year)
    headers = {"User-Agent": "Mozilla/5.0 (roster-scraper)"}
    resp = requests.get(url, headers=headers, timeout=30)
    resp.raise_for_status()
    return resp.text


def find_roster_table(html):
    soup = BeautifulSoup(html, "lxml")
    table = soup.find("table", id="roster")
    if table is not None:
        return table
    for comment in soup.find_all(string=lambda t: isinstance(t, Comment)):
        if 'id="roster"' in comment:
            inner = BeautifulSoup(comment, "lxml").find("table", id="roster")
            if inner is not None:
                return inner
    raise ValueError("Could not find roster table on page.")


def height_inches(s):
    """'6-10' -> 82 inches."""
    s = (s or "").strip()
    if not s or "-" not in s:
        return ""
    ft, inch = s.split("-", 1)
    try:
        return str(int(ft) * 12 + int(inch))
    except ValueError:
        return ""


PLAYER_HREF = re.compile(r"/players/[a-z]/([a-z0-9]+)\.html")


def player_id_from_cell(cell):
    pid = cell.get("data-append-csv", "")
    if pid:
        return pid
    a = cell.find("a")
    if a and a.get("href"):
        m = PLAYER_HREF.search(a["href"])
        if m:
            return m.group(1)
    return ""


def parse_rows(table):
    rows = {}
    for tr in table.find("tbody").find_all("tr"):
        cells = tr.find_all(["th", "td"])
        if not cells:
            continue
        d = {c.get("data-stat"): c.get_text(strip=True) for c in cells}
        pid = ""
        for c in cells:
            if c.get("data-stat") == "player":
                pid = player_id_from_cell(c)
                break
        if not pid:
            continue
        rows[pid] = {
            "Player": d.get("player", ""),
            "Pos": d.get("pos", ""),
            "Height": height_inches(d.get("height", "")),
            "Weight": d.get("weight", ""),
        }
    return rows


def scrape(team, year, out_path):
    html = fetch_html(team, year)
    table = find_roster_table(html)
    rows = parse_rows(table)
    with open(out_path, "w", newline="") as f:
        w = csv.writer(f)
        w.writerow(["player_id", "Player", "Pos", "Height", "Weight"])
        for pid, r in rows.items():
            w.writerow([pid, r["Player"], r["Pos"], r["Height"], r["Weight"]])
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
