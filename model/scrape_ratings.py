import csv
import os
import sys

import requests
from bs4 import BeautifulSoup, Comment

URL = "https://www.basketball-reference.com/leagues/NBA_{year}_ratings.html"

# Net-rating CSVs land here by default.
OUT_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "netratings")

# data-stat -> output header, matching model/2025netrating.csv.
STAT_TO_COL = [
    ("ranker", "Rk"),
    ("team_name", "Team"),
    ("conf_id", "Conf"),
    ("div_id", "Div"),
    ("wins", "W"),
    ("losses", "L"),
    ("win_loss_pct", "W/L%"),
    ("mov", "MOV"),
    ("off_rtg", "ORtg"),
    ("def_rtg", "DRtg"),
    ("net_rtg", "NRtg"),
    ("mov_adj", "MOV/A"),
    ("off_rtg_adj", "ORtg/A"),
    ("def_rtg_adj", "DRtg/A"),
    ("net_rtg_adj", "NRtg/A"),
]

# Top grouping row in 2025netrating.csv.
GROUP_ROW = ["", "", "", "", "", "", "", "Unadjusted", "Unadjusted",
             "Unadjusted", "Unadjusted", "Adjusted", "Adjusted",
             "Adjusted", "Adjusted"]


def fetch_html(year):
    url = URL.format(year=year)
    headers = {"User-Agent": "Mozilla/5.0 (ratings-scraper)"}
    resp = requests.get(url, headers=headers, timeout=30)
    resp.raise_for_status()
    return resp.text


def find_ratings_table(html):
    soup = BeautifulSoup(html, "lxml")
    table = soup.find("table", id="ratings")
    if table is not None:
        return table
    for comment in soup.find_all(string=lambda t: isinstance(t, Comment)):
        if "ratings" in comment:
            inner = BeautifulSoup(comment, "lxml")
            table = inner.find("table", id="ratings")
            if table is not None:
                return table
    raise ValueError("Could not find ratings table on page.")


def parse_rows(table):
    rows = []
    for tr in table.find("tbody").find_all("tr"):
        if tr.get("class") and "thead" in tr.get("class"):
            continue
        cells = {c.get("data-stat"): c.get_text(strip=True)
                 for c in tr.find_all(["th", "td"])}
        if not cells:
            continue
        rows.append([cells.get(stat, "") for stat, _ in STAT_TO_COL])
    return rows


def scrape(year, out_path):
    html = fetch_html(year)
    table = find_ratings_table(html)
    rows = parse_rows(table)

    header = [col for _, col in STAT_TO_COL]
    with open(out_path, "w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(GROUP_ROW)
        writer.writerow(header)
        writer.writerows(rows)
    print(f"Wrote {len(rows)} teams to {out_path}")


def main():
    if len(sys.argv) < 2:
        print("Usage: python scrape_ratings.py YEAR [output.csv]")
        print("Example: python scrape_ratings.py 2025")
        sys.exit(1)
    year = sys.argv[1]
    if len(sys.argv) > 2:
        out_path = sys.argv[2]
    else:
        os.makedirs(OUT_DIR, exist_ok=True)
        out_path = os.path.join(OUT_DIR, f"{year}netrating.csv")
    scrape(year, out_path)


if __name__ == "__main__":
    main()
