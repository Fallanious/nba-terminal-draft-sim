"""Linear regression: predict team season net rating from per-36 volume stats.

Fill in each TODO. The plumbing (loading, splitting calls, printing) is done.
The math you implement: standardize, add bias, solve normal equation, score.
"""
import csv
import os

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
FEATURES_PATH = os.path.join(HERE, "features.csv")

# All volume stats available in features.csv.
ALL_VOLUME = [
    "FG", "FGA", "3P", "3PA", "2P", "2PA", "FT", "FTA",
    "ORB", "DRB", "TRB", "AST", "STL", "BLK", "TOV", "PF", "PTS",
]

# Features to actually use.
# NOTE: FG = 2P+3P, FGA = 2PA+3PA, TRB = ORB+DRB, PTS = 2*2P+3*3P+FT.
# Those exact dependencies make X^T X singular. This list drops them so the
# normal equation is solvable. Edit it if you want to experiment.
FEATURES = [
    "2P", "2PA", "3P", "3PA", "FT", "FTA",
    "ORB", "DRB", "AST", "STL", "BLK", "TOV", "PF",
]


def load_data():
    """Return (X, y, feature_names). X is (n_samples, n_features), y is (n_samples,)."""
    with open(FEATURES_PATH, newline="") as f:
        rows = list(csv.DictReader(f))
    X = np.array([[float(r[col]) for col in FEATURES] for r in rows])
    y = np.array([float(r["NRtg"]) for r in rows])
    return X, y, FEATURES


def train_test_split(X, y, test_frac=0.2, seed=0):
    """Shuffle rows, then split off the last `test_frac` as the test set."""
    rng = np.random.default_rng(seed)
    idx = rng.permutation(len(y))
    X, y = X[idx], y[idx]
    n_test = int(len(y) * test_frac)
    # TODO: slice X and y into train/test using n_test.
    #   Convention here: TEST is the FIRST n_test rows, TRAIN is the rest.
    X_test, X_train = X[:n_test], X[n_test:]
    y_test, y_train = y[:n_test], y[n_test:]
    # print(X_test)
    return X_train, X_test, y_train, y_test
    # raise NotImplementedError("split X, y into X_train, X_test, y_train, y_test")


def standardize(X_train, X_test):
    """Z-score features using TRAIN mean/std only, apply to both.

    Why train-only stats? The test set must stay unseen. Computing the
    mean/std over all data leaks test info into training.
    """
    mean = X_train.mean(axis=0)
    std = X_train.std(axis=0)
    std[std == 0] = 1.0  # guard against divide-by-zero on constant columns
    # TODO: return (X_train - mean)/std and (X_test - mean)/std
    # print("mean:", mean)
    # print("std:", std)
    # print("minus mean:", X_train-mean)
    return (X_train - mean)/std, (X_test - mean)/std
    # raise NotImplementedError("z-score X_train and X_test with train mean/std")


def add_bias(X):
    """Prepend a column of ones so the model can learn an intercept."""
    # TODO: return X with a leading column of 1s, shape (n, d+1).
    # Hint: np.ones((len(X), 1)) and np.hstack.
    col_ones = np.ones((len(X),1), dtype=int)
    with_bias = np.hstack((col_ones,X))
    # print("X:",with_bias)
    return with_bias
    # raise NotImplementedError("prepend a column of ones to X")


def fit_normal_equation(X, y):
    """Solve w = (X^T X)^-1 X^T y. X already includes the bias column."""
    # TODO: implement the normal equation and return w.
    # Hint: np.linalg.inv, the @ operator, and X.T.
    w = np.linalg.inv(X.T @ X) @ X.T @ y
    return w
    # (Once it works, try swapping to np.linalg.lstsq and compare.)
    # raise NotImplementedError("solve for w with the normal equation")


def predict(X, w):
    """X includes the bias column. Return X @ w."""
    # TODO: return predictions.
    return X @ w
    # raise NotImplementedError("return X @ w")


def r2_score(y_true, y_pred):
    """R^2 = 1 - SS_res / SS_tot."""
    # TODO: compute and return R^2.
    ss_resm, ss_tot = np.sum((y_true - y_pred)**2), np.sum((y_true - np.mean(y_true))**2)
    return 1 - ss_resm / ss_tot
    # raise NotImplementedError("compute R^2")


def rmse(y_true, y_pred):
    """Root mean squared error."""
    # TODO: compute and return RMSE.
    return np.sqrt(np.mean((y_true - y_pred)**2))
    # raise NotImplementedError("compute RMSE")


def cross_validate(X, y, k=5, seed=0):
    """k-fold CV: every sample is held out for testing exactly once.

    Returns the list of per-fold test R^2 scores. Reuses the same pipeline
    as main (standardize -> add_bias -> fit -> predict -> score).
    """
    rng = np.random.default_rng(seed)
    idx = rng.permutation(len(y))
    folds = np.array_split(idx, k)  # k index arrays of (nearly) equal size

    scores = []
    for i in range(k):
        # TODO: build the row indices for this fold.
        #   test_idx  = the i-th fold  -> folds[i]
        test_idx = folds[i]
        train_idx = np.concatenate([folds[j] for j in range(k) if j != i])
        #   train_idx = every OTHER fold concatenated together
        #   Hint: np.concatenate([folds[j] for j in range(k) if j != i])
        # raise NotImplementedError("build test_idx and train_idx for fold i")

        X_train, X_test = X[train_idx], X[test_idx]
        y_train, y_test = y[train_idx], y[test_idx]

        X_train, X_test = standardize(X_train, X_test)
        X_train_b, X_test_b = add_bias(X_train), add_bias(X_test)
        w = fit_normal_equation(X_train_b, y_train)
        test_pred = predict(X_test_b, w)
        scores.append(r2_score(y_test, test_pred))

    return scores


def main():
    X, y, names = load_data()
    print(f"Loaded {X.shape[0]} samples, {X.shape[1]} features: {names}")

    X_train, X_test, y_train, y_test = train_test_split(X, y)
    X_train, X_test = standardize(X_train, X_test)
    X_train_b, X_test_b = add_bias(X_train), add_bias(X_test)

    w = fit_normal_equation(X_train_b, y_train)

    print("weights:", w)

    train_pred = predict(X_train_b, w)
    test_pred = predict(X_test_b, w)

    print(f"Train  R^2={r2_score(y_train, train_pred):.3f}  "
          f"RMSE={rmse(y_train, train_pred):.3f}")
    print(f"Test   R^2={r2_score(y_test, test_pred):.3f}  "
          f"RMSE={rmse(y_test, test_pred):.3f}")

    scores = cross_validate(X, y, k=5)
    scores = np.array(scores)
    print(f"\n5-fold test R^2 per fold: {np.round(scores, 3)}")
    print(f"mean={scores.mean():.3f}  std={scores.std():.3f}")


if __name__ == "__main__":
    main()
