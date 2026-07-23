"""Prototype: reconstruct on-court lineups for ONE game from bbref play-by-play.

Approach (the cheap hypothesis): start each team with its 5 box-score starters,
then apply every "X enters the game for Y" sub in order, carrying lineups across
quarter boundaries (no reset).

Validation: every abbreviated player named in an event ("J. Embiid misses...",
"block by J. Brown") must be on the court at that moment, and each team must
always have exactly 5. If violations cluster at quarter starts, we need the
period-start inference. If there are ~none, the simple approach is enough.

Usage: python pbp_lineups.py [game_id]   (default 202210180BOS)
"""
import re
import sys

import requests
from bs4 import BeautifulSoup, Comment

BOX_URL = "https://www.basketball-reference.com/boxscores/{gid}.html"
PBP_URL = "https://www.basketball-reference.com/boxscores/pbp/{gid}.html"
HEADERS = {"User-Agent": "Mozilla/5.0 (pbp-proto)"}

SUFFIXES = {"jr.", "sr.", "ii", "iii", "iv", "jr", "sr"}
NAME_RE = re.compile(r"\b([A-Z])\.\s*([A-Z][A-Za-z'\u2019\-]+)")
SUB_RE = re.compile(r"^(.*?) enters the game for (.*?)$")


def get(url):
    return requests.get(url, headers=HEADERS, timeout=30).text


def find_table(soup, tid):
    t = soup.find("table", id=tid)
    if t is not None:
        return t
    for c in soup.find_all(string=lambda x: isinstance(x, Comment)):
        if tid in c:
            t = BeautifulSoup(c, "lxml").find("table", id=tid)
            if t is not None:
                return t
    return None


def abbrev_key(full_name):
    """'Joel Embiid' -> 'J. Embiid'; 'Danuel House Jr.' -> 'D. House'."""
    toks = full_name.split()
    while toks and toks[-1].lower().strip(".") in {s.strip(".") for s in SUFFIXES}:
        toks.pop()
    if len(toks) < 2:
        return full_name
    initial = toks[0][0]
    surname = toks[-1]
    return f"{initial}. {surname}"


def load_box(gid):
    """Return (team_ids, abbrev->pid map, starters per team)."""
    soup = BeautifulSoup(get(BOX_URL.format(gid=gid)), "lxml")
    team_ids = [t.get("id").split("-")[1]
                for t in soup.find_all("table")
                if t.get("id", "").startswith("box-") and t.get("id").endswith("game-basic")]
    abbrev = {}
    starters = {}
    pid_team = {}
    pid_name = {}
    for team in team_ids:
        tbl = find_table(soup, f"box-{team}-game-basic")
        roster = []
        for i, tr in enumerate(tbl.find("tbody").find_all("tr")):
            if tr.get("class") and "thead" in tr.get("class"):
                continue
            th = tr.find("th")
            name = th.get_text(strip=True)
            pid = th.get("data-append-csv", name)
            if not name or name == "Reserves":
                continue
            key = abbrev_key(name)
            abbrev.setdefault(key, []).append(pid)
            pid_team[pid] = team
            pid_name[pid] = name
            roster.append(pid)
        starters[team] = roster[:5]
    return team_ids, abbrev, starters, pid_team, pid_name


def parse_pbp(gid):
    """Yield events in order: dict(quarter, time, names=[abbrev keys], sub=(in,out,col))."""
    soup = BeautifulSoup(get(PBP_URL.format(gid=gid)), "lxml")
    t = find_table(soup, "pbp")
    quarter = 1  # Q1 has no "Start of 1st quarter" row; it begins immediately
    for tr in t.find_all("tr"):
        cells = tr.find_all(["th", "td"])
        texts = [c.get_text(" ", strip=True) for c in cells]
        line = " | ".join(texts)
        mq = re.search(r"Start of (\d)(?:st|nd|rd|th) quarter", line)
        if mq:
            quarter = int(mq.group(1))
            continue
        mo = re.search(r"Start of (\d)(?:st|nd|rd|th) overtime", line)
        if mo:
            quarter = 4 + int(mo.group(1))
            continue
        if len(cells) < 6 or not texts[0] or ":" not in texts[0]:
            continue
        time = texts[0]
        away_desc, home_desc = texts[1], texts[5]
        for col, desc in ((1, away_desc), (5, home_desc)):
            if not desc:
                continue
            ms = SUB_RE.match(desc)
            if ms:
                yield {"quarter": quarter, "time": time, "col": col, "desc": desc,
                       "sub": (abbrev_key(ms.group(1)), abbrev_key(ms.group(2)), col),
                       "names": []}
            else:
                names = [f"{i}. {s}" for i, s in NAME_RE.findall(desc)]
                yield {"quarter": quarter, "time": time, "col": col, "desc": desc,
                       "sub": None, "names": names}


def infer_period_starters(events, col_team, pid_team, resolve):
    """For each (quarter, team), the 5 on court at tip-off of that period.

    Rule: within a period, a player's FIRST appearance tells us where they were.
    If it's a sub-IN, they came off the bench. If it's an action or a sub-OUT,
    they were already on the floor -> a period starter. Players returning between
    quarters have no sub event, so this is the only way to catch them.
    """
    by_q = {}
    for ev in events:
        by_q.setdefault(ev["quarter"], []).append(ev)

    starters = {}
    for q, evs in by_q.items():
        seen = set()
        on_start = {}
        for ev in evs:
            if ev["sub"]:
                kin, kout, col = ev["sub"]
                team = col_team[col]
                pout, pin = resolve(kout), resolve(kin)
                if pout and pout not in seen:        # subbed out, never seen -> started
                    on_start.setdefault(team, set()).add(pout)
                    seen.add(pout)
                if pin:                              # subbed in -> bench this period
                    seen.add(pin)
            else:
                for key in ev["names"]:
                    pid = resolve(key)
                    if pid and pid not in seen:
                        team = pid_team.get(pid)
                        if team:
                            on_start.setdefault(team, set()).add(pid)
                            seen.add(pid)
        starters[q] = on_start
    return starters


def validate_game(gid, verbose=False):
    """Reconstruct lineups for one game; return (checked, violations, size_warn,
    q1_matches_box)."""
    team_ids, abbrev, starters, pid_team, _ = load_box(gid)
    away, home = team_ids[0], team_ids[1]
    col_team = {1: away, 5: home}

    def resolve(key):
        pids = abbrev.get(key, [])
        return pids[0] if len(pids) == 1 else None

    events = list(parse_pbp(gid))
    period_starters = infer_period_starters(events, col_team, pid_team, resolve)

    q1_match = (period_starters.get(1, {}).get(away, set()) == set(starters[away])
                and period_starters.get(1, {}).get(home, set()) == set(starters[home]))

    violations = size_warn = checked = 0
    cur_q = None
    on = {}
    for ev in events:
        if ev["quarter"] != cur_q:
            cur_q = ev["quarter"]
            ps = period_starters.get(cur_q, {})
            on = {away: set(ps.get(away, set())), home: set(ps.get(home, set()))}
            for team in (away, home):
                if len(on[team]) != 5:
                    size_warn += 1
                    if verbose:
                        print(f"  [Q{cur_q} {team} {len(on[team])} starters: "
                              f"{sorted(on[team])}]")
        if ev["sub"]:
            kin, kout, col = ev["sub"]
            team = col_team[col]
            pin, pout = resolve(kin), resolve(kout)
            if pout:
                on[team].discard(pout)
            if pin:
                on[team].add(pin)
        else:
            for key in ev["names"]:
                pid = resolve(key)
                if pid is None:
                    continue
                checked += 1
                if pid not in on[away] and pid not in on[home]:
                    violations += 1
                    if verbose and violations <= 25:
                        print(f"  [OFF-COURT] Q{ev['quarter']} {ev['time']} "
                              f"{key} -> {pid}")
    return checked, violations, size_warn, q1_match


def fetch_game_ids(month_url, limit=None):
    soup = BeautifulSoup(get(month_url), "lxml")
    ids = []
    for a in soup.select('td[data-stat="box_score_text"] a'):
        href = a.get("href", "")
        m = re.search(r"/boxscores/(\d{9}[A-Z]{3})\.html", href)
        if m:
            ids.append(m.group(1))
    return ids[:limit] if limit else ids


def main():
    args = sys.argv[1:]
    if args and args[0] == "--batch":
        n = int(args[1]) if len(args) > 1 else 8
        url = ("https://www.basketball-reference.com/leagues/"
               "NBA_2023_games-october.html")
        gids = fetch_game_ids(url, n)
        print(f"Validating {len(gids)} games:\n")
        print(f"{'game':<16} {'checked':>8} {'violat':>7} {'size!=5':>8} {'Q1=box':>7}")
        tot_v = tot_s = 0
        for gid in gids:
            try:
                checked, viol, sz, q1 = validate_game(gid)
                tot_v += viol
                tot_s += sz
                print(f"{gid:<16} {checked:>8} {viol:>7} {sz:>8} {str(q1):>7}")
            except Exception as e:
                print(f"{gid:<16} FAILED: {e}")
        print(f"\nTotal violations: {tot_v}   total size!=5 periods: {tot_s}")
        return

    gid = args[0] if args else "202210180BOS"
    checked, viol, sz, q1 = validate_game(gid, verbose=True)
    print(f"\nGame {gid}: checked {checked}, off-court violations {viol}, "
          f"size!=5 periods {sz}, Q1 matches box: {q1}")


if __name__ == "__main__":
    main()
