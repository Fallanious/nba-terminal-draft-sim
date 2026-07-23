"""Render bbref headshots for the draft sim player panel.

Formats:
  halfblock — grayscale half-blocks (default), assets/faces/{id}.txt
  bitmoji   — flat cel-shade cartoon, assets/faces/{id}.toon.txt
  braille  — truecolor Unicode braille (experimental), assets/faces/{id}.bt

Braille: 24x14 terminal cells = 48x56 logical pixels, RGB per cell.

Single: python3 scripts/render_faces.py powelno01
Batch:  python3 scripts/render_faces.py --all
"""
import argparse
import os
import sys

from PIL import Image, ImageEnhance, ImageFilter, ImageOps

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HEADSHOT_DIR = os.path.join(ROOT, "assets", "headshots")
FACE_DIR = os.path.join(ROOT, "assets", "faces")

DEFAULT_W = 24
DEFAULT_H = 14
BG_CUTOFF = 235
PROC_SIZE = 200
BRAILLE_BASE = 0x2800

# Unicode braille dot layout (dx, dy, bit)
BRAILLE_DOTS = (
    (0, 0, 1),
    (1, 0, 8),
    (0, 1, 2),
    (1, 1, 16),
    (0, 2, 4),
    (1, 2, 32),
    (0, 3, 64),
    (1, 3, 128),
)

GRAY_LEVELS = 8
EDGE_THRESH = 58
EDGE_DARKEN = 18
MIN_TONE = 50
SHADE_TONES = (255, 240, 224, 206, 186, 166, 146, 126, 106, 86, 68, 52)
GRAY_HALF = [
    [" ", " ", " ", "░", "░", "▒", "▒", "▄"],
    [" ", "░", "░", "░", "▒", "▒", "▓", "▓"],
    ["░", "░", "▒", "▒", "▒", "▓", "▓", "▓"],
    ["░", "▒", "▒", "▓", "▓", "▓", "▓", "█"],
    ["▒", "▒", "▓", "▓", "▓", "█", "█", "█"],
    ["▀", "▓", "▓", "▓", "█", "█", "█", "█"],
    ["▀", "▓", "▓", "█", "█", "█", "█", "█"],
    ["▀", "▓", "█", "█", "█", "█", "█", "█"],
]


def lum(r, g, b):
    return 0.299 * r + 0.587 * g + 0.114 * b


def is_background(r, g, b, cutoff=BG_CUTOFF):
    return r >= cutoff and g >= cutoff and b >= cutoff


def normalize_background_rgb(img, cutoff=BG_CUTOFF):
    px = img.load()
    w, h = img.size
    for y in range(h):
        for x in range(w):
            r, g, b = px[x, y]
            if lum(r, g, b) >= cutoff:
                px[x, y] = (255, 255, 255)
    return img


def face_crop_box(img, pad=0.06):
    """Return (left, top, right, bottom) face square in pixel coords."""
    gray = img.convert("L")
    px = gray.load()
    w, h = gray.size
    min_x, min_y, max_x, max_y = w, h, 0, 0
    found = False
    for y in range(h):
        for x in range(w):
            if px[x, y] < 250:
                found = True
                min_x = min(min_x, x)
                min_y = min(min_y, y)
                max_x = max(max_x, x)
                max_y = max(max_y, y)
    if not found:
        return (0, 0, w, h)
    bw = max_x - min_x
    bh = max_y - min_y
    cx = (min_x + max_x) // 2
    face_cy = min_y + int(bh * 0.34)
    side = int(max(bw, bh * 0.72) * (1.0 + pad))
    left = max(cx - side // 2, 0)
    top = max(face_cy - int(side * 0.40), 0)
    right = min(left + side, w)
    bottom = min(top + side, h)
    return (left, top, right, bottom)


def prepare_rgb(img_path):
    img = Image.open(img_path).convert("RGB")
    img = normalize_background_rgb(img)
    box = face_crop_box(img)
    img = img.crop(box)
    img = ImageOps.autocontrast(img, cutoff=1)
    img = ImageEnhance.Contrast(img).enhance(1.22)
    img = ImageEnhance.Sharpness(img).enhance(1.7)
    img = img.filter(ImageFilter.UnsharpMask(radius=1, percent=140, threshold=2))
    img = img.resize((PROC_SIZE, PROC_SIZE), Image.LANCZOS)
    return img


def braille_cell(px, w, x0, y0):
    """Build one braille char + truecolor from a 2x4 RGB block."""
    samples = []
    for dy in range(4):
        for dx in range(2):
            x, y = x0 + dx, y0 + dy
            r, g, b = px[y * w + x]
            if not is_background(r, g, b):
                samples.append((r, g, b, lum(r, g, b)))

    if not samples:
        return 255, 255, 255, 0

    mean_lum = sum(s[3] for s in samples) / len(samples)
    thresh = min(228, mean_lum + 18)

    bits = 0
    rs = gs = bs = nc = 0
    for dx, dy, bit in BRAILLE_DOTS:
        x, y = x0 + dx, y0 + dy
        r, g, b = px[y * w + x]
        if is_background(r, g, b):
            continue
        if lum(r, g, b) < thresh:
            bits |= bit
            rs += r
            gs += g
            bs += b
            nc += 1

    if bits == 0:
        return 255, 255, 255, 0

    return rs // nc, gs // nc, bs // nc, bits


def render_braille(img_path, width=DEFAULT_W, height=DEFAULT_H):
    img = prepare_rgb(img_path)
    pw, ph = width * 2, height * 4
    img = img.resize((pw, ph), Image.LANCZOS)
    px = list(img.getdata())
    rows = []
    for row in range(height):
        cells = []
        for col in range(width):
            r, g, b, bits = braille_cell(px, pw, col * 2, row * 4)
            cells.append(f"{r},{g},{b},{bits}")
        rows.append(" ".join(cells))
    return rows


def write_braille(player_id, rows, width, height):
    os.makedirs(FACE_DIR, exist_ok=True)
    out = os.path.join(FACE_DIR, f"{player_id}.bt")
    with open(out, "w", encoding="utf-8") as f:
        f.write(f"BRAILLETC {width} {height}\n")
        f.write("\n".join(rows) + "\n")
    return out


# --- legacy half-block pipeline ---

def normalize_background_gray(img, cutoff=BG_CUTOFF):
    px = img.load()
    w, h = img.size
    for y in range(h):
        for x in range(w):
            if px[x, y] >= cutoff:
                px[x, y] = 255
    return img


def lift_shadows(lum):
    return int((lum / 255.0) ** 0.78 * 255)


def nearest_tone(val, tones=SHADE_TONES):
    return min(tones, key=lambda t: abs(val - t))


def apply_shading_gray(img):
    img = ImageOps.autocontrast(img, cutoff=1)
    img = ImageEnhance.Contrast(img).enhance(1.28)
    img = ImageEnhance.Sharpness(img).enhance(1.9)
    img = img.filter(ImageFilter.UnsharpMask(radius=1, percent=160, threshold=2))
    w, h = img.size
    base = img.load()
    blurred = img.filter(ImageFilter.GaussianBlur(radius=0.5))
    edges = blurred.filter(ImageFilter.FIND_EDGES)
    edge_px = edges.load()
    out = Image.new("L", (w, h))
    out_px = out.load()
    for y in range(h):
        for x in range(w):
            lv = lift_shadows(base[x, y])
            if lv >= 250:
                out_px[x, y] = 255
                continue
            tone = nearest_tone(lv)
            if edge_px[x, y] >= EDGE_THRESH:
                tone = max(MIN_TONE, tone - EDGE_DARKEN)
            else:
                tone = max(MIN_TONE, tone)
            out_px[x, y] = tone
    return out


def prepare_gray(img_path):
    img = Image.open(img_path).convert("L")
    img = normalize_background_gray(img)
    rgb = img.convert("RGB")
    box = face_crop_box(rgb)
    img = img.crop(box)
    img = img.resize((PROC_SIZE, PROC_SIZE), Image.LANCZOS)
    return apply_shading_gray(img)


def quant_level(val, levels=GRAY_LEVELS):
    return min(int(val * levels / 256), levels - 1)


def gray_half_char(top_lum, bot_lum):
    return GRAY_HALF[quant_level(top_lum)][quant_level(bot_lum)]


def render_halfblocks(img_path, width=DEFAULT_W, height=DEFAULT_H):
    img = prepare_gray(img_path)
    img = img.resize((width, height * 2), Image.NEAREST)
    px = list(img.getdata())
    lines = []
    for row in range(height):
        chars = []
        for col in range(width):
            top = px[(row * 2) * width + col]
            bot = px[(row * 2 + 1) * width + col]
            chars.append(gray_half_char(top, bot))
        lines.append("".join(chars))
    return lines


def write_halfblock(player_id, lines):
    os.makedirs(FACE_DIR, exist_ok=True)
    out = os.path.join(FACE_DIR, f"{player_id}.txt")
    with open(out, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    return out


# --- bitmoji / cel-shade cartoon pipeline ---

CEL_TONES = (255, 225, 192, 150, 95, 38)
INK_TONE = 38
FEATURE_TONE = 95
HAIR_TONE = 38
EDGE_INK = 48
EDGE_SOFT = 28


def nearest_cel(val, tones=CEL_TONES):
    best = tones[0]
    best_d = abs(val - best)
    for t in tones[1:]:
        d = abs(val - t)
        if d < best_d:
            best = t
            best_d = d
    return best


def stamp_bitmoji_features(out_px, w, h):
    """Overlay simple avatar features (eyes, brows, mouth) on cel face."""

    def in_face(x, y):
        return 0 <= x < w and 0 <= y < h and out_px[x, y] < 250

    def fill_ellipse(cx, cy, rx, ry, tone, only_face=True):
        rx = max(rx, 1)
        ry = max(ry, 1)
        for y in range(max(0, cy - ry), min(h, cy + ry + 1)):
            for x in range(max(0, cx - rx), min(w, cx + rx + 1)):
                dx = (x - cx) / rx
                dy = (y - cy) / ry
                if dx * dx + dy * dy <= 1.0:
                    if not only_face or in_face(x, y):
                        out_px[x, y] = tone

    eye_y = int(h * 0.44)
    eye_rx = max(int(w * 0.050), 2)
    eye_ry = max(int(h * 0.028), 1)
    for ex in (int(w * 0.37), int(w * 0.63)):
        fill_ellipse(ex, eye_y, eye_rx, eye_ry, INK_TONE)
        fill_ellipse(ex - max(eye_rx // 3, 1), eye_y - max(eye_ry // 2, 1),
                     max(eye_rx // 3, 1), max(eye_ry // 3, 1), 225)

    brow_y = int(h * 0.385)
    brow_half = max(int(w * 0.07), 2)
    for ex in (int(w * 0.37), int(w * 0.63)):
        for x in range(ex - brow_half, ex + brow_half + 1):
            for dy in range(2):
                y = brow_y + dy
                if in_face(x, y):
                    out_px[x, y] = min(out_px[x, y], FEATURE_TONE)

    nose_y = int(h * 0.58)
    mid = w // 2
    for i in range(max(int(h * 0.035), 2)):
        y = nose_y + i
        if in_face(mid, y):
            out_px[mid, y] = 150
        if mid + 1 < w and in_face(mid + 1, y):
            out_px[mid + 1, y] = 150

    mouth_y = int(h * 0.72)
    for x in range(int(w * 0.40), int(w * 0.60)):
        for dy in range(2):
            y = mouth_y + dy
            if in_face(x, y):
                out_px[x, y] = FEATURE_TONE


def apply_bitmoji_style(gray, rgb):
    """Flatten photo into cel bands + ink outlines (Bitmoji-ish avatar)."""
    gray = ImageOps.autocontrast(gray, cutoff=2)
    gray = ImageEnhance.Contrast(gray).enhance(1.4)

    flat = gray.filter(ImageFilter.MedianFilter(size=9))
    flat = flat.filter(ImageFilter.GaussianBlur(radius=2.0))

    sharp = gray.filter(ImageFilter.UnsharpMask(radius=1, percent=220, threshold=2))
    edges = sharp.filter(ImageFilter.FIND_EDGES)

    w, h = gray.size
    flat_px = flat.load()
    edge_px = edges.load()
    rgb_px = rgb.load()
    out = Image.new("L", (w, h))
    out_px = out.load()

    for y in range(h):
        ny = y / h
        for x in range(w):
            lv = flat_px[x, y]
            if lv >= 248:
                out_px[x, y] = 255
                continue

            r, g, b = rgb_px[x, y]
            tone = nearest_cel(lv)

            if ny < 0.40 and lum(r, g, b) < 120:
                tone = HAIR_TONE
            elif ny > 0.82 and lum(r, g, b) < 140:
                tone = min(tone, 150)

            edge = edge_px[x, y]
            if edge >= EDGE_INK:
                tone = INK_TONE
            elif edge >= EDGE_SOFT:
                tone = min(tone, FEATURE_TONE)

            out_px[x, y] = tone

    stamp_bitmoji_features(out_px, w, h)
    return out


def prepare_bitmoji(img_path):
    rgb = prepare_rgb(img_path)
    gray = rgb.convert("L")
    return apply_bitmoji_style(gray, rgb)


def render_bitmoji(img_path, width=DEFAULT_W, height=DEFAULT_H):
    img = prepare_bitmoji(img_path)
    img = img.resize((width, height * 2), Image.NEAREST)
    px = list(img.getdata())
    lines = []
    for row in range(height):
        chars = []
        for col in range(width):
            top = px[(row * 2) * width + col]
            bot = px[(row * 2 + 1) * width + col]
            chars.append(gray_half_char(top, bot))
        lines.append("".join(chars))
    return lines


def write_bitmoji(player_id, lines):
    os.makedirs(FACE_DIR, exist_ok=True)
    out = os.path.join(FACE_DIR, f"{player_id}.toon.txt")
    with open(out, "w", encoding="utf-8") as f:
        f.write("\n".join(lines) + "\n")
    return out


def face_output_ext(fmt):
    if fmt == "braille":
        return ".bt"
    if fmt == "bitmoji":
        return ".toon.txt"
    return ".txt"


def render_one(player_id, width, height, fmt, force=False):
    src = os.path.join(HEADSHOT_DIR, f"{player_id}.jpg")
    if not os.path.exists(src):
        return "missing_src"
    ext = face_output_ext(fmt)
    dst = os.path.join(FACE_DIR, f"{player_id}{ext}")
    if os.path.exists(dst) and not force:
        return "skip"
    try:
        if fmt == "braille":
            rows = render_braille(src, width, height)
            write_braille(player_id, rows, width, height)
        elif fmt == "bitmoji":
            lines = render_bitmoji(src, width, height)
            write_bitmoji(player_id, lines)
        else:
            lines = render_halfblocks(src, width, height)
            write_halfblock(player_id, lines)
        return "ok"
    except OSError as e:
        return f"error:{e}"


def render_all(width, height, fmt, force=False):
    ids = sorted(f[:-4] for f in os.listdir(HEADSHOT_DIR) if f.endswith(".jpg"))
    ok = skip = fail = 0
    for i, pid in enumerate(ids):
        st = render_one(pid, width, height, fmt, force=force)
        if st == "ok":
            ok += 1
        elif st == "skip":
            skip += 1
        else:
            fail += 1
            print(f"[{i + 1}/{len(ids)}] {pid} {st}")
        if (i + 1) % 100 == 0:
            print(f"... {i + 1}/{len(ids)}")
    print(f"Done: {ok} rendered, {skip} skipped, {fail} failed -> {FACE_DIR}")


def main():
    p = argparse.ArgumentParser(description="Render headshots for terminal face panel")
    p.add_argument("player_id", nargs="?", help="bbref player id (e.g. powelno01)")
    p.add_argument("--all", action="store_true")
    p.add_argument("--format", choices=("braille", "halfblock", "bitmoji"), default="halfblock")
    p.add_argument("--width", type=int, default=DEFAULT_W)
    p.add_argument("--height", type=int, default=DEFAULT_H)
    p.add_argument("--force", action="store_true")
    args = p.parse_args()

    if args.all:
        render_all(args.width, args.height, args.format, force=args.force)
    elif args.player_id:
        st = render_one(args.player_id, args.width, args.height, args.format, force=args.force)
        if st == "ok":
            ext = face_output_ext(args.format)
            print(f"Wrote {os.path.join(FACE_DIR, args.player_id + ext)}")
            src = os.path.join(HEADSHOT_DIR, f"{args.player_id}.jpg")
            if args.format == "braille":
                for row in render_braille(src, args.width, args.height):
                    print(row[:120] + ("..." if len(row) > 120 else ""))
            elif args.format == "bitmoji":
                for line in render_bitmoji(src, args.width, args.height):
                    print(line)
            else:
                for line in render_halfblocks(src, args.width, args.height):
                    print(line)
        else:
            print(st)
            sys.exit(1 if st != "skip" else 0)
    else:
        p.print_help()
        sys.exit(1)


if __name__ == "__main__":
    main()
