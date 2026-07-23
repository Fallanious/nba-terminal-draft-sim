"""Rank players using exported playerLR weights (on/off net impact)."""
import csv
import os
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
PARAMS_PATH = os.path.join(HERE, "player_model_params.csv")


def load_models():
    off = {"bias": 0.0, "terms": []}
    defm = {"bias": 0.0, "terms": []}
    def_trust = 0.25
    with open(PARAMS_PATH, newline="") as f:
        for row in csv.DictReader(f):
            side = row["side"]
            feat = row["feature"]
            mean = float(row["mean"])
            std = float(row["std"]) or 1.0
            weight = float(row["weight"])
            if side == "meta" and feat == "DEF_TRUST":
                def_trust = weight
            elif side == "off":
                if feat == "BIAS":
                    off["bias"] = weight
                else:
                    off["terms"].append((feat, mean, std, weight))
            elif side == "def":
                if feat == "BIAS":
                    defm["bias"] = weight
                else:
                    defm["terms"].append((feat, mean, std, weight))
    return off, defm, def_trust


def to_float(s):
    s = (s or "").strip()
    if not s:
        return 0.0
    try:
        return float(s)
    except ValueError:
        return 0.0


def predict(row, model):
    total = model["bias"]
    for name, mean, std, weight in model["terms"]:
        z = (to_float(row.get(name)) - mean) / std
        total += z * weight
    return total


def main():
    year = sys.argv[1] if len(sys.argv) > 1 else "2026"
    min_mp = float(sys.argv[2]) if len(sys.argv) > 2 else 0.0
    top_n = int(sys.argv[3]) if len(sys.argv) > 3 else 25

    features_path = os.path.join(HERE, f"player_features_{year}.csv")
    off, defm, def_trust = load_models()

    with open(features_path, newline="") as f:
        players = [r for r in csv.DictReader(f) if to_float(r["MP"]) >= min_mp]

    off_preds = [predict(p, off) for p in players]
    def_preds = [predict(p, defm) for p in players]
    def_mean = sum(def_preds) / len(def_preds) if def_preds else 0.0

    for p, off_p, def_p in zip(players, off_preds, def_preds):
        def_adj = def_mean + (def_p - def_mean) * def_trust
        p["off"] = off_p
        p["def_adj"] = def_adj
        p["score"] = off_p - def_adj

    players.sort(key=lambda p: p["score"], reverse=True)

    print(f"Top {top_n} by predicted on/off net impact "
          f"({year}, min {min_mp:.0f} MP, {len(players)} players):\n")
    print(f"{'#':>3}  {'net':>6}  {'off':>6}  {'def':>6}  {'MP':>5}  {'tm':<3}  player")
    for i, p in enumerate(players[:top_n], start=1):
        print(f"{i:>3}  {p['score']:>6.1f}  {p['off']:>6.1f}  {p['def_adj']:>6.1f}  "
              f"{p['MP']:>5}  {p['team']:<3}  {p['Player']}")


if __name__ == "__main__":
    main()
