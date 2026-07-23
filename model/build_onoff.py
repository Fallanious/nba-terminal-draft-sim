import csv
import os
import sys
import time

import requests
from bs4 import BeautifulSoup, Comment

HERE = os.path.dirname(os.path.abspath(__file__))
OUT_DIR = os.path.join(HERE, "onoffratings")
URL = "https://www.basketball-reference.com/players/{letter}/{pid}/on-off/{year}"

# basketball-reference throttles ~20 req/min; 4s keeps us safe.
DELAY = 4


def find_table(html, tid):
    soup = BeautifulSoup(html, "lxml")
    t = soup.find("table", id=tid)
    if t is not None:
        return t
    for c in soup.find_all(string=lambda x: isinstance(x, Comment)):
        if tid in c:
            inner = BeautifulSoup(c, "lxml").find("table", id=tid)
            if inner is not None:
                return inner
    return None


def num(s):
    s = (s or "").replace("+", "").strip()
    try:
        return float(s)
    except ValueError:
        return None


def parse_onoff(html):
    """Pull the 'On - Off' row: team ORtg diff (offense), opp ORtg diff
    (defense), and net diff. These are scoreboard differentials, not box
    estimates -- a clean, non-circular target."""
    t = find_table(html, "on-off")
    if t is None:
        return None
    for tr in t.find("tbody").find_all("tr"):
        cells = tr.find_all(["th", "td"])
        label = cells[0].get_text(strip=True).lower()
        if "on" in label and "off" in label and ("-" in label or "\u2212" in label):
            d = {c.get("data-stat"): c.get_text(strip=True) for c in cells}
            return {
                "off_onoff": num(d.get("off_rtg")),
                "def_onoff": num(d.get("opp_off_rtg")),
                "net_onoff": num(d.get("diff_off_rtg")),
            }
    return None


def unique_players(year, min_mp):
    """One entry per player id from the pool, keeping the largest-minutes stint."""
    pool_path = os.path.join(HERE, f"player_pool_{year}.csv")
    players = {}
    with open(pool_path, newline="") as f:
        for r in csv.DictReader(f):
            pid = r.get("Player-additional", "")
            if not pid:
                continue
            mp = num(r.get("MP")) or 0
            if pid not in players or mp > players[pid]["mp"]:
                players[pid] = {"name": r["Player"], "team": r["team"], "mp": mp}
    return {pid: v for pid, v in players.items() if v["mp"] >= min_mp}


def load_done(out_path):
    done = set()
    if os.path.exists(out_path):
        with open(out_path, newline="") as f:
            for r in csv.DictReader(f):
                done.add(r["player_id"])
    return done


def main():
    year = sys.argv[1] if len(sys.argv) > 1 else "2026"
    min_mp = float(sys.argv[2]) if len(sys.argv) > 2 else 0.0

    os.makedirs(OUT_DIR, exist_ok=True)
    out_path = os.path.join(OUT_DIR, f"onoff{year}.csv")

    players = unique_players(year, min_mp)
    done = load_done(out_path)
    todo = [pid for pid in players if pid not in done]
    print(f"{len(players)} players >= {min_mp:.0f} MP; {len(done)} already done; "
          f"{len(todo)} to scrape.")

    new_file = not os.path.exists(out_path)
    headers = {"User-Agent": "Mozilla/5.0 (onoff-scraper)"}
    with open(out_path, "a", newline="") as f:
        writer = csv.writer(f)
        if new_file:
            writer.writerow(["player_id", "Player", "team",
                             "off_onoff", "def_onoff", "net_onoff"])
            f.flush()

        for pid in todo:
            info = players[pid]
            url = URL.format(letter=pid[0], pid=pid, year=year)
            try:
                resp = requests.get(url, headers=headers, timeout=30)
                if resp.status_code != 200:
                    print(f"  HTTP {resp.status_code}: {pid}")
                    time.sleep(DELAY)
                    continue
                res = parse_onoff(resp.text)
                if res is None or res["off_onoff"] is None:
                    print(f"  no on-off data: {pid}")
                    time.sleep(DELAY)
                    continue
                writer.writerow([pid, info["name"], info["team"],
                                 res["off_onoff"], res["def_onoff"], res["net_onoff"]])
                f.flush()
                print(f"  ok {info['name']:<24} off={res['off_onoff']:+.1f} "
                      f"def={res['def_onoff']:+.1f}")
            except Exception as e:
                print(f"  FAILED {pid}: {e}")
            time.sleep(DELAY)

    print("Done.")


if __name__ == "__main__":
    main()
