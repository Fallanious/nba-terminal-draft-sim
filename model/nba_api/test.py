"""Smoke test: can we reach stats.nba.com for defensive tracking data?

NBA.com blocks plain Python requests (TLS fingerprint). curl_cffi impersonates
Chrome so nba_api calls work. See: https://github.com/swar/nba_api/issues/652

Install:
    pip install curl_cffi "nba_api>=1.4"
"""
try:
    from curl_cffi import requests as cr
except ImportError:
    raise SystemExit("Missing curl_cffi. Run: pip install curl_cffi")
from nba_api.stats.endpoints import leaguedashptdefend
from nba_api.stats.library.http import NBAStatsHTTP


def patch_nba_session(impersonate="chrome120"):
    session = cr.Session(impersonate=impersonate)
    print(f"Warming up nba.com (impersonate={impersonate})...")
    resp = session.get("https://www.nba.com/stats/", timeout=20)
    print(f"  warmup status={resp.status_code}")
    if hasattr(NBAStatsHTTP, "set_session"):
        NBAStatsHTTP.set_session(session)
    else:
        raise SystemExit("nba_api too old — run: pip install -U nba_api")
    NBAStatsHTTP.timeout = 60


def main():
    patch_nba_session()

    print("Fetching LeagueDashPtDefend (closest-defender tracking)...")
    r = leaguedashptdefend.LeagueDashPtDefend(
        season="2024-25",
        season_type_all_star="Regular Season",
        defense_category="Overall",
        per_mode_simple="PerGame",
    )
    df = r.get_data_frames()[0]
    print(f"OK: {len(df)} players\n")
    print(df[["PLAYER_NAME", "D_FG_PCT", "NORMAL_FG_PCT", "PCT_PLUSMINUS"]].head(10))


if __name__ == "__main__":
    main()
