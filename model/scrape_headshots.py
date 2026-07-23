"""Download bbref player headshots for the draft pool.

Source page: https://www.basketball-reference.com/players/{letter}/{player_id}.html
Image: div.media-item img src (usually .../images/headshots/{player_id}.jpg)

Batch:  python scrape_headshots.py 2026
Single: python scrape_headshots.py wembavi01
"""
import csv
import os
import re
import sys
import time

import requests
from bs4 import BeautifulSoup

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
OUT_DIR = os.path.join(ROOT, "assets", "headshots")
MANIFEST = os.path.join(OUT_DIR, "manifest.csv")
POOL = os.path.join(HERE, "player_pool_{year}.csv")

PAGE_URL = "https://www.basketball-reference.com/players/{letter}/{pid}.html"
HEADERS = {"User-Agent": "Mozilla/5.0 (headshot-scraper)"}
DELAY = 4  # bbref ~20 req/min


def player_page_url(pid):
    return PAGE_URL.format(letter=pid[0], pid=pid)


def load_pool_ids(year):
    path = POOL.format(year=year)
    ids = set()
    with open(path, newline="") as f:
        for row in csv.DictReader(f):
            pid = row.get("Player-additional", "").strip()
            if pid:
                ids.add(pid)
    return sorted(ids)


def extract_headshot_url(html, pid):
    soup = BeautifulSoup(html, "lxml")
    img = soup.select_one("div.media-item img")
    if img and img.get("src"):
        return img["src"]
    m = re.search(rf"(https?://[^\"']+/headshots/{re.escape(pid)}\.jpg)", html)
    if m:
        return m.group(1)
    m = re.search(r"contentUrl\": \"([^\"]+headshots/[^\"]+\.jpg)\"", html)
    if m:
        return m.group(1)
    return None


def fetch_page(pid):
    url = player_page_url(pid)
    resp = requests.get(url, headers=HEADERS, timeout=30)
    resp.raise_for_status()
    return resp.text


def download_image(url, out_path):
    resp = requests.get(url, headers=HEADERS, timeout=30)
    resp.raise_for_status()
    with open(out_path, "wb") as f:
        f.write(resp.content)


def scrape_one(pid, force=False):
    out_path = os.path.join(OUT_DIR, f"{pid}.jpg")
    if os.path.exists(out_path) and not force:
        return {"player_id": pid, "url": "", "status": "skip"}

    try:
        html = fetch_page(pid)
        img_url = extract_headshot_url(html, pid)
        if not img_url:
            return {"player_id": pid, "url": "", "status": "no_image"}
        if img_url.startswith("/"):
            img_url = "https://www.basketball-reference.com" + img_url
        download_image(img_url, out_path)
        return {"player_id": pid, "url": img_url, "status": "ok"}
    except Exception as e:
        return {"player_id": pid, "url": "", "status": f"error:{e}"}


def write_manifest(rows):
    os.makedirs(OUT_DIR, exist_ok=True)
    with open(MANIFEST, "w", newline="") as f:
        w = csv.DictWriter(f, fieldnames=["player_id", "url", "status"])
        w.writeheader()
        w.writerows(rows)


def batch(year, force=False):
    ids = load_pool_ids(year)
    os.makedirs(OUT_DIR, exist_ok=True)
    rows = []
    ok = skip = fail = 0
    for i, pid in enumerate(ids):
        row = scrape_one(pid, force=force)
        rows.append(row)
        st = row["status"]
        if st == "ok":
            ok += 1
            print(f"[{i + 1}/{len(ids)}] {pid} -> {row['url']}")
        elif st == "skip":
            skip += 1
        else:
            fail += 1
            print(f"[{i + 1}/{len(ids)}] {pid} {st}")
        if st not in ("skip",):
            time.sleep(DELAY)
    write_manifest(rows)
    print(f"Done: {ok} downloaded, {skip} skipped, {fail} failed/missing -> {OUT_DIR}")


def main():
    if len(sys.argv) < 2:
        print("Usage: python scrape_headshots.py <year> | <player_id>")
        sys.exit(1)
    arg = sys.argv[1]
    force = "--force" in sys.argv
    if arg.isdigit():
        batch(int(arg), force=force)
    else:
        os.makedirs(OUT_DIR, exist_ok=True)
        row = scrape_one(arg, force=force)
        print(row)
        write_manifest([row])


if __name__ == "__main__":
    main()
