"""Jointed mannequins for a 3D scene of Platemaker, to draw over: a woman, a man, a teenage girl and boy, a child, in any pose, with an artist's construction lines.
For an AI assistant: import it beside scene_example, in Blender's Python too. As many people as you want, each a name of their own.

    from scene_example import *
    from mannequin import *
    figure("Mara@sits", POSES["sits"], (1.7, 1.2), 0)                               # the floor under the hips, the way they face
    figure("Mara@waves", POSES["stands"] | {"upper arm r": {"side": 100}, "forearm r": {"bend": 70}} | grip("flat", "r"), (3.2, 1.2), -90)
    figure("Tom@pours", POSES["stands"], (1.6, 1.8), 180, body="man", contact={"hand l": around((1.6, 1.5, 1.09), .076)})
    save("kitchen.glb")

Metres, z up; a way to face is a camera's yaw: 0 along y, 90 along x. A pose is angles in degrees, {joint: {angle: value}}; what is left out is 0, and
all at 0 is standing straight, the arms down. A joint without its side, "thigh", is both. Left is the figure's own. Every body has the same joints, limits and grips. The joints and what a larger value does:

    pelvis              the whole body: bend, side, twist, all round. bend -90 lies on the back, 90 on the face
    belly, chest, neck, head    bend ahead, side to their left, twist to their left. Share a deep bend among them
    shoulder            raise, forward. The arm goes along
    upper arm           bend ahead and up, side away from the body, twist outward. Straight up: bend 170
    forearm             bend, twist: 0 the palm faces the thigh, 90 ahead, -80 behind
    hand                bend to the palm, side to the thumb
    thigh, shin         bend: the thigh ahead, the knee behind; the thigh also side, away from the other, and twist outward
    foot, toes          bend: the foot points its toes, the toes lift. A flat sole: foot = thigh - shin, with the pelvis upright
    fingers             by grip(name): relaxed (what they do when nothing is said), flat, fist, points, holds, grips

mannequin-woman.json has the limits. python mannequin.py <folder>/poses.glb writes every pose there is, a version each."""
import functools, json, math, pathlib, sys
from scene_example import add, cross, extras, piece, read_glb, save, sub, unit

__all__ = ["figure", "POSES", "grip", "around", "against", "kept", "BODIES"]
HERE = pathlib.Path(__file__).resolve().parent
BODIES = ("woman", "man", "teen girl", "teen boy", "child")
HANDS_UNDER = .03         # metres a hanging hand may be under the floor before it is an error

def plus(*v): return tuple(map(sum, zip(*v)))
def by(v, k): return tuple(c * k for c in v)
def dot(a, b): return sum(x * y for x, y in zip(a, b))
def times(a, b):
    (ax, ay, az, aw), (bx, by_, bz, bw) = a, b
    return aw*bx + ax*bw + ay*bz - az*by_, aw*by_ - ax*bz + ay*bw + az*bx, aw*bz + ax*by_ - ay*bx + az*bw, aw*bw - ax*bx - ay*by_ - az*bz
def rotate(q, v):
    x, y, z, w = q; a, b, c = 2*(y*v[2] - z*v[1]), 2*(z*v[0] - x*v[2]), 2*(x*v[1] - y*v[0])
    return v[0] + w*a + y*c - z*b, v[1] + w*b + z*a - x*c, v[2] + w*c + x*b - y*a
def turn(axis, degrees): h = math.radians(degrees) / 2; return (*by(axis, math.sin(h)), math.cos(h))
STILL = (0, 0, 0, 1)

# Inside, all is in the model's own axes: x to their left, y up, z ahead, the soles at y 0. Only figure() knows of the scene.

@functools.lru_cache(None)
def model(body):
    """What wear() puts on: the measures of a body, where each part's joint is from its parent's, and the part's pieces, triangles of three (corner, normal)."""
    if body not in BODIES: raise ValueError(f"no body {body!r}, but {', '.join(BODIES)}")
    file = HERE / f"mannequin-{body.replace(' ', '-')}"
    told, (g, values) = json.loads(file.with_suffix(".json").read_text(encoding="utf-8")), read_glb(file.with_suffix(".glb"))
    def triangles(p): c = list(zip(*(values(p["attributes"][k], {5126: "3f"}) for k in ("POSITION", "NORMAL")))); return list(zip(c[0::3], c[1::3], c[2::3]))
    parts = {n["name"]: n for n in g["nodes"] if n["name"] in told["joints"]}
    pieces = {k: [triangles(p) for p in g["meshes"][n["mesh"]]["primitives"]] for k, n in parts.items()}
    return told, {k: n["translation"] for k, n in parts.items()}, pieces, {part: list({p for t in (t for p in ps for t in p) for p, _ in t}) for part, ps in pieces.items()}

def wear(body):
    """All below works on one body at a time: this one, from now on."""
    global BODY, HEIGHT, JOINTS, GRIPS, OFFSET, PIECES, CORNERS, PALM, WRIST, FORE, CLOSES, SPREADS, INWARD, THUMBWARD
    told, OFFSET, PIECES, CORNERS = model(body)
    BODY, HEIGHT, JOINTS, GRIPS = body, told["height"], told["joints"], told["grips"]
    hand = math.hypot(*OFFSET["middle 1 l"])
    PALM, WRIST = .778 * hand, .243 * hand                                   # from the wrist to the middle of the palm, and to where the palm begins
    FORE = unit(OFFSET["hand l"])                                            # of the left hand: to the fingers,
    CLOSES, SPREADS = (a["axis"] for a in JOINTS["hand l"]["angles"])
    INWARD, THUMBWARD = cross(CLOSES, FORE), by(CLOSES, -1)                  # out of the palm, and from the little finger to the thumb
wear("woman")

def both(angles):
    """Every joint with its side, each angle known and within its limits, or a ValueError that says what is allowed."""
    out = {}
    for part in sorted(angles, key=lambda p: p[-2:] in (" l", " r")):       # what is said of one side goes before what is said of both
        sides = [part] if part in JOINTS else [part + s for s in (" l", " r") if part + s in JOINTS]
        if not sides: raise ValueError(f"no joint {part!r}, but {', '.join(dict.fromkeys(p.removesuffix(' l') for p in JOINTS if p[-2:] != ' r'))}")
        for side in sides:
            known = {a["name"]: a for a in JOINTS[side]["angles"]}
            for name, value in angles[part].items():
                if name not in known: raise ValueError(f"{part} has no {name!r}, but {', '.join(known) or 'nothing'}")
                if not known[name]["from"] <= value <= known[name]["to"]: raise ValueError(f"{part}: {name} {value} is beyond {known[name]['from']} to {known[name]['to']}")
            out[side] = out.get(side, {}) | angles[part]
    return out

def grip(name, *sides):
    """The fingers' angles of a ready grip, of "l", "r" or, when nothing is said, both: POSES["stands"] | grip("fist", "r")"""
    if name not in GRIPS: raise ValueError(f"no grip {name!r}, but {', '.join(GRIPS)}")
    return {f"{part} {s}": dict(a) for s in sides or "lr" for part, a in GRIPS[name]["angles"].items()}

# Poses to begin with: POSES["sits"] | {"head": {"twist": 30}}
POSES = {
    "stands": {"belly": {"bend": 1}, "chest": {"twist": 3}, "head": {"twist": -6}, "upper arm": {"side": 3}, "forearm": {"bend": 14}, "thigh": {"side": 3}, "foot": {"side": 3},
               "thigh l": {"side": 5, "bend": 6, "twist": 8}, "shin l": {"bend": 8}, "foot l": {"bend": -2, "side": 5}},
    "hand on hip": {"pelvis": {"side": 7}, "belly": {"side": -8}, "chest": {"side": -10, "twist": 6}, "neck": {"side": 6}, "head": {"side": 5, "twist": -12},
                    "thigh l": {"side": 13, "bend": 16, "twist": 12}, "thigh r": {"side": -6}, "foot r": {"side": -1}, "shin l": {"bend": 23.5}, "foot l": {"bend": -7, "side": -2},
                    "upper arm r": {"side": 32, "bend": -18, "twist": -20}, "forearm r": {"bend": 88}, "hand r": {"bend": 25}, "upper arm l": {"side": -4}, "forearm l": {"bend": 15}},
    "arms crossed": {"chest": {"bend": -3}, "head": {"side": 4}, "thigh": {"side": 4}, "foot": {"side": 4}, "shoulder": {"forward": 14},
                     "upper arm l": {"bend": 29, "side": -15, "twist": -64}, "forearm l": {"bend": 91, "twist": -11}, "hand l": {"bend": -2, "side": 4},
                     "upper arm r": {"bend": 29, "twist": -62}, "forearm r": {"bend": 97, "twist": 3}, "hand r": {"bend": 12, "side": 3}},
    "walks": {"belly": {"bend": 4}, "chest": {"twist": -12}, "head": {"twist": 8}, "thigh l": {"bend": 30}, "shin l": {"bend": 8}, "foot l": {"bend": -10}, "thigh r": {"bend": -18}, "shin r": {"bend": 28},
              "foot r": {"bend": 12}, "toes r": {"bend": 30}, "upper arm l": {"bend": -28}, "forearm l": {"bend": 22}, "upper arm r": {"bend": 28}, "forearm r": {"bend": 38}},
    "reaches up": {"belly": {"bend": -8, "side": -6}, "chest": {"bend": -10, "side": -10}, "neck": {"bend": -12}, "head": {"bend": -14, "twist": 15}, "shoulder l": {"raise": 14},
                   "upper arm l": {"bend": 158, "side": 10}, "forearm l": {"bend": 8}, "thigh r": {"bend": -10}, "shin r": {"bend": 18}, "foot": {"bend": 25}, "toes l": {"bend": 25},
                   "upper arm r": {"side": 18}, "forearm r": {"bend": 20}},
    "punches": {"belly": {"bend": 6, "twist": 6}, "chest": {"twist": 26, "bend": 6}, "head": {"twist": -28}, "shoulder r": {"forward": 18}, "upper arm r": {"bend": 86, "side": 12},
                "forearm r": {"bend": 4, "twist": -70}, "upper arm l": {"bend": 25, "side": 14}, "forearm l": {"bend": 128}, "thigh l": {"bend": 38, "side": 8}, "shin l": {"bend": 48},
                "foot l": {"bend": -10, "side": -6}, "thigh r": {"bend": -22, "side": 10}, "shin r": {"bend": 25}, "foot r": {"bend": -5, "side": -8}, "toes r": {"bend": 20}} | grip("fist"),
    "sits": {"belly": {"bend": 4}, "chest": {"bend": 4}, "thigh": {"bend": 88, "side": 6}, "shin": {"bend": 88}, "foot": {"side": 6}, "shoulder": {"raise": 3, "forward": -3},
             "upper arm": {"bend": 12.5, "side": 16.5, "twist": -39}, "forearm": {"bend": 67.5, "twist": -64.5}, "hand": {"bend": -29, "side": 17}} | grip("flat"),
    "sits, thinking": {"belly": {"bend": 18}, "chest": {"bend": 16}, "neck": {"bend": 10}, "head": {"bend": 5, "twist": 12}, "thigh l": {"bend": 84, "side": 10}, "shin l": {"bend": 84}, "foot l": {"side": 2},
                       "thigh r": {"bend": 84, "side": 14}, "shin r": {"bend": 70}, "upper arm r": {"bend": 48, "side": -8}, "forearm r": {"bend": 128}, "hand r": {"bend": -20},
                       "upper arm l": {"bend": 32, "side": -4, "twist": -40}, "forearm l": {"bend": 72}},
    "sits on the floor": {"pelvis": {"bend": -26}, "belly": {"bend": 26}, "chest": {"bend": 24}, "neck": {"bend": 6}, "thigh": {"bend": 120, "side": 8}, "shin": {"bend": 118}, "foot": {"bend": 28, "side": 8},
                          "upper arm": {"bend": 62, "side": 8, "twist": -30}, "forearm": {"bend": 42}},
    "kneels": {"belly": {"bend": 24}, "chest": {"bend": 24}, "neck": {"bend": 20}, "head": {"bend": 15}, "thigh": {"bend": 52, "side": 6}, "shin": {"bend": 143}, "foot": {"bend": 43},
               "upper arm": {"bend": 30}, "forearm": {"bend": 25}},
    "lies": {"pelvis": {"bend": -90}, "head": {"twist": 10}, "shoulder": {"raise": 5, "forward": 15}, "upper arm": {"bend": -21, "side": 8.5, "twist": -40.5}, "forearm": {"bend": 11, "twist": -39},
             "hand": {"bend": -7, "side": -3}, "thigh": {"side": 5}, "foot": {"bend": 25}} | grip("flat"),
}

def turned(part, angles):
    q, given = STILL, angles.get(part, {})
    for a in JOINTS[part]["angles"]:
        if given.get(a["name"]): q = times(q, turn(a["axis"], given[a["name"]]))      # the first is applied last
    return q

def frames(angles):
    """How each part is turned and where its joint is."""
    out = {}
    for part, joint in JOINTS.items():
        q, o = out.get(joint["parent"], (STILL, (0, 0, 0)))
        out[part] = times(q, turned(part, angles)), plus(o, rotate(q, OFFSET[part]))
    return out

def follow(part, angles):
    """A buttock goes with its thigh as they sit down: not at all up to one angle, wholly at another."""
    if not (f := JOINTS[part].get("follows")): return STILL, (1, 1, 1)
    t = min(max((angles.get(f["joint"], {}).get(f["angle"], 0) - f["from"]) / (f["to"] - f["from"]), 0), 1); t = t * t * (3 - 2 * t)
    return turn(f["axis"], f["turn"] * t), tuple(1 + (c - 1) * t for c in f["scale"])

# --- What a hand or a foot touches ---

def around(middle, radius, axis=(0, 0, 1)):
    """A hand round a jar, a glass, a rail. middle: a point on the thing's own axis, at the height the hand is to be; axis: the way the thumb is on it.
    Two hands on one thing take hold at different heights, or their fingers lie in each other."""
    return {"around": list(middle), "radius": radius, "axis": list(axis)}

def against(point, into):
    """A flat hand on a table, into=(0, 0, -1), or on a wall; a sole on a step. into: the way it presses."""
    return {"against": list(point), "into": list(into)}

LIMBS = {"hand": (("shoulder", "raise"), ("shoulder", "forward"), ("upper arm", "bend"), ("upper arm", "side"), ("upper arm", "twist"), ("forearm", "bend"), ("forearm", "twist"), ("hand", "bend"), ("hand", "side")),
         "foot": (("thigh", "bend"), ("thigh", "side"), ("thigh", "twist"), ("shin", "bend"), ("foot", "bend"), ("foot", "side"), ("foot", "twist"))}
WAYS = 24                       # it may take hold from so many sides; the one that bends the limb least is taken
MISS, ASLANT = .003, 6          # metres and degrees it may be off and still touch
FACING, HOME = .12, .00025      # what a turn counts beside a metre; how strongly the limb stays near the pose it had, for a degree
SHRUG = 10                      # so much more strongly a shoulder stays down: it rises when the arm alone does not reach
FINGERS = ("index", "middle", "ring", "little")

def in_hand(part, angles):
    """The corners of a part of the left hand, ahead and out of the palm."""
    chain, points = [], CORNERS[part]
    while part != "hand l": chain.append((turned(part, angles), OFFSET[part])); part = JOINTS[part]["parent"]
    for q, o in chain: points = [plus(o, rotate(q, p)) for p in points]
    return [(dot(p, FORE), dot(p, INWARD)) for p in points]

def lies_on(radius):
    """How far from the wrist, out of the palm, the middle of a cylinder is that lies against it."""
    palm = [p for p in in_hand("hand l", {}) if p[0] > WRIST]
    return max(i + math.sqrt(radius**2 - (f - PALM)**2) for f, i in palm if abs(f - PALM) < radius)

@functools.lru_cache(None)
def wrapped(body, radius):      # body: the one worn, for the cache alone
    """The left fingers' angles round a cylinder: a finger's three joints close together, and each stops where it touches."""
    out, angles, step, rate = lies_on(radius), {}, .5, (1, .9, .6)
    def gap(part, angles): return min(math.hypot(f - PALM, i - out) for f, i in in_hand(part, angles)) - radius
    for d in FINGERS:
        parts, free, bends = [f"{d} {k} l" for k in (1, 2, 3)], 0, [0.0] * 3
        while free < 3:
            before = list(bends)
            for k in range(free, 3): bends[k] = min(bends[k] + step * rate[k], JOINTS[parts[k]]["angles"][0]["to"])
            angles |= {p: {"bend": b} for p, b in zip(parts, bends)}
            if touching := [k for k in range(free, 3) if gap(parts[k], angles) <= 0]:
                bends = [before[k] if k <= touching[-1] else b for k, b in enumerate(bends)]; free = touching[-1] + 1
                angles |= {p: {"bend": b} for p, b in zip(parts, bends)}
            elif bends == before: break
    best, inside = None, -.001             # the thumb goes the other way round: as far across as it must to clear the cylinder, then it closes on it
    for across in range(-15, 66, 5):
        for bend in range(-20, 41, 5):
            a = {"thumb 1 l": {"across": across, "bend": bend}}; first = gap("thumb 1 l", a)
            if first < inside: continue
            for last in range(-10, 76, 5):
                a["thumb 2 l"] = {"bend": last}; second = gap("thumb 2 l", a)
                if second < inside: break
                if best is None or abs(second) + abs(first) / 2 < best[0]: best = abs(second) + abs(first) / 2, dict(a)
    return angles | (best[1] if best else {})

def solve(rows, right):
    n = len(right); m = [row[:] + [v] for row, v in zip(rows, right)]
    for i in range(n):
        k = max(range(i, n), key=lambda r: abs(m[r][i])); m[i], m[k] = m[k], m[i]
        for r in range(i + 1, n): f = m[r][i] / m[i][i]; m[r] = [x - f * y for x, y in zip(m[r], m[i])]
    out = [0] * n
    for i in reversed(range(n)): out[i] = (m[i][n] - sum(m[i][k] * out[k] for k in range(i + 1, n))) / m[i][i]
    return out

def touching(limb, radius=None):
    """What of a limb touches, in its own axes, and two ways it has: a hand's to the thumb and out of the palm, a foot's to the toes and out of the sole."""
    if limb[:4] == "foot":
        x, y, z = zip(*CORNERS[limb]); return ((min(x) + max(x)) / 2, min(y), (min(z) + max(z)) / 2), (0, 0, 1), (0, -1, 0)
    deep = lies_on(radius) if radius else max(i for part in ["hand l"] + [f"{d} {k} l" for d in FINGERS for k in (1, 2, 3)] for f, i in in_hand(part, {}) if f > WRIST)
    mine = plus(by(FORE, PALM), by(INWARD, deep)), THUMBWARD, INWARD
    return mine if limb[-1] == "l" else tuple((-v[0], *v[1:]) for v in mine)

def reach(angles, limb, touch):
    """The angles with which a limb touches, or a ValueError that tells by how much it does not. touch has the model's axes and size."""
    kind, side = limb.split(); wide = touch.get("radius"); held, first, second = touching(limb, wide)
    given = LIMBS[kind]; chain = list(dict.fromkeys(f"{p} {side}" for p, _ in given)); start = frames(angles)[JOINTS[chain[0]]["parent"]]
    limits = [next((a["from"], a["to"]) for a in JOINTS[f"{p} {side}"]["angles"] if a["name"] == n) for p, n in given]
    home = [angles.get(f"{p} {side}", {}).get(n, 0) for p, n in given]
    point = touch["around"] if wide else touch["against"]; known = unit(touch["axis"] if wide else touch["into"])
    a = unit(cross(known, (1, 0, 0) if abs(known[0]) < .9 else (0, 1, 0))); b = cross(known, a)
    def put(v):
        out = {}
        for (p, n), value in zip(given, v): out.setdefault(f"{p} {side}", {})[n] = value
        return out
    def close(way):
        """From one side: least squares, the steps damped, the angles kept within their limits."""
        free = plus(by(a, math.cos(way)), by(b, math.sin(way))); one, two = (known, free) if wide else (free, known)
        def off(v):
            (q, o), at = start, put(v)
            for part in chain: q, o = times(q, turned(part, at)), plus(o, rotate(q, OFFSET[part]))
            return [*sub(plus(o, rotate(q, held)), point), *by(sub(rotate(q, first), one), FACING), *by(sub(rotate(q, second), two), FACING), *((x - h) * HOME * (SHRUG if n == "raise" else 1) for (_, n), x, h in zip(given, v, home))]
        def wrong(e): return math.hypot(*e[:3]), max(math.degrees(2 * math.asin(min(math.hypot(*e[k:k + 3]) / FACING / 2, 1))) for k in (3, 6))
        def fails(e): miss, aslant = wrong(e); return max(miss / MISS, aslant / ASLANT, 1)
        now, damp = list(home), 1e-6; e = off(now)
        for _ in range(80 if fails(e) > 1 else 0):       # what touches already stays as it is: a figure made again is the same
            columns = []
            for k, (_, high) in enumerate(limits):
                v, step = list(now), .05 if now[k] + .05 <= high else -.05; v[k] += step
                columns.append([(x - y) / step for x, y in zip(off(v), e)])
            change = solve([[dot(c, d) + (damp if i == j else 0) for j, d in enumerate(columns)] for i, c in enumerate(columns)], [-dot(c, e) for c in columns])
            then = [min(max(x + max(min(c, 20), -20), low), high) for x, c, (low, high) in zip(now, change, limits)]; e2 = off(then)
            if dot(e2, e2) < dot(e, e):
                done = max(abs(x - y) for x, y in zip(then, now)) < .001; now, e, damp = then, e2, damp / 3
                if done: break
            elif (damp := damp * 5) > 1e3: break
        return fails(e), sum((x - h) ** 2 for x, h in zip(now, home)), *wrong(e), now
    short, _, miss, aslant, found = min(close(2 * math.pi * k / WAYS) for k in range(WAYS))
    if short > 1: raise ValueError(f"{limb} cannot get there: {miss * 100:.1f} cm off and {aslant:.0f} degrees aslant at best. Let them stand nearer, turn, bend or lean, or touch it elsewhere")
    return {part: {n: round(v, 2) for n, v in given_.items()} for part, given_ in put(found).items()}

# --- A figure in the scene ---

def limb_of(part):
    while part and part[:-2] not in ("shoulder", "thigh"): part = JOINTS[part]["parent"]
    return part and {"shoulder": "hand", "thigh": "foot"}[part[:-2]] + part[-2:]

def figure(name, pose, at, faces=0, tall=None, contact=None, hips=None, body="woman"):
    """Adds the thing name, somebody in a pose, and returns where the middle of each part is: ["head"] is what a camera looks at.
    body: one of BODIES; tall: metres, when not the body's own 1.67, 1.80, 1.60, 1.70 and 1.22. It scales the whole body: a taller child is no teenager.
    at: x, y of the floor under their hips, or x, y, z where the floor is not at 0. They are set down on what of the body and legs is lowest; hips: the height
    of the hips above the floor instead, for somebody who hangs, jumps or sits on a ledge.
    contact: {"hand l": around(...), "hand r": against(...), "foot r": "floor"}: the limb is bent until it touches, beginning as the pose has it. Places are the
    scene's; "floor" is where the limb is, straight down."""
    wear(body); tall = tall or HEIGHT
    angles, contact, size = both(pose), contact or {}, tall / HEIGHT; x, y, floor = (*at, 0)[:3]
    s, c = math.sin(math.radians(faces)), math.cos(math.radians(faces)); left, ahead = (-c, s, 0), (s, c, 0)
    if wrong := [k for k in contact if k not in ("hand l", "hand r", "foot l", "foot r") or k[:4] == "foot" and "around" in contact[k]]:
        raise ValueError(f"contact: {wrong[0]!r}, but hand l and hand r, around or against something, and foot l and foot r, against")
    def corners(part, where): (q, o), (q2, scale) = where[part], follow(part, angles); return [plus(o, rotate(q, rotate(q2, tuple(map(float.__mul__, map(float, scale), p))))) for p in CORNERS[part]]
    where = frames(angles)
    hang = ["hand l", "hand r", *contact]            # nobody stands on these; with a contact for both feet it is the pose that tells the height
    if {"foot l", "foot r"} <= set(contact): hang = hang[:2]
    lift = hips / size - where["pelvis"][1][1] if hips is not None else -min(p[1] for part in JOINTS if limb_of(part) not in hang for p in corners(part, where))
    def way(v): return dot(v, left), v[2], dot(v, ahead)
    def out(v): return plus((x, y, floor), by(left, v[0] * size), by(ahead, v[2] * size), (0, 0, (v[1] + lift) * size))
    def inside(p): v = by(way(sub(p, (x, y, floor))), 1 / size); return v[0], v[1] - lift, v[2]
    fingers = grip("relaxed")
    for limb, touch in contact.items():
        if touch == "floor": (q, o), spot = where[limb], touching(limb)[0]; under = out(plus(o, rotate(q, spot))); touch = against((*under[:2], floor), (0, 0, -1))
        round_ = "around" in touch
        mine = {"around": inside(touch["around"]), "radius": touch["radius"] / size, "axis": way(touch["axis"])} if round_ else {"against": inside(touch["against"]), "into": way(touch["into"])}
        angles |= reach(angles, limb, mine)
        if limb[:4] == "hand": fingers |= {part[:-1] + limb[-1]: a for part, a in wrapped(BODY, round(mine["radius"], 4)).items()} if round_ else grip("flat", limb[-1])
    kept_ = {"kind": "character", "pose": angles, "at": [x, y, floor], "faces": faces, "tall": tall, "body": body, "contact": contact}
    if hips is not None or any(k[:4] == "foot" for k in contact): kept_["hips"] = (where["pelvis"][1][1] + lift) * size
    angles = fingers | angles; where, middles = frames(angles), {}
    for part, pieces in PIECES.items():
        (q, o), (q2, scale) = where[part], follow(part, angles); q = times(q, q2)
        spots = {p: out(plus(o, rotate(q, (p[0] * scale[0], p[1] * scale[1], p[2] * scale[2])))) for p in CORNERS[part]}
        middles[part] = tuple((min(v) + max(v)) / 2 for v in zip(*spots.values())); low = min(p[2] for p in spots.values())
        if hips is None and limb_of(part) not in contact and low < floor - HANDS_UNDER: raise ValueError(f"{part} is {(floor - low) * 100:.0f} cm under the floor: bend that arm, or say contact or hips")
        @functools.lru_cache(None)
        def faces_(n): n = rotate(q, unit((n[0] / scale[0], n[1] / scale[1], n[2] / scale[2]))); return plus(by(left, n[0]), by(ahead, n[2]), (0, 0, n[1]))
        for triangles in pieces: piece(name); add(name, *[[(spots[p], faces_(n)) for p, n in t] for t in triangles])
    piece(name)               # what is added to the thing later is no part of a finger
    extras[name] = kept_
    return middles

def kept(path):
    """The figures of a scene written before. To change one of them, and nothing else:
    load("kitchen.glb"); mara = kept("kitchen.glb")["Mara@sits"]; mara["pose"]["head"] = {"bend": 20}; things.pop("Mara@sits"); figure("Mara@sits", **mara); save("kitchen.glb")"""
    return {n["name"]: {k: v for k, v in n["extras"].items() if k != "kind"} for n in read_glb(path)[0]["nodes"] if "pose" in n.get("extras", {})}

if __name__ == "__main__":
    for k, (name, pose) in enumerate(POSES.items()): figure("Mara@" + name, pose, (1.5 * k, 0), 180)
    save(sys.argv[1])
