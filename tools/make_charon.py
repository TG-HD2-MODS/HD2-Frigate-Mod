"""Builds the frigate from the ship model. Ship model: Project Charon: Heavy Frigate by Kado3D.

The source model is not in this folder; this script reads it from where you keep it:

    python tools/make_charon.py <path to Project_Charon_Heavy_Frigate.glb>     (Python 3 with NumPy and Pillow)

What it changes, as asked:
    - the top and bottom of the bow are flattened into plates (the very tip a little less), Super Destroyer style
    - the cannons (the two long barrels along the top of the bow) move under the front, on a gun mount
    - two Rocket Sentry style anti-air turrets on the bow's flat deck
    - the Helldivers colour scheme: zones (masks below) coloured by the material's lookup texture in hellforge-data.json;
      the model's blue lights become yellow accents
    - the flames and the starfield are dropped; the engines get a blue glow (models/engine_glow.obj, its own shader)

Writes models/frigate.glb (node "body", material "Hull"), textures/frigate_data.png (base_data: the model's own normal
map, its panel detail as ambient occlusion, its roughness), textures/frigate_zones_0/1.png (id masks) and
models/engine_glow.obj. Prints where the turrets' rockets leave and where the nozzles are, for the C code and the shader.
"""
import io
import json
import math
import struct
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

HERE = Path(__file__).resolve().parent.parent
SCALE = 0.13           # glTF units to metres: about 81 m long
DATA_SIZE = 2048       # base_data
MASK_SIZE = 1024       # id masks
HULL, TRIM, YELLOW, STEEL, GUNMETAL, NOZZLE = range(6)

# --- Read the source ----------------------------------------------------------------------------------------------------
src = Path(sys.argv[1]) if len(sys.argv) > 1 else None
if src is None or not src.is_file():
    sys.exit("usage: python tools/make_charon.py <path to Project_Charon_Heavy_Frigate.glb>")
blob = src.read_bytes()
jlen = struct.unpack("<I", blob[12:16])[0]
gltf = json.loads(blob[20:20 + jlen])
BIN = blob[20 + jlen + 8:]
TYPES = {5126: np.float32, 5125: np.uint32, 5123: np.uint16, 5121: np.uint8}
WIDTH = {"SCALAR": 1, "VEC2": 2, "VEC3": 3, "VEC4": 4}


def accessor(i):
    a = gltf["accessors"][i]
    bv = gltf["bufferViews"][a["bufferView"]]
    dt = np.dtype(TYPES[a["componentType"]])
    n = WIDTH[a["type"]]
    off = bv.get("byteOffset", 0) + a.get("byteOffset", 0)
    stride = bv.get("byteStride", dt.itemsize * n)
    raw = np.frombuffer(BIN, dtype=np.uint8, count=stride * (a["count"] - 1) + dt.itemsize * n, offset=off)
    rows = np.lib.stride_tricks.as_strided(raw, shape=(a["count"], dt.itemsize * n), strides=(stride, 1))
    return rows.copy().view(dt).reshape(a["count"], n)


def image(name_start):
    for img in gltf["images"]:
        if img["name"].startswith(name_start):
            bv = gltf["bufferViews"][img["bufferView"]]
            o = bv.get("byteOffset", 0)
            return Image.open(io.BytesIO(BIN[o:o + bv["byteLength"]]))
    sys.exit(f"the model has no image {name_start}: is this the Charon model?")


def to_game(p):
    """glTF (Y up, the bow along +z) to the game's axes (x starboard, y forward, z up), in metres. A rotation, so
    triangles keep their winding."""
    return np.stack([-p[:, 0], p[:, 2], p[:, 1]], 1)


mesh_by_name = {m["name"]: m for m in gltf["meshes"]}
positions, normals, uvs, tris = [], [], [], []
for name in ("HeavyFrigate_pasted__lambert2_0_0", "HeavyFrigate_pasted__lambert2_0_1"):
    prim = mesh_by_name[name]["primitives"][0]
    a = prim["attributes"]
    base = sum(len(p) for p in positions)
    positions.append(to_game(accessor(a["POSITION"])) * SCALE)
    normals.append(to_game(accessor(a["NORMAL"])))
    uvs.append(accessor(a["TEXCOORD_0"]))
    tris.append(accessor(prim["indices"]).reshape(-1, 3).astype(np.int64) + base)
P = np.concatenate(positions).astype(np.float64)
N = np.concatenate(normals).astype(np.float64)
UV = np.concatenate(uvs).astype(np.float64)
T = np.concatenate(tris)
# The two primitives share one vertex list in the file: keep only the vertices the triangles use, once.
used, T = np.unique(T, return_inverse=True)
T = T.reshape(-1, 3)
P, N, UV = P[used], N[used], UV[used]
flame = to_game(accessor(mesh_by_name["Flame_lambert22_0"]["primitives"][0]["attributes"]["POSITION"])) * SCALE
print(f"Charon: {len(P)} vertices, {len(T)} triangles; {np.ptp(P[:, 0]):.1f} m wide, {np.ptp(P[:, 1]):.1f} m long")

# --- Its parts: the triangles' connected pieces ---------------------------------------------------------------------------
key = np.round(P, 3)
_, weld = np.unique(key, axis=0, return_inverse=True)
weld = weld.ravel()
parent = np.arange(weld.max() + 1)


def find(a):
    while parent[a] != a:
        parent[a] = parent[parent[a]]
        a = parent[a]
    return a


for t in weld[T]:
    ra, rb, rc = find(t[0]), find(t[1]), find(t[2])
    parent[rb] = ra
    parent[find(rc)] = ra
piece = np.array([find(weld[t[0]]) for t in T])

# The cannons: the two long barrels lying along the top of the bow (each 34 triangles, about 20 m long), with any small
# piece entirely inside their bounds.
cannon_tris = np.zeros(len(T), bool)
barrels = []
for p in np.unique(piece):
    sel = piece == p
    Q = P[T[sel].ravel()]
    lo, hi = Q.min(0), Q.max(0)
    if sel.sum() == 34 and hi[1] - lo[1] > 15 and lo[2] > 2.0 and lo[1] > 0:
        barrels.append((lo, hi))
if len(barrels) != 2:
    sys.exit(f"expected the two bow barrels, found {len(barrels)}: the model differs from the one this was made for")
for p in np.unique(piece):
    sel = piece == p
    Q = P[T[sel].ravel()]
    lo, hi = Q.min(0), Q.max(0)
    if any((lo >= b0 - 0.05).all() and (hi <= b1 + 0.05).all() for b0, b1 in barrels):
        cannon_tris |= sel
cannon_verts = np.unique(T[cannon_tris].ravel())
print(f"cannons: {cannon_tris.sum()} triangles in {len(barrels)} barrels")

# --- Flatten the bow's top and bottom -------------------------------------------------------------------------------------
# Vertices above TOP_CAP or below BOTTOM_CAP are pressed onto those planes, fading in from FLAT_FROM to FLAT_FULL along
# the ship, and a little less at the very tip (TIP_FROM on), so the front keeps some shape.
TOP_CAP, BOTTOM_CAP = 2.6, -3.2
FLAT_FROM, FLAT_FULL = 6.0, 13.0
TIP_FROM, TIP_TO, TIP_KEEP = 28.0, 36.0, 0.35


def smooth(a, b, x):
    k = np.clip((x - a) / (b - a), 0.0, 1.0)
    return k * k * (3 - 2 * k)


body = np.ones(len(P), bool)
body[cannon_verts] = False
w = smooth(FLAT_FROM, FLAT_FULL, P[:, 1]) * (1.0 - TIP_KEEP * smooth(TIP_FROM, TIP_TO, P[:, 1])) * body
before = P.copy()
P[:, 2] -= w * np.maximum(0.0, P[:, 2] - TOP_CAP)
P[:, 2] += w * np.maximum(0.0, BOTTOM_CAP - P[:, 2])
moved = np.abs(P[:, 2] - before[:, 2]) > 1e-4
print(f"flattened: {moved.sum()} vertices pressed flat")

# --- The cannons under the front ------------------------------------------------------------------------------------------
# Lowered from the top of the bow to hang below its flat underside, and a little forward, on a gun mount.
CANNON_DROP = (BOTTOM_CAP - 0.25) - max(b1[2] for _, b1 in barrels)
CANNON_FORWARD = 4.0
P[cannon_verts, 2] += CANNON_DROP
P[cannon_verts, 1] += CANNON_FORWARD
cannon_lo = P[cannon_verts].min(0)
cannon_hi = P[cannon_verts].max(0)
print(f"cannons now x {cannon_lo[0]:.1f}..{cannon_hi[0]:.1f}, y {cannon_lo[1]:.1f}..{cannon_hi[1]:.1f}, z {cannon_lo[2]:.1f}..{cannon_hi[2]:.1f}")

# Normals of the pressed triangles again (each vertex index keeps its own hard edges)
touched = moved[T].any(1)
if touched.any():
    fn = np.cross(P[T[:, 1]] - P[T[:, 0]], P[T[:, 2]] - P[T[:, 0]])
    acc = np.zeros_like(P)
    for k in range(3):
        np.add.at(acc, T[touched, k], fn[touched])
    redo = np.unique(T[touched].ravel())
    length = np.linalg.norm(acc[redo], axis=1, keepdims=True)
    ok = length[:, 0] > 1e-9
    N[redo[ok]] = acc[redo[ok]] / length[ok]

# --- Textures: base_data and the zone masks, from the model's own maps ---------------------------------------------------
diffuse = np.asarray(image("SS_17_D").convert("RGB").resize((DATA_SIZE, DATA_SIZE)), dtype=np.float32) / 255
emissive = np.asarray(image("SS_17_E").convert("RGB").resize((DATA_SIZE, DATA_SIZE)), dtype=np.float32) / 255
normal = np.asarray(image("SS_17_N").convert("RGB").resize((DATA_SIZE, DATA_SIZE)), dtype=np.float32) / 255
metalrough = np.asarray(image("SS_17_DIS").convert("RGBA").resize((DATA_SIZE, DATA_SIZE)), dtype=np.float32) / 255

lum = diffuse @ np.array([0.299, 0.587, 0.114], np.float32)
glow = emissive.max(axis=2)
lights = glow > 0.18                                       # the blue lights
lights = np.asarray(Image.fromarray((lights * 255).astype(np.uint8)).filter(ImageFilter.MaxFilter(5))) > 0

# The panel detail as ambient occlusion: the diffuse map's brightness against its usual level.
ao = np.clip(lum / np.percentile(lum, 90), 0.0, 1.0) ** 0.8
ao = 0.35 + 0.65 * ao
NORMAL_STRENGTH = 0.7                                       # the model's normal map, a little softened
nx = 0.5 + (normal[..., 0] - 0.5) * NORMAL_STRENGTH
ny = 0.5 + (normal[..., 1] - 0.5) * NORMAL_STRENGTH
rough = np.clip(metalrough[..., 1], 0.2, 0.95)

zones = np.full((DATA_SIZE, DATA_SIZE), HULL, np.uint8)
dark = lum < np.percentile(lum, 22)
bright = lum > np.percentile(lum, 88)
zones[dark] = TRIM
zones[bright & ~dark] = STEEL
zones[lights] = YELLOW
ao[lights] = 0.95
rough[lights] = 0.35

# Our own parts (the gun mount and the turrets) sample small swatches of texture the Charon's UVs never use: one per
# zone, each a 64 x 64 texel square (found by tools: they hold no Charon triangle).
SWATCHES = {HULL: (248, 160), YELLOW: (248, 168), STEEL: (248, 176), GUNMETAL: (0, 184), NOZZLE: (8, 184), TRIM: (16, 184)}
CELL = DATA_SIZE // 256
for zone, (cx, cy) in SWATCHES.items():
    x0, y0 = cx * CELL, cy * CELL
    zones[y0:y0 + 8 * CELL, x0:x0 + 8 * CELL] = zone
    ao[y0:y0 + 8 * CELL, x0:x0 + 8 * CELL] = 0.9
    nx[y0:y0 + 8 * CELL, x0:x0 + 8 * CELL] = 0.5
    ny[y0:y0 + 8 * CELL, x0:x0 + 8 * CELL] = 0.5
    rough[y0:y0 + 8 * CELL, x0:x0 + 8 * CELL] = 0.4 if zone == GUNMETAL else 0.55


def swatch_uv(zone):
    cx, cy = SWATCHES[zone]
    return ((cx + 4) / 256.0, (cy + 4) / 256.0)


data = np.zeros((DATA_SIZE, DATA_SIZE, 4), np.uint8)
data[..., 0] = np.clip(nx * 255, 0, 255)
data[..., 1] = np.clip(ny * 255, 0, 255)
data[..., 2] = np.clip(ao * 255, 0, 255)
data[..., 3] = np.clip(rough * 255, 0, 255)
(HERE / "textures").mkdir(exist_ok=True)
Image.fromarray(data, "RGBA").save(HERE / "textures" / "frigate_data.png")
small = np.asarray(Image.fromarray(zones).resize((MASK_SIZE, MASK_SIZE), Image.NEAREST))
for layer in range(2):
    m = np.zeros((MASK_SIZE, MASK_SIZE, 4), np.uint8)
    for c in range(4):
        m[..., c] = np.where(small == layer * 4 + c, 255, 0)
    Image.fromarray(m, "RGBA").save(HERE / "textures" / f"frigate_zones_{layer}.png")
guide_colours = np.array([(60, 62, 66), (20, 20, 22), (230, 165, 20), (120, 122, 126), (40, 40, 44), (12, 12, 14)], np.uint8)
Image.fromarray(guide_colours[zones]).resize((1024, 1024)).save(HERE / "textures" / "frigate_uv_layout.png")
print(f"textures: {lights.mean() * 100:.2f}% of the sheet is yellow lights, {dark.mean() * 100:.0f}% dark trim")

# --- Our own parts, and the parts that move ------------------------------------------------------------------------------
# The weapons are built to turn and tilt: each turret and each cannon is two joints, a yaw joint (turns about the vertical)
# and under it a pitch joint (tilts up and down), with the moving meshes on them. At rest they face forward. The mod turns
# them by name at run time (UnitNode, UnitSetLocalRotation): turret_l_yaw, turret_l_pitch, turret_r_..., cannon_l_...,
# cannon_r_... Each joint's mesh is written relative to the joint.
parts = {}   # part name -> list of (points [game axes, world], zone)
current = "body"


def face(points, zone, inside):
    points = [np.asarray(p, float) for p in points]
    c = sum(points) / len(points)
    n = np.cross(points[1] - points[0], points[2] - points[0])
    if np.dot(n, c - inside) < 0:
        points = points[::-1]
    parts.setdefault(current, []).append((points, zone))


def v(x, y, z):
    return np.array([x, y, z], float)


def box(x0, x1, y0, y1, z0, z1, zone, zones=None):
    z = zones or {}
    b = [v(x0, y0, z0), v(x1, y0, z0), v(x1, y1, z0), v(x0, y1, z0)]
    t = [v(x0, y0, z1), v(x1, y0, z1), v(x1, y1, z1), v(x0, y1, z1)]
    inside = v((x0 + x1) / 2, (y0 + y1) / 2, (z0 + z1) / 2)
    face(b, z.get("bottom", zone), inside)
    face(t, z.get("top", zone), inside)
    for i, name in enumerate(("aft", "starboard", "front", "port")):
        face([b[i], b[(i + 1) % 4], t[(i + 1) % 4], t[i]], z.get(name, zone), inside)


def prism_z(cx, cy, r, z0, z1, sides, zone, top=True, bottom=False):
    ring = lambda z: [v(cx + r * math.cos(math.pi / sides + 2 * math.pi * i / sides), cy + r * math.sin(math.pi / sides + 2 * math.pi * i / sides), z) for i in range(sides)]
    a, b = ring(z0), ring(z1)
    for i in range(sides):
        j = (i + 1) % sides
        face([a[i], a[j], b[j], b[i]], zone, v(cx, cy, (z0 + z1) / 2))
    if top:
        face(b, zone, v(cx, cy, z0))
    if bottom:
        face(a, zone, v(cx, cy, z1))


def prism_x(cx, cy, cz, r, x0, x1, sides, zone):
    """A short round axle along x (a trunnion), capped."""
    ring = lambda x: [v(x, cy + r * math.cos(2 * math.pi * i / sides), cz + r * math.sin(2 * math.pi * i / sides)) for i in range(sides)]
    a, b = ring(x0), ring(x1)
    mid = v((x0 + x1) / 2, cy, cz)
    for i in range(sides):
        j = (i + 1) % sides
        face([a[i], a[j], b[j], b[i]], zone, mid)
    face(a, zone, mid)
    face(b, zone, mid)


joints = []  # (name, parent, pivot [world])

# The cannons: each barrel hangs from its own yaw joint under the gun mount, its pitch joint at the same point.
barrel_sides = {}
for t in np.where(cannon_tris)[0]:
    side = "l" if P[T[t]].mean(0)[0] < 0 else "r"
    barrel_sides.setdefault(side, []).append(t)
cannon_pivots = {}
for side, tl in barrel_sides.items():
    tl = np.array(tl)
    Q = P[np.unique(T[tl].ravel())]
    lo, hi = Q.min(0), Q.max(0)
    pivot = v((lo[0] + hi[0]) / 2, lo[1] + 3.0, hi[2] + 0.3)
    cannon_pivots[side] = (pivot, tl, lo, hi)
    joints.append((f"cannon_{side}_yaw", "root", pivot))
    joints.append((f"cannon_{side}_pitch", f"cannon_{side}_yaw", pivot))
    # what turns: a swivel collar on the mount's underside
    current = f"cannon_{side}_yaw"
    prism_z(pivot[0], pivot[1], 1.3, pivot[2] - 0.2, BOTTOM_CAP + 0.2 - 0.05, 8, GUNMETAL, top=False, bottom=True)
    # what tilts: a cradle round the barrel's breech and the trunnions it tilts on
    current = f"cannon_{side}_pitch"
    w = (hi[0] - lo[0]) / 2 + 0.25
    box(pivot[0] - w, pivot[0] + w, lo[1] - 0.2, lo[1] + 6.0, hi[2] - 0.2, pivot[2] + 0.1, HULL,
        zones={"starboard": YELLOW, "port": YELLOW})
    prism_x(pivot[0], pivot[1], pivot[2], 0.5, pivot[0] - w - 0.35, pivot[0] + w + 0.35, 8, GUNMETAL)

# The gun mount: a block under the flat bow that the two cannons swivel under, yellow down its sides.
current = "body"
cannon_lo = P[cannon_verts].min(0)
cannon_hi = P[cannon_verts].max(0)
mx = max(abs(cannon_lo[0]), abs(cannon_hi[0])) + 0.8
box(-mx, mx, cannon_lo[1] - 1.0, cannon_lo[1] + 7.0, BOTTOM_CAP - 0.05, BOTTOM_CAP + 0.4,
    HULL, zones={"starboard": YELLOW, "port": YELLOW, "bottom": TRIM})

# Rays against the hull (Moller-Trumbore over every triangle): the turrets' footing, and where their rockets can fly.
HULL_TRIS = P[T[~cannon_tris]]


def ray_hits(origin, direction, tris, far=1e9):
    """The nearest distance along the ray to a triangle of tris (n x 3 x 3), or None."""
    e1, e2 = tris[:, 1] - tris[:, 0], tris[:, 2] - tris[:, 0]
    h = np.cross(direction, e2)
    a = np.einsum("ij,ij->i", e1, h)
    ok = np.abs(a) > 1e-9
    f = np.where(ok, 1.0 / np.where(ok, a, 1.0), 0.0)
    s_ = origin - tris[:, 0]
    u = f * np.einsum("ij,ij->i", s_, h)
    q = np.cross(s_, e1)
    w = f * (q @ direction)
    t = f * np.einsum("ij,ij->i", e2, q)
    hit = ok & (u >= 0) & (w >= 0) & (u + w <= 1) & (t > 1e-4) & (t < far)
    return t[hit].min() if hit.any() else None


def deck_height(x, y, radius):
    """The lowest and highest hull top under a circle, by rays straight down."""
    zs = []
    for rr in (0.0, 0.5 * radius, radius):
        for i in range(12 if rr else 1):
            a = 2 * math.pi * i / 12
            o = v(x + rr * math.cos(a), y + rr * math.sin(a), 30.0)
            d = ray_hits(o, v(0, 0, -1), HULL_TRIS)
            if d is not None:
                zs.append(30.0 - d)
    return min(zs), max(zs)


# Two anti-air turrets out on the bow's wing plates, one each side, after the Rocket Sentry: a fixed base on the hull;
# on the yaw joint the turntable and the yoke; on the pitch joint the two launcher pods, each with a 2 x 2 rack of
# rocket tubes. Out at the edges, each can lean down over its own side to dropships below; what the hull hides from each
# is worked out below (turret arcs) so they never fire through the ship.
TURRETS = [("l", -7.4, 18.0), ("r", 7.4, 18.0)]
S_T = 1.6
muzzles = []
turret_pivots = []
for side, tx, ty in TURRETS:
    current = "body"
    low, DECK_Z = deck_height(tx, ty, 1.7 * S_T)
    prism_z(tx, ty, 1.7 * S_T, low - 0.3, DECK_Z + 0.5 * S_T, 8, GUNMETAL)
    prism_z(tx, ty, 1.85 * S_T, DECK_Z + 0.1 * S_T, DECK_Z + 0.4 * S_T, 8, YELLOW, top=False)
    yaw_pivot = v(tx, ty, DECK_Z + 0.5 * S_T)
    pitch_pivot = v(tx, ty, DECK_Z + 2.1 * S_T)
    turret_pivots.append(pitch_pivot)
    joints.append((f"turret_{side}_yaw", "root", yaw_pivot))
    joints.append((f"turret_{side}_pitch", f"turret_{side}_yaw", pitch_pivot))
    current = f"turret_{side}_yaw"
    prism_z(tx, ty, 1.4 * S_T, DECK_Z + 0.5 * S_T, DECK_Z + 0.9 * S_T, 8, GUNMETAL)                 # turntable
    box(tx - 0.45 * S_T, tx + 0.45 * S_T, ty - 0.8 * S_T, ty + 0.8 * S_T, DECK_Z + 0.9 * S_T, DECK_Z + 2.4 * S_T, GUNMETAL)  # yoke
    current = f"turret_{side}_pitch"
    prism_x(tx, ty, DECK_Z + 2.1 * S_T, 0.35 * S_T, tx - 0.6 * S_T, tx + 0.6 * S_T, 8, GUNMETAL)       # the tilt axle
    for pod in (-1, 1):
        px = tx + pod * 1.15 * S_T
        box(px - 0.6 * S_T, px + 0.6 * S_T, ty - 1.4 * S_T, ty + 1.4 * S_T, DECK_Z + 1.4 * S_T, DECK_Z + 2.8 * S_T, HULL,
            zones={"top": STEEL, "front": TRIM})
        box(px - 0.62 * S_T, px + 0.62 * S_T, ty - 0.6 * S_T, ty - 0.3 * S_T, DECK_Z + 1.38 * S_T, DECK_Z + 2.82 * S_T, YELLOW)
        for dx in (-0.27, 0.27):
            for dz in (1.78, 2.42):
                box(px + (dx - 0.2) * S_T, px + (dx + 0.2) * S_T, ty + 1.4 * S_T, ty + 1.55 * S_T,
                    DECK_Z + (dz - 0.2) * S_T, DECK_Z + (dz + 0.2) * S_T, NOZZLE)
        muzzles.append(v(px, ty + 1.6 * S_T, DECK_Z + 2.1 * S_T) - pitch_pivot)

print("joints (name, world pivot):")
for name, parent, pivot in joints:
    print(f"  {name:16s} {pivot[0]:7.2f} {pivot[1]:7.2f} {pivot[2]:7.2f}")
print("rocket racks, relative to each turret's pitch joint:", ", ".join("{%.2ff, %.2ff, %.2ff}" % tuple(m) for m in muzzles[:2]))

# --- Turret arcs: for each turret and each 5 degree step of its turn, the lowest tilt at which rockets from both racks
# clear the ship (the hull, the gun mount and the cannons at rest), with a 3 degree margin. 9 means no tilt clears there.
# Written to src/turret_arcs.h with the turrets' joints and racks, for the C code.
ARC_BINS = 72
occluders = [HULL_TRIS]
for name in ("body",) + tuple(n for n in parts if n.startswith("cannon_")):
    for pts, _ in parts.get(name, []):
        for k in range(1, len(pts) - 1):
            occluders.append(np.array([[pts[0], pts[k], pts[k + 1]]]))
OCC = np.concatenate(occluders)


def rotate(local, yaw, pitch):
    cp, sp, cy, sy = math.cos(pitch), math.sin(pitch), math.cos(yaw), math.sin(yaw)
    x, y, z = local[0], local[1] * cp - local[2] * sp, local[1] * sp + local[2] * cp
    return v(x * cy - y * sy, x * sy + y * cy, z)


def clear(pivot, yaw, pitch):
    d = rotate(v(0, 1, 0), yaw, pitch)
    return all(ray_hits(pivot + rotate(m, yaw, pitch), d, OCC, 400.0) is None for m in muzzles[:2])


arc_rows = []
for pivot in turret_pivots:
    row = []
    for b in range(ARC_BINS):
        lowest = -9.0
        for yaw in (-math.pi + 2 * math.pi * (b + f) / ARC_BINS for f in (0.0, 0.5, 1.0)):
            p_ok = None
            for deg in range(80, -71, -1):          # from high to low: the lowest tilt with every tilt above it clear
                if not clear(pivot, yaw, math.radians(deg)):
                    break
                p_ok = deg
            lowest = max(lowest, 9.0 if p_ok is None else math.radians(p_ok + 3))
        row.append(lowest)
    arc_rows.append(row)
    print("turret arc: lowest clear tilt by turn (deg), every 30 deg from behind:",
          " ".join("%+.0f" % (math.degrees(row[b]) if row[b] < 9 else 99) for b in range(0, ARC_BINS, 6)))
hdr = ["/* Generated by tools/make_charon.py: do not edit. The frigate's anti-air turrets, in metres from its origin (game",
       " * axes, +y forward), and their arcs: for each 5 degree step of turn (bin 0 from -180 degrees, + to port), the",
       " * lowest tilt in radians at which rockets clear the ship; 9 where none does. */",
       "#define TURRET_ARC_BINS %d" % ARC_BINS,
       "static const float TURRET_AT[2][3] = {%s};" % ", ".join("{%.2ff, %.2ff, %.2ff}" % tuple(pv) for pv in turret_pivots),
       "static const float TURRET_RACKS[2][3] = {%s};" % ", ".join("{%.2ff, %.2ff, %.2ff}" % tuple(m) for m in muzzles[:2]),
       "static const float TURRET_ARC[2][TURRET_ARC_BINS] = {"]
for row in arc_rows:
    hdr.append("    {" + ", ".join("%.3ff" % a for a in row) + "},")
hdr.append("};")
# The hull as columns 1 m square, seen from above: for each, the lowest and highest point of the ship over it (from
# vertical rays, 16 to a column), grown by a column all round and by 1 m up and down, in half metres; 127 / -128 where
# the column is empty. The guided rockets never steer into it, nor at all while over it (they fly straight off the deck).
GX0, GY0 = math.floor(OCC[:, :, 0].min()) - 2, math.floor(OCC[:, :, 1].min()) - 2
GNX, GNY = int(math.ceil(OCC[:, :, 0].max())) + 2 - GX0, int(math.ceil(OCC[:, :, 1].max())) + 2 - GY0
ga, gb, gc = OCC[:, 0], OCC[:, 1], OCC[:, 2]
den = (gb[:, 1] - gc[:, 1]) * (ga[:, 0] - gc[:, 0]) + (gc[:, 0] - gb[:, 0]) * (ga[:, 1] - gc[:, 1])
gok = np.abs(den) > 1e-9
den = np.where(gok, den, 1.0)
col_lo, col_hi = np.full((GNY, GNX), 99.0), np.full((GNY, GNX), -99.0)
tri_x0, tri_x1, tri_y0, tri_y1 = OCC[:, :, 0].min(1), OCC[:, :, 0].max(1), OCC[:, :, 1].min(1), OCC[:, :, 1].max(1)
for j in range(GNY):
    for i in range(GNX):
        x0, y0 = GX0 + i, GY0 + j
        near = gok & (tri_x1 >= x0) & (tri_x0 <= x0 + 1) & (tri_y1 >= y0) & (tri_y0 <= y0 + 1)
        if not near.any():
            continue
        A, B, C, D = ga[near], gb[near], gc[near], den[near]
        for u in (0.125, 0.375, 0.625, 0.875):
            for w in (0.125, 0.375, 0.625, 0.875):
                px, py = x0 + u, y0 + w
                l1 = ((B[:, 1] - C[:, 1]) * (px - C[:, 0]) + (C[:, 0] - B[:, 0]) * (py - C[:, 1])) / D
                l2 = ((C[:, 1] - A[:, 1]) * (px - C[:, 0]) + (A[:, 0] - C[:, 0]) * (py - C[:, 1])) / D
                l3 = 1 - l1 - l2
                m = (l1 >= 0) & (l2 >= 0) & (l3 >= 0)
                if m.any():
                    z = l1[m] * A[m, 2] + l2[m] * B[m, 2] + l3[m] * C[m, 2]
                    col_lo[j, i], col_hi[j, i] = min(col_lo[j, i], z.min()), max(col_hi[j, i], z.max())
grown_lo, grown_hi = col_lo.copy(), col_hi.copy()
for dj in (-1, 0, 1):
    for di in (-1, 0, 1):
        sh_lo, sh_hi = np.full_like(col_lo, 99.0), np.full_like(col_hi, -99.0)
        sh_lo[max(dj, 0):GNY + min(dj, 0), max(di, 0):GNX + min(di, 0)] = col_lo[max(-dj, 0):GNY - max(dj, 0), max(-di, 0):GNX - max(di, 0)]
        sh_hi[max(dj, 0):GNY + min(dj, 0), max(di, 0):GNX + min(di, 0)] = col_hi[max(-dj, 0):GNY - max(dj, 0), max(-di, 0):GNX - max(di, 0)]
        grown_lo, grown_hi = np.minimum(grown_lo, sh_lo), np.maximum(grown_hi, sh_hi)
solid = grown_lo < 90
print("hull grid: %d x %d columns, %d with the ship in them" % (GNX, GNY, solid.sum()))
q_lo = np.where(solid, np.floor((grown_lo - 1.0) * 2), 127).astype(int)
q_hi = np.where(solid, np.ceil((grown_hi + 1.0) * 2), -128).astype(int)
hdr += ["#define HULL_GRID_X0 %d" % GX0, "#define HULL_GRID_Y0 %d" % GY0, "#define HULL_GRID_NX %d" % GNX,
        "#define HULL_GRID_NY %d" % GNY,
        "/* [0]: the bottom of each column, [1] its top, in half metres; rows run forwards from HULL_GRID_Y0 */",
        "static const signed char HULL_GRID[2][HULL_GRID_NY][HULL_GRID_NX] = {"]
for q in (q_lo, q_hi):
    hdr.append("    {")
    for row in q:
        hdr.append("        {" + ",".join(str(int(x)) for x in row) + "},")
    hdr.append("    },")
hdr.append("};")
(HERE / "src" / "turret_arcs.h").write_text("\n".join(hdr) + "\n")
print("wrote src/turret_arcs.h")
for side, (pivot, tl, lo, hi) in cannon_pivots.items():
    print(f"cannon {side} muzzle, relative to its pitch joint: {{{(lo[0]+hi[0])/2-pivot[0]:.2f}f, {hi[1]-pivot[1]:.2f}f, {(lo[2]+hi[2])/2-pivot[2]:.2f}f}}")


# --- Build each node's mesh ---------------------------------------------------------------------------------------------
def build(name, origin):
    """The node's triangles relative to its joint: the Charon's (the hull, or a barrel) and our own parts."""
    Ps, Ns, UVs, Ts = [], [], [], []
    count = 0
    if name == "body":
        keep = ~cannon_tris
    elif name.startswith("cannon_") and name.endswith("_pitch"):
        keep = np.zeros(len(T), bool)
        keep[cannon_pivots[name.split("_")[1]][1]] = True
    else:
        keep = np.zeros(len(T), bool)
    if keep.any():
        verts, local = np.unique(T[keep].ravel(), return_inverse=True)
        Ps.append(P[verts] - origin)
        Ns.append(N[verts])
        UVs.append(UV[verts])
        Ts.append(local.reshape(-1, 3))
        count = len(verts)
    for points, zone in parts.get(name, []):
        n = np.cross(points[1] - points[0], points[2] - points[0])
        n /= np.linalg.norm(n)
        k = len(points)
        Ps.append(np.array(points) - origin)
        Ns.append(np.tile(n, (k, 1)))
        UVs.append(np.tile(swatch_uv(zone), (k, 1)))
        Ts.append(np.array([[count, count + i, count + i + 1] for i in range(1, k - 1)]))
        count += k
    return np.concatenate(Ps), np.concatenate(Ns), np.concatenate(UVs), np.concatenate(Ts)


def gl(a):
    """game (x, y, z) as glTF (x, z, -y), as Blender would"""
    return np.stack([a[:, 0], a[:, 2], -a[:, 1]], 1).astype(np.float32)


nodes = [{"name": "root", "children": []}]
meshes, accessors, views = [], [], []
binary = b""


def add_view(data, target):
    global binary
    views.append({"buffer": 0, "byteOffset": len(binary), "byteLength": len(data), "target": target})
    binary += data + b"\0" * (-len(data) % 4)
    return len(views) - 1


def add_mesh(name, origin):
    Pm, Nm, UVm, Tm = build(name, origin)
    pos, nrm = gl(Pm), gl(Nm)
    a0 = len(accessors)
    accessors.append({"bufferView": add_view(pos.tobytes(), 34962), "componentType": 5126, "count": len(pos), "type": "VEC3",
                      "min": pos.min(0).tolist(), "max": pos.max(0).tolist()})
    accessors.append({"bufferView": add_view(nrm.tobytes(), 34962), "componentType": 5126, "count": len(nrm), "type": "VEC3"})
    accessors.append({"bufferView": add_view(UVm.astype(np.float32).tobytes(), 34962), "componentType": 5126, "count": len(UVm), "type": "VEC2"})
    idx = Tm.astype(np.uint32).ravel()
    accessors.append({"bufferView": add_view(idx.tobytes(), 34963), "componentType": 5125, "count": len(idx), "type": "SCALAR"})
    meshes.append({"name": name, "primitives": [{"attributes": {"POSITION": a0, "NORMAL": a0 + 1, "TEXCOORD_0": a0 + 2},
                                                  "indices": a0 + 3, "material": 0, "mode": 4}]})
    return len(meshes) - 1, len(Tm)


# body: the hull, on its own node under the root
nodes.append({"name": "body", "mesh": add_mesh("body", v(0, 0, 0))[0]})
nodes[0]["children"].append(1)
index_of = {"root": 0}
world_of = {"root": v(0, 0, 0)}
total = 0
for name, parent, pivot in joints:
    nodes.append({"name": name, "translation": gl((pivot - world_of[parent])[None])[0].tolist(), "children": []})
    i = len(nodes) - 1
    nodes[index_of[parent]]["children"].append(i)
    index_of[name], world_of[name] = i, pivot
    if parts.get(name) or (name.startswith("cannon_") and name.endswith("_pitch")):
        m, n = add_mesh(name, pivot)
        nodes.append({"name": name + "_mesh", "mesh": m})   # the mesh rides on its joint, as the game's own weapons do
        nodes[i]["children"].append(len(nodes) - 1)
for n in nodes:
    if not n.get("children"):
        n.pop("children", None)
out = {
    "asset": {"version": "2.0", "generator": "make_charon.py (Project Charon: Heavy Frigate by Kado3D, modified)"},
    "scene": 0, "scenes": [{"nodes": [0]}],
    "nodes": nodes, "materials": [{"name": "Hull"}], "meshes": meshes,
    "buffers": [{"byteLength": len(binary)}], "bufferViews": views, "accessors": accessors,
}
text = json.dumps(out, separators=(",", ":")).encode()
text += b" " * (-len(text) % 4)
glb = struct.pack("<III", 0x46546C67, 2, 12 + 8 + len(text) + 8 + len(binary))
glb += struct.pack("<II", len(text), 0x4E4F534A) + text + struct.pack("<II", len(binary), 0x004E4942) + binary
(HERE / "models").mkdir(exist_ok=True)
(HERE / "models" / "frigate.glb").write_bytes(glb)
print(f"frigate: {len(nodes)} nodes, {len(meshes)} meshes")

# --- Engine glow: a glowing disc set into each engine's end, no plume ------------------------------------------------------------------
# Where the model's flames started is where its nozzles are; group the flames' front vertices by side.
mouth = flame[:, 1].max()
near = flame[flame[:, 1] > mouth - 1.5]
order = np.argsort(near[:, 0])
groups, cur = [], [near[order[0]]]
for q in near[order[1:]]:
    if q[0] - cur[-1][0] > 1.5:
        groups.append(np.array(cur))
        cur = []
    cur.append(q)
groups.append(np.array(cur))
engines = [(g.mean(0)[0], g.mean(0)[2]) for g in groups]
GLOW_RADIUS = 2.9          # the engines' inner walls are about 2.95 m from their axes
GLOW_INSET = 0.1           # the glow lies this far behind the engine's end cap, following it
# Each engine ends in a shallow cap inside its wall. Going out from the axis, the cap falls back 0.9 m to a ridge 2.2 m
# out, then rises to meet the wall; a plate 1.4 m across lies over its middle, so the glow's middle stays behind that. The glow follows
# that cap just behind it, so it sits in the engine rather than floating behind it (4 small studs on the cap poke through).
hull_P = P[np.unique(T[~cannon_tris].ravel())]
def cap_end(ex, ez):
    d = np.hypot(hull_P[:, 0] - ex, hull_P[:, 2] - ez)
    near = hull_P[(d < 0.3) & (hull_P[:, 1] < -30)]
    ridge = hull_P[(d > 2.1) & (d < 2.3) & (hull_P[:, 1] < -30) & (hull_P[:, 1] > -33)]
    plate = hull_P[(d > 1.3) & (d < 1.55) & (hull_P[:, 1] < -31.9) & (hull_P[:, 1] > -32.3)]
    tip, low = near[:, 1].max(), ridge[:, 1].min()
    cone = tip + (low - tip) * 1.45 / 2.2        # the cap's cone where the plate ends: the glow's middle stays behind both
    return min(cone, plate[:, 1].min() if len(plate) else 0.0), low
CAP_WALL = -31.80          # where the cap meets the wall (the section's corner)
def cap_y(r, centre, ridge):
    if r <= 1.45:
        return centre
    if r <= 2.2:
        return centre + (ridge - centre) * (r - 1.45) / 0.75
    return ridge + (CAP_WALL - ridge) * min(1.0, (r - 2.2) / 0.8)
caps = [cap_end(ex, ez) for ex, ez in engines]
GLOW_AT = min(ridge for centre, ridge in caps) - GLOW_INSET
RINGS, SIDES = 11, 48
lines = [f"# The frigate's engine glow: a glowing disc set into each engine's end cap, its ridge at y = {GLOW_AT:.2f} m (tools/make_charon.py).",
         "# Its UVs are the disc's own face, 0..1 across it, for shaders/warp_engine_glow.hlsl."]
vts, faces_obj = [], []
vc = 0
for (ex, ez), (centre, ridge) in zip(engines, caps):
    first = vc + 1
    for k in range(RINGS + 1):
        rr = k / RINGS
        for i in range(SIDES if k else 1):
            a = 2 * math.pi * i / SIDES
            x, z = ex + GLOW_RADIUS * rr * math.cos(a), ez + GLOW_RADIUS * rr * math.sin(a)
            y = cap_y(GLOW_RADIUS * rr, centre, ridge) - GLOW_INSET
            lines.append("v %.4f %.4f %.4f" % (x, z, -y))
            vts.append("vt %.5f %.5f" % (0.5 + 0.5 * rr * math.cos(a), 0.5 + 0.5 * rr * math.sin(a)))
            vc += 1
    ring = lambda k, i: first if k == 0 else first + 1 + (k - 1) * SIDES + (i % SIDES)
    for k in range(RINGS):
        for i in range(SIDES):
            if k == 0:
                tri = [(ring(0, 0), ring(1, i), ring(1, i + 1))]
            else:
                tri = [(ring(k, i), ring(k + 1, i), ring(k + 1, i + 1)), (ring(k, i), ring(k + 1, i + 1), ring(k, i + 1))]
            faces_obj += tri
# Every face looks aft (OBJ +z is the game's -y).
vs = [None] + [np.array([float(t) for t in l.split()[1:]]) for l in lines if l.startswith("v ")]
out_f = []
for f in faces_obj:
    a, b, c = (vs[i] for i in f)
    if np.cross(b - a, c - a)[2] < 0:
        f = f[::-1]
    out_f.append("f " + " ".join(f"{i}/{i}" for i in f))
(HERE / "models" / "engine_glow.obj").write_text("\n".join(lines + vts + out_f) + "\n")
print(f"engines: {len(engines)} glowing discs set into their caps: " + ", ".join(f"x {x:.1f} z {z:.1f} centre y {c - GLOW_INSET:.2f} ridge y {r - GLOW_INSET:.2f}" for (x, z), (c, r) in zip(engines, caps)))
print("wrote models/frigate.glb, models/engine_glow.obj and textures/frigate_*.png")
