"""Map stats.nba.com rows to bbref player ids via player_pool_{year}.csv."""
import csv
import os
import re

from textfix import fix_mojibake

HERE = os.path.dirname(os.path.abspath(__file__))

NBA_TO_BREF = {"BKN": "BRK", "PHX": "PHO", "CHA": "CHO", "NO": "NOP"}


def bref_year_to_season(year):
    y = int(year)
    return f"{y - 1}-{str(y)[-2:]}"


def norm_name(s):
    s = fix_mojibake(s or "").lower()
    s = re.sub(r"[^a-z\s]", "", s)
    return " ".join(s.split())


def to_float(s):
    try:
        return float(s or 0)
    except ValueError:
        return 0.0


def load_pool_index(year):
    path = os.path.join(HERE, f"player_pool_{year}.csv")
    by_key = {}
    by_name = {}
    with open(path, newline="") as f:
        for r in csv.DictReader(f):
            pid = r.get("Player-additional", "")
            if not pid:
                continue
            name = norm_name(r["Player"])
            team = r["team"]
            mp = to_float(r.get("MP"))
            key = (name, team)
            if key not in by_key or mp > by_key[key]["mp"]:
                by_key[key] = {"player_id": pid, "Player": r["Player"],
                               "team": team, "mp": mp}
            by_name.setdefault(name, {})
            if pid not in by_name[name] or mp > by_name[name][pid]:
                by_name[name][pid] = mp
    return by_key, by_name


def map_nba_row(player_name, nba_team, by_key, by_name):
    name = norm_name(player_name)
    team = NBA_TO_BREF.get(nba_team, nba_team)
    hit = by_key.get((name, team))
    if hit:
        return hit["player_id"], hit["Player"], hit["team"]
    pids = by_name.get(name, {})
    if len(pids) == 1:
        pid = next(iter(pids))
        for info in by_key.values():
            if info["player_id"] == pid:
                return pid, info["Player"], info["team"]
    return None, player_name, team
