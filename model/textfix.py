"""Fix UTF-8 names that were saved as Latin-1 mojibake (e.g. DonÄ\x8diÄ\x87 -> Dončić)."""


def fix_mojibake(s):
    if not s:
        return s
    try:
        return s.encode("latin-1").decode("utf-8")
    except (UnicodeDecodeError, UnicodeEncodeError):
        return s
