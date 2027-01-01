"""Compares two folders of .pfm pictures: python3 tests/city_hq_compare.py A B. Ends with 1 if they differ too much."""
import glob, os, sys, numpy as np


def read(path):
    with open(path, "rb") as f:
        assert f.readline() == b"PF\n"
        w, h = map(int, f.readline().split())
        f.readline()
        return np.frombuffer(f.read(), "<f4").reshape(h, w, 3)


names = sorted(os.path.basename(p) for p in glob.glob(sys.argv[1] + "/*.pfm"))
assert names, "no pictures"
bad = 0
for name in names:
    a, b = read(sys.argv[1] + "/" + name), read(sys.argv[2] + "/" + name)
    assert a.shape == b.shape and np.isfinite(a).all() and np.isfinite(b).all(), name
    assert a.std() > 0.01, name + " is empty"
    # the same random numbers on both sides: most points are equal, a few paths part where rounding differs
    near = np.abs(a - b).max(2) <= 0.02 * np.maximum(a, b).max(2) + 1e-3
    mean = abs(a.mean() - b.mean()) / a.mean()
    print(f"{name}: equal points {near.mean():.4f}, difference of the mean {mean:.5f}")
    bad |= near.mean() < 0.90 or mean > 0.01
sys.exit(int(bad))
