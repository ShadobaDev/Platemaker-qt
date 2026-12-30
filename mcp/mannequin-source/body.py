"""A mannequin's body in its neutral pose, part by part, with the places of its joints: build(BODIES["woman"]). skeleton.py makes the files of it.

Metres, z up while building; it looks along -y, its left is at +x (in the file: y up, looking along +z, as glTF has it).
Nothing is raised to draw a line: glbsketch inks the border between two primitives, so a smooth surface is cut along each
construction line. Hands and feet: "Prototyping Mannequin" by burning_barb, CC0, https://burning-barb.itch.io/mannequin (LICENCE-hands-and-feet.txt)
"""
import base64, json, math, pathlib, struct

HERE = pathlib.Path(__file__).resolve().parent
PROTOTYPE = HERE / "prototyping-mannequin.gltf"

# Every size of a body, in metres. Another body is another table. Points are (to the left, ahead, up); those of the left side.
WOMAN = {
    "height": 1.67,                                   # the finished body is scaled to it; the rest of the table counts to "crown"
    "crown": 1.626, "head": .09,                      # the skull's radius
    "jaw": [(-.124, .017, .079, .044), (-.092, .041, .085, .016), (-.062, .056, .087, -.005), (-.012, .066, .0865, -.010)],     # for a skull of .09: (height, half width, front, back)
    "face": 1,                                        # how long it is below the brow, beside the woman's
    "neck": (0, 0, 1.376), "hip": (0, 0, .92),        # where the chest hangs from, and the pelvis stands
    "neck base": (0, -.060, 1.300), "neck top": (0, -.022, 1.491),
    "head ahead": -.004,
    "shoulder": (.136, -.034, 1.318), "elbow": (.210, -.046, 1.062), "wrist": (.250, -.006, .848),
    "hip joint": (.119, -.006, .912), "knee": (.112, .010, .490), "ankle": (.112, -.016, .098),
    "balls": {"neck": .042, "shoulder": .034, "elbow": .025, "wrist": .020, "hip joint": .054, "knee": .038, "ankle": .024},
    # (along the axis, half width, how far ahead, how far behind, slant: so much lower in front and higher behind); the chest
    # The chest leans back and the pelvis ahead; seen from the side the chest is a little less deep than the pelvis with the seat.
    "chest": [(-.257, .060, .064, .044, -.008), (-.230, .098, .077, .068, -.006), (-.187, .114, .081, .090, -.003), (-.13, .120, .073, .105, 0),
              (-.075, .122, .055, .104, .004), (-.032, .092, .027, .089, .016), (.004, .036, -.002, .057, .027)],
    "pelvis": [(-.094, .012, .026, .020, 0), (-.084, .034, .040, .034, 0), (-.050, .052, .056, .056, 0), (-.012, .074, .070, .078, 0), (.035, .102, .083, .088, .002),
               (.082, .127, .086, .078, .005), (.110, .128, .077, .064, .008), (.128, .084, .056, .046, .010)],
    "seat": {"at": (.070, -.040, .896), "half": (.078, .076, .106), "outward": .34, "low": .16},       # a buttock: its middle, half axes, how far
                                                      # its lower end leans out, how much fuller it is below than above
    "seat joint": (.020, -.006, .912),                # it turns with the thigh as she sits down, and grows less toward this point
    "sacrum": [(.014, .098, .048)],                   # on the pelvis behind: its tip, the height of the dimples, half its width there
    "hip bones": [(.086, 50, .009), (.086, 130, .009)],         # in front, as the dimples behind: 90 is the middle
    "dimples": [(.096, 244, .008), (.096, 296, .008)],          # (height, degrees round the pelvis, radius)
    "belly": (.365, .084, .066, .078), "belly ahead": .012,      # where on the spine, half width, half depth, half height; sunk deep into both
    "chest lean": (9, (0, .004, -.13)), "pelvis lean": (-9, (0, 0, .01)),                   # degrees, back is more; about this point below the neck, above the hip
    # joints that are no ball: the spine bends below and above the middle of the belly, the collarbones beside the pit of the neck
    "spine joints": .030, "neck joint": (0, -.050, 1.358), "head joint": (0, -.018, 1.475), "collarbone joint": (.022, -.005, 1.322),
    "neck radii": [.046, .044, .037, .035, .040],
    "upper arm": [.028, .035, .028, .020], "forearm": [.022, .030, .021, .016],
    "thigh": [.071, .081, .063, .042, .031], "thigh inward": .014, "shin": [.028, .048, .038, .023, .018],
    "hand scale": .95, "foot scale": 1.15,
}
# A man's pelvis is narrower for its height, the V under it sharper, the sacrum longer and narrower, the hip bones closer; a woman's is broad
# and low. Teenagers are half way there, a child is neither.
# The others say what differs. All count to the same crown, so these are proportions: "height" makes the size.
MAN = WOMAN | {
    "height": 1.80, "head": .088,
    "jaw": [(-.126, .026, .082, .040), (-.094, .051, .087, .012), (-.062, .062, .088, -.008), (-.012, .068, .0865, -.012)],
    "neck": (0, 0, 1.384), "neck base": (0, -.056, 1.306), "neck joint": (0, -.048, 1.366), "collarbone joint": (.024, -.005, 1.330),
    "shoulder": (.162, -.032, 1.328), "elbow": (.226, -.044, 1.064), "wrist": (.260, -.004, .838),
    "hip joint": (.097, -.006, .912), "knee": (.097, .010, .490), "ankle": (.097, -.016, .098),
    "balls": {"neck": .048, "shoulder": .040, "elbow": .029, "wrist": .023, "hip joint": .052, "knee": .041, "ankle": .026},
    "chest": [(-.257, .068, .068, .046, -.008), (-.230, .110, .082, .072, -.006), (-.187, .132, .089, .092, -.003), (-.13, .144, .086, .106, 0),
              (-.075, .148, .069, .106, .004), (-.032, .112, .034, .099, .016), (.004, .044, 0, .080, .027)],
    "pelvis": [(-.094, .010, .026, .020, 0), (-.084, .025, .040, .034, 0), (-.050, .038, .056, .054, 0), (-.012, .054, .070, .072, 0), (.035, .079, .082, .080, .002),
               (.082, .103, .084, .072, .005), (.112, .1085, .075, .062, .008), (.128, .082, .056, .046, .010)],
    "seat": {"at": (.053, -.034, .906), "half": (.061, .064, .090), "outward": .24, "low": .06},
    "hip bones": [(.090, 56, .009), (.090, 124, .009)], "dimples": [(.098, 249, .008), (.098, 291, .008)], "sacrum": [(.002, .100, .034)],
    "belly": (.365, .096, .070, .080), "chest lean": (6, (0, .004, -.13)), "pelvis lean": (-5, (0, 0, .01)),
    "neck radii": [.056, .053, .046, .043, .046], "upper arm": [.034, .044, .035, .025], "forearm": [.027, .037, .026, .020],
    "thigh": [.066, .076, .063, .045, .034], "thigh inward": .006, "shin": [.031, .052, .041, .026, .020],
}
# Growing: slender, nothing marked on the pelvis but the hip bones.
TEEN_GIRL = WOMAN | {
    "height": 1.60, "head": .095, "face": .97,
    "neck": (0, 0, 1.366), "neck base": (0, -.056, 1.290), "neck joint": (0, -.047, 1.348), "collarbone joint": (.021, -.005, 1.312),
    "shoulder": (.133, -.032, 1.310), "elbow": (.196, -.044, 1.058), "wrist": (.230, -.006, .848), "hip joint": (.107, -.006, .914),
    "knee": (.102, .010, .492), "ankle": (.102, -.016, .098),
    "balls": {"neck": .038, "shoulder": .031, "elbow": .024, "wrist": .019, "hip joint": .048, "knee": .036, "ankle": .023},
    "chest": [(-.257, .058, .062, .044, -.008), (-.230, .094, .073, .066, -.006), (-.187, .109, .075, .084, -.003), (-.13, .115, .068, .097, 0),
              (-.075, .118, .053, .096, .004), (-.032, .089, .027, .089, .016), (.004, .036, -.002, .070, .027)],
    "pelvis": [(-.094, .012, .026, .020, 0), (-.084, .038, .038, .032, 0), (-.050, .056, .053, .052, 0), (-.012, .075, .066, .070, 0), (.035, .099, .077, .077, .002),
               (.078, .118, .079, .069, .005), (.105, .1195, .071, .058, .008), (.122, .080, .053, .044, .010)],
    "seat": {"at": (.056, -.026, .912), "half": (.056, .056, .076), "outward": .18, "low": 0},
    "sacrum": [], "dimples": [], "hip bones": [(.082, 48, .009), (.082, 132, .009)], "belly": (.365, .0795, .064, .078), "chest lean": (6, (0, .004, -.13)), "pelvis lean": (-5, (0, 0, .01)),
    "neck radii": [.042, .040, .034, .033, .038], "upper arm": [.025, .031, .025, .019], "forearm": [.020, .027, .020, .015],
    "thigh": [.056, .062, .051, .037, .029], "thigh inward": .004, "shin": [.026, .043, .034, .021, .017],
    "hand scale": .96, "foot scale": 1.18,
}
TEEN_BOY = TEEN_GIRL | {
    "height": 1.70, "head": .093, "face": 1,
    "jaw": [(-.125, .021, .081, .042), (-.093, .046, .086, .014), (-.062, .059, .0875, -.006), (-.012, .067, .0865, -.011)],
    "shoulder": (.148, -.032, 1.314), "elbow": (.208, -.044, 1.054), "wrist": (.240, -.004, .832), "hip joint": (.098, -.006, .914), "knee": (.100, .010, .492), "ankle": (.100, -.016, .098),
    "balls": {"neck": .042, "shoulder": .034, "elbow": .026, "wrist": .021, "hip joint": .047, "knee": .038, "ankle": .025},
    "chest": [(-.257, .060, .064, .044, -.008), (-.230, .098, .075, .067, -.006), (-.187, .117, .079, .086, -.003), (-.13, .127, .074, .098, 0),
              (-.075, .131, .059, .098, .004), (-.032, .100, .030, .092, .016), (.004, .040, -.001, .074, .027)],
    "pelvis": [(-.094, .012, .026, .020, 0), (-.084, .027, .038, .032, 0), (-.050, .040, .053, .052, 0), (-.012, .056, .066, .068, 0), (.035, .079, .077, .074, .002),
               (.082, .102, .079, .067, .005), (.111, .107, .071, .058, .008), (.128, .077, .053, .044, .010)],
    "hip bones": [(.088, 53, .009), (.088, 127, .009)],
    "seat": {"at": (.050, -.024, .914), "half": (.054, .056, .076), "outward": .18, "low": 0}, "belly": (.365, .085, .064, .078),
    "neck radii": [.047, .045, .039, .037, .041], "upper arm": [.027, .034, .028, .021], "forearm": [.022, .030, .022, .017],
    "thigh": [.055, .062, .052, .038, .030], "thigh inward": .003, "shin": [.027, .044, .035, .023, .018],
    "hand scale": 1.0, "foot scale": 1.23,
}
# About seven years old: less than six heads high, the face short, the trunk straight, the legs shorter.
CHILD = TEEN_GIRL | {
    "height": 1.22, "head": .129, "face": .84, "head ahead": -.012,
    "jaw": [(-.124, .018, .078, .044), (-.092, .049, .084, .016), (-.062, .063, .086, -.005), (-.012, .068, .0865, -.010)],
    "neck": (0, 0, 1.310), "hip": (0, 0, .852), "neck base": (0, -.052, 1.236), "neck top": (0, -.022, 1.440),
    "neck joint": (0, -.044, 1.292), "head joint": (0, -.018, 1.424), "collarbone joint": (.020, -.005, 1.256),
    "shoulder": (.129, -.030, 1.252), "elbow": (.182, -.040, 1.018), "wrist": (.208, -.006, .820),
    "hip joint": (.090, -.006, .846), "knee": (.088, .010, .462), "ankle": (.088, -.016, .098),
    "balls": {"neck": .036, "shoulder": .032, "elbow": .025, "wrist": .020, "hip joint": .047, "knee": .037, "ankle": .025},
    "chest": [(-.257, .064, .066, .046, -.008), (-.230, .097, .078, .066, -.006), (-.187, .110, .081, .082, -.003), (-.13, .114, .073, .092, 0),
              (-.075, .115, .056, .090, .004), (-.032, .087, .028, .085, .016), (.004, .035, -.002, .070, .027)],
    "pelvis": [(-.094, .012, .026, .020, 0), (-.084, .030, .038, .032, 0), (-.050, .045, .053, .050, 0), (-.012, .061, .067, .065, 0), (.035, .083, .079, .071, .002),
               (.082, .102, .081, .064, .005), (.110, .105, .073, .056, .008), (.128, .074, .055, .044, .010)],
    "seat": {"at": (.047, -.020, .848), "half": (.050, .052, .070), "outward": .15, "low": 0}, "seat joint": (.020, -.006, .846),
    "hip bones": WOMAN["hip bones"],
    "belly": (.365, .092, .074, .080), "belly ahead": .014, "chest lean": (4, (0, .004, -.13)), "pelvis lean": (-4, (0, 0, .01)),
    "neck radii": [.040, .038, .034, .034, .040], "upper arm": [.027, .032, .027, .021], "forearm": [.022, .028, .021, .017],
    "thigh": [.054, .060, .051, .038, .031], "thigh inward": .003, "shin": [.028, .043, .034, .023, .019], "hand scale": .94, "foot scale": 1.22,
}
BODIES = {"woman": WOMAN, "man": MAN, "teen girl": TEEN_GIRL, "teen boy": TEEN_BOY, "child": CHILD}

# ── vectors ─────────────────────────────────────────────────────────────────
def add(*v): return tuple(map(sum, zip(*v)))
def sub(a, b): return tuple(p - q for p, q in zip(a, b))
def mul(v, k): return tuple(c * k for c in v)
def mix(a, b, t): return tuple(p + (q - p) * t for p, q in zip(a, b))
def dot(a, b): return sum(p * q for p, q in zip(a, b))
def cross(a, b): return (a[1]*b[2] - a[2]*b[1], a[2]*b[0] - a[0]*b[2], a[0]*b[1] - a[1]*b[0])
def unit(a): n = math.hypot(*a) or 1; return tuple(p / n for p in a)

LEFT, AHEAD, UP = (1, 0, 0), (0, -1, 0), (0, 0, 1)
def place(p, side=1): return (p[0] * side, -p[1], p[2])      # a point of the table; side -1: the right one

# ── surfaces: lists of triangles, each three (corner, normal) ───────────────
def grid(at, around, along):
    """A surface at(u, v), u round it (closed), v from one end to the other; smooth normals, outward."""
    h = 1e-4
    def corner(i, j):
        u, v = i / around, min(max(j / along, 1e-3), 1 - 1e-3)     # the normal is taken just off a pole
        return at(u, j / along), unit(cross(sub(at(u + h, v), at(u - h, v)), sub(at(u, v + h), at(u, v - h))))
    c = [[corner(i, j) for i in range(around + 1)] for j in range(along + 1)]
    out = []
    for j in range(along):
        for i in range(around):
            for t in ((c[j][i], c[j][i + 1], c[j + 1][i + 1]), (c[j][i], c[j + 1][i + 1], c[j + 1][i])):
                if math.hypot(*cross(sub(t[1][0], t[0][0]), sub(t[2][0], t[0][0]))) > 1e-10: out.append(t)
    return out

def halve(t):
    """A triangle as four, in its own plane: no crack opens beside it."""
    a, b, c = t
    ab, bc, ca = ((mix(p[0], q[0], .5), unit(mix(p[1], q[1], .5))) for p, q in ((a, b), (b, c), (c, a)))
    return [(a, ab, ca), (ab, b, bc), (ca, bc, c), (ab, bc, ca)]

ON_THE_CUT = 1e-7     # a corner this near a cut (metres, or what the cut counts in) lies on it

def split(triangles, f):
    """Cut exactly where f(point) crosses zero: (below, above)."""
    sides = ([], [])
    for t in triangles:
        value = [0 if abs(v) < ON_THE_CUT else v for v in (f(p) for p, _ in t)]
        if max(value) <= 0 or min(value) >= 0:
            sides[max(value) > 0].append(t); continue
        poly = ([], [])
        for k in range(3):
            a, b, fa, fb = t[k], t[(k + 1) % 3], value[k], value[(k + 1) % 3]
            if fa >= 0: poly[1].append(a)
            if fa <= 0: poly[0].append(a)
            if fa * fb < 0:
                m = (mix(a[0], b[0], fa / (fa - fb)), unit(mix(a[1], b[1], fa / (fa - fb))))
                poly[0].append(m); poly[1].append(m)
        for side, p in zip(sides, poly): side += [(p[0], p[i], p[i + 1]) for i in range(1, len(p) - 1)]
    return sides

def finer(triangles, near, times):
    """Those near(corners) says yes to, halved so many times."""
    for _ in range(times): triangles = [q for t in triangles for q in (halve(t) if near([p for p, _ in t]) else [t])]
    return triangles

def pieces(triangles, cuts=(), marks=()):
    """The surface in pieces, a line between any two; a mark is a round landmark (middle, radius)."""
    for spot, r in marks:
        triangles = finer(triangles, lambda t: min(math.dist(p, spot) for p in [*t, mul(add(*t), 1 / 3)]) < 1.5 * r, 2)
    groups = [triangles]
    for f in [*cuts, *(lambda p, m=m: math.dist(p, m[0]) - m[1] for m in marks)]:
        groups = [side for g in groups for side in split(g, f) if side]
    return groups

def ellipsoid(c, a, b, d, around, along):
    """Half-axes as vectors; d runs from pole to pole."""
    def at(u, v):
        t, p = math.pi * v, 2 * math.pi * u
        return add(c, mul(a, math.sin(t) * math.cos(p)), mul(b, math.sin(t) * math.sin(p)), mul(d, -math.cos(t)))
    return grid(at, around, along)

def ball(p, r):
    around = 20 if r > .03 else 14
    return [ellipsoid(p, (r, 0, 0), (0, r, 0), (0, 0, r), around, around // 2 + 1)]

def smooth(rows, v):
    """Between the rows, spread evenly over v 0..1, along a smooth curve (Catmull-Rom)."""
    x = min(max(v, 0), 1) * (len(rows) - 1)
    i = min(int(x), len(rows) - 2); s = x - i
    p0, p1, p2, p3 = rows[max(i - 1, 0)], rows[i], rows[i + 1], rows[min(i + 2, len(rows) - 1)]
    return [.5 * (2*b + (c - a) * s + (2*a - 5*b + 4*c - d) * s*s + (3*b - a - 3*c + d) * s**3) for a, b, c, d in zip(p0, p1, p2, p3)]

def limb(a, b, radii, gap=(0, 0), bow=(0, 0, 0), along=16):
    """Tapered, drawn back at its ends by gap so that the joints' balls stand clear; bow swells its line."""
    axis = unit(sub(b, a))
    u = unit(cross(axis, (0, 1, 0) if abs(axis[1]) < .9 else (1, 0, 0))); w = cross(axis, u)
    a, b = add(a, mul(axis, gap[0])), add(b, mul(axis, -gap[1]))
    def at(s, v):
        v = min(max(v, 0), 1)
        r = smooth([(q,) for q in radii], v)[0] * min(1, math.sin(math.pi * v) * 6) ** .5
        return add(mix(a, b, v), mul(bow, math.sin(math.pi * v)), mul(u, r * math.cos(2 * math.pi * s)), mul(w, r * math.sin(2 * math.pi * s)))
    # rings closer together at the ends, where it is rounded
    ease = lambda v: (1 - math.cos(math.pi * v)) / 2
    return [grid(lambda s, v: at(s, ease(v)), 16, along)]

# ── parts ───────────────────────────────────────────────────────────────────
def head(c, R, jaw_rows, face):
    """After Loomis: a ball with flat sides, the jaw hung under it. c is the ball's middle, on the brow line."""
    k = R / .09; low = k * face                        # what is under the brow counts in low
    side, third, nose = .78 * R, .062 * k, .062 * low  # where the side planes cut; hairline, brow, nose and chin are a third apart
    def at(x, f, z): return add(c, mul(LEFT, x), mul(AHEAD, f), mul(UP, z))
    X, F, Z = (lambda p, a=a: dot(sub(p, c), a) for a in (LEFT, AHEAD, UP))
    skull = ellipsoid(c, mul(AHEAD, R), mul(LEFT, R), mul(UP, R), 40, 22)
    rest, over = split(skull, lambda p: X(p) - side)
    under, middle = split(rest, lambda p: X(p) + side)
    out = pieces(middle, (X, Z, lambda p: Z(p) - third))                    # centre line, brow, hairline
    rim = math.sqrt(R * R - side * side)
    for s, cap in ((1, over), (-1, under)):
        def flatten(p, _):
            q = add(p, mul(LEFT, s * side - X(p)))
            return q, unit(add(mul(LEFT, s), mul(sub(q, at(s * side, 0, 0)), .12 / rim)))   # a hint of a dome, or no line is drawn on it
        ear = lambda p: ((F(p) + .012 * k) / (.014 * k)) ** 2 + ((Z(p) + .026 * low) / (.026 * low)) ** 2 - 1
        cap = finer([tuple(flatten(*v) for v in t) for t in cap], lambda t: min(map(ear, t)) < .3, 1)
        out += pieces(cap, (ear, F, Z))
    rows = [(z * low, w * k, f * k, b * k) for z, w, f, b in jaw_rows]
    def jaw(u, v):
        x = min(max(v, 0), 1) * 3; i = min(int(x), 2)
        z, w, f, b = mix(rows[i], rows[i + 1], x - i)
        q = 2 * math.pi * u
        return at(-w * math.cos(q), (f + b) / 2 + (f - b) / 2 * math.sin(q), z)
    out += pieces(grid(jaw, 32, 8), (X, lambda p: Z(p) + .021 * low, lambda p: Z(p) + nose, lambda p: Z(p) + .086 * low))      # eyes, nose, mouth
    z, w, f, b = rows[0]                              # the chin's underside
    out.append(grid(lambda u, v: at(w * v * math.cos(2 * math.pi * u), (f + b) / 2 + (f - b) / 2 * v * math.sin(2 * math.pi * u), z + .0005 * k), 24, 1))
    root, tip = at(0, .0885 * k, -.012 * low), at(0, .106 * k, -.055 * low)     # the nose, a wedge
    for s in (-1, 1):
        wing, sill = at(s * .0125 * k, .084 * k, -.061 * low), at(0, .086 * k, -.064 * low)
        for t in ((root, tip, wing), (tip, sill, wing)):
            n = unit(cross(sub(t[1], t[0]), sub(t[2], t[0])))
            if dot(n, sub(t[2], at(0, 0, -nose / 2))) < 0: n = mul(n, -1)
            out.append([tuple((p, n) for p in t)])
    return out

def trunk(rows, origin, around, along, cuts=(), marks=()):
    def point(d, a, b, back, slant, q):
        return add(origin, mul(UP, d - slant * math.sin(q)), mul(LEFT, -a * math.cos(q)), mul(AHEAD, (b - back) / 2 + (b + back) / 2 * math.sin(q)))      # widest half way from front to back
    height = lambda p: p[2] - origin[2]
    angle = lambda p: math.atan2(dot(sub(p, origin), AHEAD), -dot(sub(p, origin), LEFT))      # pi/2 in front
    spots = []
    for d, degrees, r in marks:
        v = min(range(401), key=lambda i: abs(smooth(rows, i / 400)[0] - d)) / 400
        spots.append((point(*smooth(rows, v), math.radians(degrees)), r))
    def lid(end, way):                                # closed at both ends: a bent spine shows them
        ring = [point(*rows[end], 2 * math.pi * i / around) for i in range(around)]
        return [((mul(add(*ring), 1 / around), mul(UP, way)), *((ring[(i + k) % around], mul(UP, way)) for k in ((0, 1) if way > 0 else (1, 0)))) for i in range(around)]
    return [lid(0, -1), lid(-1, 1)] + pieces(grid(lambda u, v: point(*smooth(rows, v), 2 * math.pi * u), around, along),
                  [lambda p: p[0] - origin[0], *(lambda p, f=f: f(height(p), angle(p), p[0] - origin[0], origin[1] - p[1]) for f in cuts)], spots)

def prototype():
    """The Prototyping Mannequin's loose pieces: lists of triangles, z up, looking along -y as ours."""
    g = json.loads(PROTOTYPE.read_text(encoding="utf-8"))
    data = [base64.b64decode(b["uri"].split(",", 1)[1]) for b in g["buffers"]]
    kinds = {5121: "B", 5123: "H", 5125: "I", 5126: "f"}
    def read(i):
        a = g["accessors"][i]; v = g["bufferViews"][a["bufferView"]]
        n, f = {"SCALAR": 1, "VEC3": 3}[a["type"]], kinds[a["componentType"]]
        assert "byteStride" not in v
        flat = struct.unpack_from(f"<{a['count'] * n}{f}", data[v["buffer"]], v.get("byteOffset", 0) + a.get("byteOffset", 0))
        return flat if n == 1 else [flat[k:k + 3] for k in range(0, len(flat), 3)]
    out = []
    for node in g["nodes"]:
        assert not {"matrix", "rotation", "scale", "translation"} & set(node), "a node with a place of its own: not expected"
        for prim in g["meshes"][node["mesh"]]["primitives"]:
            turn = lambda p: (p[0], -p[2], p[1])
            at, normal, index = [turn(p) for p in read(prim["attributes"]["POSITION"])], [turn(p) for p in read(prim["attributes"]["NORMAL"])], read(prim["indices"])
            root = {}
            def find(k):
                while root.setdefault(k, k) != k: root[k] = root[root[k]]; k = root[k]
                return k
            key = [tuple(round(c, 5) for c in p) for p in at]
            triangles = [index[k:k + 3] for k in range(0, len(index), 3)]
            for a, b, c in triangles: root[find(key[a])] = find(key[b]); root[find(key[c])] = find(key[b])
            loose = {}
            for t in triangles: loose.setdefault(find(key[t[0]]), []).append(tuple((at[k], normal[k]) for k in t))
            out += loose.values()
    return out

def span(piece, k): v = [p[k] for t in piece for p, _ in t]; return min(v), max(v)

def moved(group, origin, scale, axes, to):
    """The pieces with origin put at to, their x, y, z along axes."""
    turn = lambda v: add(*(mul(a, c) for a, c in zip(axes, v)))
    return [[tuple((add(to, mul(turn(sub(p, origin)), scale)), unit(turn(n))) for p, n in t) for t in piece] for piece in group]

def lean(groups, degrees, about):
    """Turned about a line from side to side; more degrees, farther back at the top."""
    c, s = math.cos(math.radians(degrees)), math.sin(math.radians(degrees))
    turn = lambda v: (v[0], v[1] * c + v[2] * s, v[2] * c - v[1] * s)
    return [[tuple((add(about, turn(sub(p, about))), turn(n)) for p, n in t) for t in g] for g in groups]

DIGITS = ("thumb", "index", "middle", "ring", "little")

def build(m):
    """Part name: its pieces, and part name: the joint it turns about. The names are the skeleton's; a joint's ball belongs to the part
    that hangs from it, but for the shoulder's, which moves with the collarbone."""
    neck, hip = place(m["neck"]), place(m["hip"])
    front = lambda q: max(math.sin(q), 0)
    parts, at = {}, {"pelvis": place((0, m["hip joint"][1], m["hip joint"][2]))}
    parts["pelvis"] = trunk(m["pelvis"], hip, 32, 14,
                            [lambda d, q, x, a: 1 if math.sin(q) > -.2 else abs(x) - half * (d - tip) / (top - tip) for tip, top, half in m["sacrum"]],       # its two sides
                            [*m["hip bones"], *m["dimples"]])
    for s in (1, -1):
        wide, deep, high = m["seat"]["half"]
        axis = unit((s * m["seat"]["outward"], 0, -1)); across = unit(cross(axis, AHEAD))
        back, middle, low = cross(axis, across), place(m["seat"]["at"], s), m["seat"]["low"]
        def seat(u, v):
            h, q = -math.cos(math.pi * v), 2 * math.pi * u
            r = max(math.sin(math.pi * min(max(v, 0), 1)), 0) ** .8 * (1 + low * h)                 # fuller below, and less of a ball
            return add(middle, mul(across, wide * r * math.cos(q)), mul(back, deep * r * math.sin(q)), mul(axis, high * h))
        side = "l" if s > 0 else "r"
        parts["seat " + side] = [grid(seat, 24, 11)]
        at["seat " + side] = place(m["seat joint"], s)
    for part in ("pelvis", "seat l", "seat r"): parts[part] = lean(parts[part], m["pelvis lean"][0], add(hip, place(m["pelvis lean"][1])))
    t, wide, deep, high = m["belly"]
    belly = add(mix(hip, neck, t), mul(AHEAD, m["belly ahead"]))
    at["belly"], at["chest"] = add(belly, mul(UP, -m["spine joints"])), add(belly, mul(UP, m["spine joints"]))
    at["neck"], at["head"] = place(m["neck joint"]), place(m["head joint"])
    parts["belly"] = pieces(ellipsoid(belly, mul(LEFT, -wide), mul(AHEAD, deep), mul(UP, high), 24, 12), [lambda p: p[0]])
    parts["chest"] = trunk(m["chest"], neck, 40, 16,
                           [lambda d, q, x, a: -d - (.216 - .050 * front(q) ** 6),                                                 # the ribs' lower edge
                            # collarbones, from the pit of the neck up to the shoulders; behind, the line climbs to the neck
                            lambda d, q, x, a: -d - (.062 - .026 * min(abs(x) / .11, 1) ** .7 - 4 * max(-a - .035, 0))],
                           [(-.050, 90, .009)])
    parts["chest"] = lean(parts["chest"], m["chest lean"][0], add(neck, place(m["chest lean"][1])))
    R = m["head"]
    skull = (0, -m["head ahead"], m["crown"] - R)
    parts["neck"] = limb(place(m["neck base"]), place(m["neck top"]), m["neck radii"], along=8)
    # in the chest it ends in a ball, unseen until the neck is bent: then the ball shows, and no gap
    joint, r = place(m["neck joint"]), m["balls"]["neck"]
    parts["neck"] = [split(g, lambda p: p[2] - joint[2] + .5 * r - .4 * (p[1] - joint[1]))[1] for g in parts["neck"]] + ball(joint, r)
    parts["head"] = head(skull, R, m["jaw"], m["face"])
    loose = prototype()
    r = m["balls"]
    for name, s in (("l", 1), ("r", -1)):
        j = {k: place(m[k], s) for k in ("shoulder", "elbow", "wrist", "hip joint", "knee", "ankle")}
        at |= {f"{part} {name}": where for part, where in (("shoulder", place(m["collarbone joint"], s)), ("upper arm", j["shoulder"]), ("forearm", j["elbow"]),
               ("hand", j["wrist"]), ("thigh", j["hip joint"]), ("shin", j["knee"]), ("foot", j["ankle"]))}
        parts["shoulder " + name] = ball(j["shoulder"], r["shoulder"])
        parts["upper arm " + name] = limb(j["shoulder"], j["elbow"], m["upper arm"], (r["shoulder"] - .008, r["elbow"] - .005), mul(AHEAD, .004))
        parts["forearm " + name] = ball(j["elbow"], r["elbow"]) + limb(j["elbow"], j["wrist"], m["forearm"], (r["elbow"] - .007, r["wrist"] - .006), mul(LEFT, s * .004))
        parts["thigh " + name] = ball(j["hip joint"], r["hip joint"]) + limb(add(j["hip joint"], mul(LEFT, -s * m["thigh inward"])), j["knee"], m["thigh"], (r["hip joint"] - .034, r["knee"] - .008), mul(AHEAD, .008))
        parts["shin " + name] = ball(j["knee"], r["knee"]) + limb(j["knee"], j["ankle"], m["shin"], (r["knee"] - .008, r["ankle"] - .006), mul(AHEAD, -.012))
        # the hand: stretched sideways with its palm down in the prototype; here along the forearm, the palm to the thigh
        hand = [p for p in loose if min(s * c for c in span(p, 0)) > .56]
        palm = max(hand, key=lambda p: math.dist(*zip(*(span(p, k) for k in range(3)))))
        start = min(s * c for c in span(palm, 0))
        hand = [p for p in hand if min(s * c for c in span(p, 0)) > start - .001]
        rim = [p for t in palm for p, _ in t if s * p[0] < start + .004]
        origin = (s * (start - .010), sum(p[1] for p in rim) / len(rim), sum(p[2] for p in rim) / len(rim))
        down = unit(sub(j["wrist"], j["elbow"]))
        thumb = unit(sub(AHEAD, mul(down, dot(AHEAD, down))))
        ex, ey = mul(down, s), mul(thumb, -1)
        axes = (ex, ey, cross(ex, ey))
        put = lambda group: moved(group, origin, m["hand scale"], axes, j["wrist"])
        parts["hand " + name] = ball(j["wrist"], r["wrist"]) + put([palm])
        # every segment of a finger is a small knuckle and what follows it; the knuckle is its joint
        middle = lambda p, k: sum(span(p, k)) / 2
        rows = sorted((p for p in hand if p is not palm), key=lambda p: middle(p, 1))
        digits = [sorted(rows[:4], key=lambda p: s * middle(p, 0))]                                    # the thumb: farthest ahead
        rest = rows[4:]
        digits += [sorted(rest[k:k + 6], key=lambda p: s * middle(p, 0)) for k in range(0, 24, 6)]     # then finger after finger
        assert [len(d) for d in digits] == [4, 6, 6, 6, 6] and all(len(p) == (112 if k % 2 else 24) for d in digits for k, p in enumerate(d))
        for digit, segments in zip(DIGITS, digits):
            for k in range(0, len(segments), 2):
                part = f"{digit} {k // 2 + 1} {name}"
                parts[part] = put(segments[k:k + 2])
                knuckle = parts[part][0]
                at[part] = tuple(sum(span(knuckle, c)) / 2 for c in range(3))
        foot = [p for p in loose if span(p, 2)[1] < .17 and min(s * c for c in span(p, 0)) > 0]
        main = max(foot, key=lambda p: span(p, 2)[1] - span(p, 2)[0])
        foot = [p for p in foot if p is main or span(p, 2)[1] < span(main, 2)[1] - .01]           # without its ankle: ours is a ball
        top = [p for t in main for p, _ in t if p[2] > span(main, 2)[1] - .004]
        origin = (sum(p[0] for p in top) / len(top), sum(p[1] for p in top) / len(top), min(span(p, 2)[0] for p in foot))
        put = lambda group: moved(group, origin, m["foot scale"], ((1, 0, 0), (0, 1, 0), (0, 0, 1)), (j["ankle"][0], j["ankle"][1], 0))
        parts["foot " + name] = ball(j["ankle"], r["ankle"]) + put([main])
        parts["toes " + name] = put(sorted((p for p in foot if p is not main), key=len))               # their joint first
        at["toes " + name] = tuple(sum(span(parts["toes " + name][0], c)) / 2 for c in range(3))
    k = m["height"] / m["crown"]
    return {n: [[tuple((mul(p, k), q) for p, q in t) for t in g] for g in groups] for n, groups in parts.items()}, {n: mul(p, k) for n, p in at.items()}

def round_(t):
    """glbsketch drops a line between two flat faces in one plane, and takes a small triangle of a round surface for flat (corner
    normals within 0.8 degrees of its own). One corner's normal of such a triangle is tilted by 1.7 degrees: nothing of it is seen."""
    n = unit(cross(sub(t[1][0], t[0][0]), sub(t[2][0], t[0][0])))
    if min(abs(dot(n, q)) for _, q in t) < .9998: return t
    (p, q), *others = t
    return ((p, unit(add(q, mul(unit(cross(q, (.3, .5, .8))), .03)))), *others)
