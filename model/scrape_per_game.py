"""Scrape Basketball-Reference team per-game stats tables.

Example page: https://www.basketball-reference.com/teams/BOS/2026.html
Writes one CSV per team to model/per_games/{team}{year}.csv
"""
import csv
import os
import sys
import time

import requests
from bs4 import BeautifulSoup, Comment

from teams import TEAMS

URL = "https://www.basketball-reference.com/teams/{team}/{year}.html"
OUT_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "per_games")

COLUMNS = [
    "Rk", "Player", "Age", "Pos", "G", "GS", "MP", "FG", "FGA", "FG%",
    "3P", "3PA", "3P%", "2P", "2PA", "2P%", "eFG%", "FT", "FTA", "FT%",
    "ORB", "DRB", "TRB", "AST", "STL", "BLK", "TOV", "PF", "PTS", "Awards",
]

STAT_KEYS = {
    "Rk": ["ranker"],
    "Player": ["name_display", "player"],
    "Age": ["age"],
    "Pos": ["pos"],
    "G": ["games"],
    "GS": ["games_started"],
    "MP": ["mp_per_g"],
    "FG": ["fg_per_g"],
    "FGA": ["fga_per_g"],
    "FG%": ["fg_pct"],
    "3P": ["fg3_per_g"],
    "3PA": ["fg3a_per_g"],
    "3P%": ["fg3_pct"],
    "2P": ["fg2_per_g"],
    "2PA": ["fg2a_per_g"],
    "2P%": ["fg2_pct"],
    "eFG%": ["efg_pct"],
    "FT": ["ft_per_g"],
    "FTA": ["fta_per_g"],
    "FT%": ["ft_pct"],
    "ORB": ["orb_per_g"],
    "DRB": ["drb_per_g"],
    "TRB": ["trb_per_g"],
    "AST": ["ast_per_g"],
    "STL": ["stl_per_g"],
    "BLK": ["blk_per_g"],
    "TOV": ["tov_per_g"],
    "PF": ["pf_per_g"],
    "PTS": ["pts_per_g"],
    "Awards": ["awards"],
}


def fetch_html(team, year):
    url = URL.format(team=team.upper(), year=year)
    headers = {"User-Agent": "Mozilla/5.0 (per-game-scraper)"}
    resp = requests.get(url, headers=headers, timeout=30)
    resp.raise_for_status()
    return resp.text


def find_per_game_table(html):
    soup = BeautifulSoup(html, "lxml")
    table = soup.find("table", id="per_game_stats")
    if table is not None:
        return table
    for comment in soup.find_all(string=lambda t: isinstance(t, Comment)):
        if "per_game_stats" in comment and "per_game_stats_post" not in comment:
            inner = BeautifulSoup(comment, "lxml")
            table = inner.find("table", id="per_game_stats")
            if table is not None:
                return table
    raise ValueError("Could not find per_game_stats table on page.")


def parse_rows(table):
    rows = []
    body = table.find("tbody")
    for tr in body.find_all("tr"):
        if tr.get("class") and "thead" in tr.get("class"):
            continue
        cells = tr.find_all(["th", "td"])
        if not cells:
            continue
        row = {}
        for cell in cells:
            stat = cell.get("data-stat")
            if stat is None:
                continue
            text = cell.get_text(strip=True)
            if stat == "awards":
                text = text.replace(",", "")
            row[stat] = text
            if stat in ("player", "name_display"):
                row["Player-additional"] = cell.get("data-append-csv", "")
        name = row.get("name_display") or row.get("player") or ""
        if not name or name == "Team Totals":
            continue
        rows.append(row)
    return rows


def to_output_row(row, rank):
    out = {}
    for col in COLUMNS:
        value = ""
        for key in STAT_KEYS[col]:
            if key in row:
                value = row[key]
                break
        out[col] = value
    if not out["Rk"]:
        out["Rk"] = str(rank)
    out["Player-additional"] = row.get("Player-additional", "")
    return out


def scrape(team, year, out_path):
    html = fetch_html(team, year)
    table = find_per_game_table(html)
    rows = parse_rows(table)

    header = COLUMNS + ["Player-additional"]
    with open(out_path, "w", newline="", encoding="utf-8") as f:
        writer = csv.DictWriter(f, fieldnames=header)
        writer.writeheader()
        for i, row in enumerate(rows, start=1):
            writer.writerow(to_output_row(row, i))
    print(f"Wrote {len(rows)} players to {out_path}")
    return len(rows)


def scrape_all(year, delay=0.4):
    os.makedirs(OUT_DIR, exist_ok=True)
    total = 0
    for team in TEAMS:
        out_path = os.path.join(OUT_DIR, f"{team.lower()}{year}.csv")
        try:
            n = scrape(team, year, out_path)
            total += n
        except Exception as exc:
            print(f"FAILED {team} {year}: {exc}")
        time.sleep(delay)
    print(f"Done: {total} player rows across {len(TEAMS)} teams")


def main():
    if len(sys.argv) < 2:
        print("Usage:")
        print("  python scrape_per_game.py YEAR          # all 30 teams")
        print("  python scrape_per_game.py TEAM YEAR     # one team")
        print("  python scrape_per_game.py TEAM YEAR out.csv")
        sys.exit(1)

    if len(sys.argv) == 2:
        scrape_all(sys.argv[1])
        return

    team = sys.argv[1]
    year = sys.argv[2]
    if len(sys.argv) > 3:
        out_path = sys.argv[3]
    else:
        os.makedirs(OUT_DIR, exist_ok=True)
        out_path = os.path.join(OUT_DIR, f"{team.lower()}{year}.csv")
    scrape(team, year, out_path)


if __name__ == "__main__":
    main()
