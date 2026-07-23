"""Turn one game's play-by-play into a stint table (SCORE format).

A "stint" is a span where the same 10 players are on the floor. It ends whenever
any substitution happens or a new quarter begins (lineups can change at the
break). For each stint we record the two lineups, points each way, and an
estimate of possessions.

Possessions use the standard estimator on the stint's events (combined teams):
    n_pos = FGA + 0.44 * FTA + TOV - OREB
margin (per 100 poss, SCORE convention):
    margin = (home_points - away_points) / n_pos * 100

Output columns match nba_2223_season_stints.csv so build_rapm can consume them.

Usage: python build_stints.py [game_id]   (default 202210180BOS)
"""
import csv
import os
import re
import sys

from pbp_lineups import infer_period_starters, load_box, parse_pbp

HERE = os.path.dirname(os.path.abspath(__file__))
OUT_DIR = os.path.join(HERE, "data", "stints")

MADE_2 = re.compile(r"makes 2-pt")
MADE_3 = re.compile(r"makes 3-pt")
FGA_RE = re.compile(r"(makes|misses) (2|3)-pt")
# Free throws can be qualified: technical / flagrant / clear path.
FTA_RE = re.compile(r"(makes|misses)(?: \w+)? free throw")
MADE_FT = re.compile(r"makes(?: \w+)? free throw")
TOV_RE = re.compile(r"Turnover by")
OREB_RE = re.compile(r"Offensive rebound by")


def event_stats(desc):
    """Return (points, fga, fta, tov, oreb) contributed by one event description."""
    pts = fga = fta = tov = oreb = 0
    if MADE_3.search(desc):
        pts += 3
    elif MADE_2.search(desc):
        pts += 2
    if FGA_RE.search(desc):
        fga += 1
    if FTA_RE.search(desc):
        fta += 1
        if MADE_FT.search(desc):
            pts += 1
    if TOV_RE.search(desc):
        tov += 1
    if OREB_RE.search(desc):
        oreb += 1
    return pts, fga, fta, tov, oreb


def build_game(gid):
    team_ids, abbrev, starters, pid_team, pid_name = load_box(gid)
    away, home = team_ids[0], team_ids[1]
    col_team = {1: away, 5: home}

    def resolve(key):
        pids = abbrev.get(key, [])
        return pids[0] if len(pids) == 1 else None

    events = list(parse_pbp(gid))
    period_starters = infer_period_starters(events, col_team, pid_team, resolve)

    stints = []
    cur_q = None
    on = {away: set(), home: set()}
    acc = None  # current stint accumulator

    def lineup_key(team):
        return "_".join(sorted(on[team]))

    def open_stint():
        return {"away_lineup": lineup_key(away), "home_lineup": lineup_key(home),
                "away_points": 0, "home_points": 0,
                "fga": 0, "fta": 0, "tov": 0, "oreb": 0}

    def close_stint(st):
        if st is None:
            return
        n_pos = st["fga"] + 0.44 * st["fta"] + st["tov"] - st["oreb"]
        if n_pos <= 0:
            return  # skip empty/degenerate stints
        st["n_pos"] = round(n_pos, 2)
        st["margin"] = round((st["home_points"] - st["away_points"]) / n_pos * 100, 4)
        stints.append(st)

    for ev in events:
        if ev["quarter"] != cur_q:                # new period: reset lineup, new stint
            close_stint(acc)
            cur_q = ev["quarter"]
            ps = period_starters.get(cur_q, {})
            on = {away: set(ps.get(away, set())), home: set(ps.get(home, set()))}
            acc = open_stint()

        if ev["sub"]:                              # lineup change: close + open stint
            close_stint(acc)
            kin, kout, col = ev["sub"]
            team = col_team[col]
            pin, pout = resolve(kin), resolve(kout)
            if pout:
                on[team].discard(pout)
            if pin:
                on[team].add(pin)
            acc = open_stint()
            continue

        pts, fga, fta, tov, oreb = event_stats(ev["desc"])
        team = col_team[ev["col"]]
        if team == home:
            acc["home_points"] += pts
        else:
            acc["away_points"] += pts
        acc["fga"] += fga
        acc["fta"] += fta
        acc["tov"] += tov
        acc["oreb"] += oreb

    close_stint(acc)
    return gid, away, home, stints, pid_name


def main():
    gid = sys.argv[1] if len(sys.argv) > 1 else "202210180BOS"
    gid, away, home, stints, _ = build_game(gid)
    os.makedirs(OUT_DIR, exist_ok=True)
    out = os.path.join(OUT_DIR, f"{gid}.csv")
    cols = ["away_lineup", "home_lineup", "n_pos",
            "away_points", "home_points", "margin"]
    with open(out, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=cols, extrasaction="ignore")
        w.writeheader()
        w.writerows(stints)

    tot_pos = sum(s["n_pos"] for s in stints)
    tot_h = sum(s["home_points"] for s in stints)
    tot_a = sum(s["away_points"] for s in stints)
    print(f"Game {gid}: {away} {tot_a} @ {home} {tot_h}")
    print(f"{len(stints)} stints, {tot_pos:.0f} total possessions "
          f"(~{tot_pos/2:.0f} per team).")
    print(f"Wrote {out}\n")
    print("First 6 stints:")
    print(f"{'n_pos':>6} {'a_pts':>5} {'h_pts':>5} {'margin':>8}  lineups")
    for s in stints[:6]:
        print(f"{s['n_pos']:>6} {s['away_points']:>5} {s['home_points']:>5} "
              f"{s['margin']:>8}  {s['away_lineup'][:20]}.. / {s['home_lineup'][:20]}..")


if __name__ == "__main__":
    main()
