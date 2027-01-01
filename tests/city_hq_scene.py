"""Makes a small made-up street for --city-hq: python3 tests/city_hq_scene.py DIR"""
import sys, os, numpy as np

out = sys.argv[1]
os.makedirs(out, exist_ok=True)
RUBBER, CARP, LEAF, VEH, BLD, ROOF, STREET = 3, 4, 9, 18, 19, 20, 22


class Mesh:
    def __init__(self):
        self.v, self.i, self.m = [], [], []

    def quad(self, p, n, mat, colour, local, w=0.0):
        k = len(self.v)
        for a, l in zip(p, local):
            self.v.append([*a, *n, *l, *colour, w])
        self.i += [[k, k + 1, k + 2], [k, k + 2, k + 3]]
        self.m += [mat, mat]

    def box(self, lo, hi, mat, colour):
        lo, hi = np.array(lo, float), np.array(hi, float)
        for d in range(3):
            u, v = (d + 1) % 3, (d + 2) % 3
            for s in (0, 1):
                n = np.zeros(3)
                n[d] = 2 * s - 1
                p = []
                for a, b in ((0, 0), (1, 0), (1, 1), (0, 1)):
                    q = np.where([s] * 3, hi, lo)
                    q[u], q[v] = (lo, hi)[a][u], (lo, hi)[b][v]
                    p.append(q)
                self.quad(p, n, mat, colour, p)


def house(m, x, y, w, d, h, number, style):
    """Walls carry the window number across, the height, and the number of the house."""
    bay = 2.4
    corners = [(x, y), (x + w, y), (x + w, y + d), (x, y + d)]
    for a, b in zip(corners, corners[1:] + corners[:1]):
        length = np.hypot(b[0] - a[0], b[1] - a[1])
        n = ((b[1] - a[1]) / length, -(b[0] - a[0]) / length, 0)
        p = [(*a, 0), (*b, 0), (*b, h), (*a, h)]
        across = round(length / bay)
        m.quad(p, n, BLD, (0.42, 0.33, 0.25), [(0, 0, number), (across, 0, number), (across, h, number), (0, h, number)], style)
    p = [(*c, h) for c in corners]
    m.quad(p, (0, 0, 1), ROOF, (0.2, 0.19, 0.18), p)


def tree(lo, hi):
    """Two boxes to a node, halves along the longest side. Leaves are ~(first*8 + count-1)."""
    nodes, order, mid = [], list(range(len(lo))), (lo + hi) / 2

    def build(a, b):
        if b - a <= 2:
            return ~((a << 3) | (b - a - 1))
        c = mid[order[a:b]]
        axis = int(np.argmax(c.max(0) - c.min(0)))
        order[a:b] = sorted(order[a:b], key=lambda i: mid[i][axis])
        half, q = (a + b) // 2, len(nodes)
        nodes.append(None)
        boxes = []
        for s, e in ((a, half), (half, b)):
            l, h = lo[order[s:e]].min(0), hi[order[s:e]].max(0)
            boxes += [l[0], h[0], l[1], h[1], l[2], h[2]]
        nodes[q] = np.concatenate([np.array(boxes, "f4").view("i4"), [build(a, half), build(half, b), 0, 0]]).astype("i4")
        return q

    root = build(0, len(order))
    return np.array(nodes, "i4").reshape(-1, 16), order, root


world = Mesh()
p = [(-60, -60, 0), (60, -60, 0), (60, 140, 0), (-60, 140, 0)]
world.quad(p, (0, 0, 1), STREET, (0.1, 0.1, 0.1), p)
for k in range(4):
    for side in (0, 1):
        house(world, -27.6 if side == 0 else 13.2, 2 + k * 31.2, 14.4, 26.4, 14 + 7 * ((k * 3 + side * 2) % 5), 11 + k * 2 + side, (k + side) % 2)
bush, cab, nose = Mesh(), Mesh(), Mesh()
for a in np.linspace(0, np.pi, 7)[:-1]:
    c, s = np.cos(a), np.sin(a)
    p = [(-c, -s, 1), (c, s, 1), (c, s, 4), (-c, -s, 4)]
    bush.quad(p, (s, -c, 0), LEAF, (0.10, 0.16, 0.05), p)
cab.box((-0.9, -2.2, 0.35), (0.9, 2.2, 1.0), VEH, (1, 1, 1))
cab.box((-0.75, -1.2, 1.0), (0.75, 1.0, 1.5), RUBBER, (0.03, 0.03, 0.03))
nose.box((-0.8, 0.2, 0.0), (0.8, 2.9, 0.75), CARP, (0.02, 0.16, 0.16))
meshes = [world, bush, Mesh(), Mesh(), cab, Mesh(), Mesh(), Mesh(), Mesh(), nose]

copies, boxes = [], []


def copy(kind, x, y, turn, colour):
    c, s = np.cos(turn), np.sin(turn)
    X, Y = (c, -s, 0), (s, c, 0)
    k = float(np.array([kind], "i4").view("f4")[0])
    row = np.zeros(32, "f4")
    row[:16] = [x, y, 0, 0, *X, 0, *Y, 0, 0, 0, 1, 0]
    row[16:31] = [*X, 0, *Y, 0, 0, 0, 1, 0, *colour]
    row.view("i4")[7] = kind
    q = np.array(meshes[kind + 1].v)[:, :3] @ np.array([X, Y, (0, 0, 1)]) + (x, y, 0)
    copies.append(row)
    boxes.append((q.min(0), q.max(0)))


for k in range(8):
    copy(0, -10.5 if k % 2 else 10.5, 8 + k * 12, k * 0.7, (1, 1, 1))
for k in range(6):
    copy(3, (-3.2, 3.2)[k % 2], 10 + k * 15, 0, ((0.8, 0.5, 0.05), (0.5, 0.5, 0.52), (0.05, 0.06, 0.09))[k % 3])

start, nodes, tris, points, corners, mats = np.zeros(64, "i4"), [], [], [], [], []
at = np.zeros(5, int)
for k, m in enumerate(meshes):
    start[k * 6 : k * 6 + 5] = at
    if not m.m:
        continue
    v, i = np.array(m.v, "f4"), np.array(m.i, "i4")
    q = v[i][:, :, :3]
    n, order, root = tree(q.min(1), q.max(1))
    t = np.zeros((len(i), 12), "f4")
    t[:, :3], t[:, 4:7], t[:, 8:11] = q[order, 0], q[order, 1] - q[order, 0], q[order, 2] - q[order, 0]
    t.view("i4")[:, 3] = order
    start[k * 6 + 5] = root
    for store, a in ((nodes, n), (tris, t), (points, v), (corners, i.ravel()), (mats, np.array(m.m, "i4"))):
        store.append(a)
    at += [len(n), len(t), len(v), i.size, len(m.m)]
n, order, root = tree(np.array([b[0] for b in boxes]), np.array([b[1] for b in boxes]))
top = np.zeros((len(boxes), 16), "i4")
top[: len(n)] = n
start[60], start[61] = at[0], root
nodes.append(top)
styles = np.array([[1, 2.4, 3.6, 0.22, 0.78, 0.20, 0.78, 0.25, 0.8, 0.85, 0.9, 0.3, 0.28, 0.25, 0.10, 1], [4, 2.4, 3.6, 0.08, 0.92, 0.10, 0.90, 0.10, 0.6, 0.7, 0.75, 0.2, 0.2, 0.22, 0.35, 1]], "f4")
roads = np.array([0, 7, 13.2, 70, 6, 10], "f4")
head = np.array([at[0] + len(top), *at[1:], len(copies), len(styles), 3, 3, 1, 0, 0, 0, 0, 0, 0], "i4")[:16]
sun = np.array([-0.55, -0.45, 0.70])
sun /= np.linalg.norm(sun)
sx = np.cross(sun, (0, 0, 1))
sx /= np.linalg.norm(sx)
light = np.zeros(32, "f4")
light[:22] = [*sun, 0, 14, 11.5, 8, 0, *sx, 0, *np.cross(sun, sx), 0, -100, 100, 0, 0, 0.00004, np.tan(np.radians(34))]
up = np.sin(((np.arange(1024) + 0.5) / 1024 - 0.5) * np.pi)[:, None]
sky = np.zeros((1024, 2048, 4), "f4")
sky[..., :3] = ((1 - np.clip(up, 0, 1)) ** 3)[..., None] * (0.75, 0.72, 0.68) + (0.18, 0.32, 0.62)
with open(out + "/scene.dmp", "wb") as f:
    for a in (head, start, light, *nodes, *tris, *points, *corners, *mats, np.array(copies), np.array(order, "i4"), styles, roads, sky):
        f.write(a.tobytes())

shots = np.zeros((4, 2, 28), "f4")
for k in range(4):
    for e in range(2):
        y = -14 + k * 1.1 + e * 0.35
        look, right = np.array([0.02, 0.94, -0.34]), np.array([1, 0, 0])
        look /= np.linalg.norm(look)
        shots[k, e, :12] = [0, y, 7.2, *look, *right, *np.cross(right, look)]
        shots[k, e, 16:] = [0, y + 0.4, 5.9, 1, 0, 0, 0, 1, 0, 0, 0, 1]
with open(out + "/cameras.bin", "wb") as f:
    f.write(np.int32(4).tobytes() + shots.tobytes())
np.save(out + "/cars.npy", np.array([[8 + k, (-9, 9)[k % 2], 0, 110] for k in range(6)], "f4"))
np.save(out + "/exposure.npy", np.ones(4))
with open(out + "/film.txt", "w") as f:
    f.write("# from samples scene cameras cars exposure\n0 16 scene.dmp cameras.bin cars.npy exposure.npy\n")
print("triangles", at[1], "copies", len(copies))
