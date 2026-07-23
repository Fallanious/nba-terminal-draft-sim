"""Patch nba_api to use curl_cffi (stats.nba.com blocks plain requests)."""
try:
    from curl_cffi import requests as cr
except ImportError as e:
    raise ImportError("pip install curl_cffi") from e

from nba_api.stats.library.http import NBAStatsHTTP


def patch_nba_session(impersonate="chrome120", timeout=60):
    session = cr.Session(impersonate=impersonate)
    session.get("https://www.nba.com/stats/", timeout=20)
    if not hasattr(NBAStatsHTTP, "set_session"):
        raise RuntimeError("nba_api too old — run: pip install -U nba_api")
    NBAStatsHTTP.set_session(session)
    NBAStatsHTTP.timeout = timeout
    return session
