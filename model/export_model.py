import csv
import os

from per36LR import FEATURES, add_bias, fit_normal_equation, load_data

HERE = os.path.dirname(os.path.abspath(__file__))
PARAMS_PATH = os.path.join(HERE, "model_params.csv")


def main():
    # Fit on ALL rows for final ranking weights (no held-out split here:
    # CV already validated the approach; now we want every drop of data).
    X, y, _ = load_data()

    mean = X.mean(axis=0)
    std = X.std(axis=0)
    std[std == 0] = 1.0

    X_std = (X - mean) / std
    w = fit_normal_equation(add_bias(X_std), y)

    # Layout for easy C parsing: one row per term.
    # Score = BIAS_weight + sum_i ((feat_i - mean_i)/std_i) * weight_i
    with open(PARAMS_PATH, "w", newline="") as f:
        writer = csv.writer(f)
        writer.writerow(["feature", "mean", "std", "weight"])
        writer.writerow(["BIAS", 0.0, 1.0, w[0]])
        for i, col in enumerate(FEATURES):
            writer.writerow([col, round(mean[i], 6), round(std[i], 6), w[i + 1]])

    print(f"Wrote {len(FEATURES) + 1} params to {PARAMS_PATH}")


if __name__ == "__main__":
    main()
