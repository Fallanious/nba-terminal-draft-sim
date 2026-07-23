import csv
import os
import sys

import requests
from bs4 import BeautifulSoup, Comment

URL = "https://www.basketball-reference.com/teams/{team}/{year}.html"

# Per-36 CSVs land here by default.
OUT_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "per36s")

# Output column order, matching model/per36s/phi2026.csv.
COLUMNS = [
    "Rk", "Player", "Age", "Pos", "G", "GS", "MP", "FG", "FGA", "FG%",
    "3P", "3PA", "3P%", "2P", "2PA", "2P%", "eFG%", "FT", "FTA", "FT%",
    "ORB", "DRB", "TRB", "AST", "STL", "BLK", "TOV", "PF", "PTS", "Awards",
]


def fetch_html(team, year):
    url = URL.format(team=team.upper(), year=year)
    headers = {"User-Agent": "Mozilla/5.0 (per36-scraper)"}
    resp = requests.get(url, headers=headers, timeout=30)
    resp.raise_for_status()
    return resp.text


def find_per36_table(html):
    soup = BeautifulSoup(html, "lxml")
    # Regular-season per-36 table; "_post" is playoffs.
    table = soup.find("table", id="per_minute_stats")
    if table is not None:
        return table
    # Some tables are hidden inside HTML comments.
    for comment in soup.find_all(string=lambda t: isinstance(t, Comment)):
        if "per_minute_stats" in comment:
            inner = BeautifulSoup(comment, "lxml")
            table = inner.find("table", id="per_minute_stats")
            if table is not None:
                return table
    raise ValueError("Could not find per_minute_stats table on page.")


def parse_rows(table):
    rows = []
    body = table.find("tbody")
    for tr in body.find_all("tr"):
        # Skip mid-table header rows.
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
                # Match bball-ref CSV export: awards concatenated, no commas.
                text = text.replace(",", "")
            row[stat] = text
            if stat in ("player", "name_display"):
                row["Player-additional"] = cell.get("data-append-csv", "")
        rows.append(row)
    return rows


# Map output column -> possible data-stat keys (names vary by season).
STAT_KEYS = {
    "Rk": ["ranker"],
    "Player": ["name_display", "player"],
    "Age": ["age"],
    "Pos": ["pos"],
    "G": ["games"],
    "GS": ["games_started"],
    "MP": ["mp"],
    "FG": ["fg_per_minute_36", "fg_per_mp"],
    "FGA": ["fga_per_minute_36", "fga_per_mp"],
    "FG%": ["fg_pct"],
    "3P": ["fg3_per_minute_36", "fg3_per_mp"],
    "3PA": ["fg3a_per_minute_36", "fg3a_per_mp"],
    "3P%": ["fg3_pct"],
    "2P": ["fg2_per_minute_36", "fg2_per_mp"],
    "2PA": ["fg2a_per_minute_36", "fg2a_per_mp"],
    "2P%": ["fg2_pct"],
    "eFG%": ["efg_pct"],
    "FT": ["ft_per_minute_36", "ft_per_mp"],
    "FTA": ["fta_per_minute_36", "fta_per_mp"],
    "FT%": ["ft_pct"],
    "ORB": ["orb_per_minute_36", "orb_per_mp"],
    "DRB": ["drb_per_minute_36", "drb_per_mp"],
    "TRB": ["trb_per_minute_36", "trb_per_mp"],
    "AST": ["ast_per_minute_36", "ast_per_mp"],
    "STL": ["stl_per_minute_36", "stl_per_mp"],
    "BLK": ["blk_per_minute_36", "blk_per_mp"],
    "TOV": ["tov_per_minute_36", "tov_per_mp"],
    "PF": ["pf_per_minute_36", "pf_per_mp"],
    "PTS": ["pts_per_minute_36", "pts_per_mp"],
    "Awards": ["awards"],
}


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
    table = find_per36_table(html)
    rows = parse_rows(table)

    header = COLUMNS + ["Player-additional"]
    with open(out_path, "w", newline="") as f:
        writer = csv.DictWriter(f, fieldnames=header)
        writer.writeheader()
        for i, row in enumerate(rows, start=1):
            writer.writerow(to_output_row(row, i))
    print(f"Wrote {len(rows)} players to {out_path}")


def main():
    if len(sys.argv) < 3:
        print("Usage: python scrape_per36.py TEAM YEAR [output.csv]")
        print("Example: python scrape_per36.py BOS 2026")
        sys.exit(1)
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
