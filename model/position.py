"""Position buckets for player impact modeling.

PG/SG/G -> guard, SF/F -> wing, PF/C -> big.
Used as one-hot features so box-stat slopes can differ by role.
"""

POS_BUCKETS = ("pos_guard", "pos_wing", "pos_big")


def bucket(pos):
    p = (pos or "").strip().upper().split("-")[0]
    if p in ("PG", "SG", "G"):
        return "pos_guard"
    if p in ("SF", "F"):
        return "pos_wing"
    if p in ("PF", "C"):
        return "pos_big"
    return None


def encode(pos):
    """Return [pos_guard, pos_wing, pos_big] one-hot (all 0 if unknown)."""
    out = [0.0, 0.0, 0.0]
    b = bucket(pos)
    if b is not None:
        out[POS_BUCKETS.index(b)] = 1.0
    return out
