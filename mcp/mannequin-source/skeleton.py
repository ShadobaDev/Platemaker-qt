"""Makes mannequin-<body>.glb and .json for every body: python mcp/mannequin-source/skeleton.py mcp   (Python alone, or Blender's)

The GLB is the body in its neutral pose: every part a node with its origin at its joint, and no rotation; the tree is the skeleton.
The JSON tells how tall it is, and for every joint the angles it has, about which axis, and how far. How they are used: README.md."""
import json, math, pathlib, struct, sys
sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
from body import AHEAD, BODIES, DIGITS, LEFT, UP, add, build, cross, dot, mul, round_, sub, unit

def in_file(v): return (v[0], v[2], -v[1])        # a GLB has y up

def parents():
    out = {"pelvis": None, "belly": "pelvis", "chest": "belly", "neck": "chest", "head": "neck", "seat l": "pelvis", "seat r": "pelvis"}
    for s in "lr":
        for part, above in (("shoulder", "chest"), ("upper arm", "shoulder"), ("forearm", "upper arm"), ("hand", "forearm"), ("thigh", "pelvis"), ("shin", "thigh"), ("foot", "shin"), ("toes", "foot")):
            out[f"{part} {s}"] = above if above in ("chest", "pelvis") else f"{above} {s}"
        for digit in DIGITS:
            for k in range(1, 3 if digit == "thumb" else 4): out[f"{digit} {k} {s}"] = f"{digit} {k - 1} {s}" if k > 1 else f"hand {s}"
    return out

def toward(d, goal):
    """The axis about which d turns toward goal."""
    return unit(cross(d, goal))

def angles(at):
    """Joint: [(angle, axis, from, to, what more of it does)], the neutral pose being 0. In this order the first is applied last."""
    spine = lambda bend, side, twist: [("bend", toward(UP, AHEAD), *bend, "leans ahead"), ("side", toward(UP, LEFT), *side, "leans to their left"),
                                       ("twist", UP, *twist, "turns to their left")]
    out = {"pelvis": spine((-180, 180), (-180, 180), (-180, 180)),          # the whole body with it
           "belly": spine((-20, 30), (-15, 15), (-8, 8)), "chest": spine((-20, 30), (-18, 18), (-30, 30)),
           "neck": spine((-25, 25), (-20, 20), (-30, 30)), "head": spine((-25, 25), (-20, 20), (-45, 45))}
    for name, s in (("l", 1), ("r", -1)):
        p = lambda part: at[f"{part} {name}"]
        out_, in_ = mul(LEFT, s), mul(LEFT, -s)
        arm, fore = unit(sub(p("forearm"), p("upper arm"))), unit(sub(p("hand"), p("forearm")))
        thigh, shin = unit(sub(p("shin"), p("thigh"))), unit(sub(p("foot"), p("shin")))
        out[f"shoulder {name}"] = [("raise", toward(out_, UP), -5, 14, "shrugs"), ("forward", toward(out_, AHEAD), -15, 20, "comes ahead")]
        out[f"upper arm {name}"] = [("bend", toward(arm, AHEAD), -50, 170, "swings ahead and up"), ("side", toward(arm, out_), -25, 120, "rises sideways"),
                                    ("twist", mul(arm, -s), -80, 80, "turns outward")]
        out[f"forearm {name}"] = [("bend", toward(fore, AHEAD), 0, 145, "bends the elbow"), ("twist", mul(fore, -s), -80, 90, "turns the palm ahead")]
        out[f"hand {name}"] = [("bend", toward(fore, in_), -65, 75, "bends to the palm"), ("side", toward(fore, AHEAD), -30, 20, "bends to the thumb")]
        for digit in DIGITS[1:]:
            out[f"{digit} 1 {name}"] = [("bend", toward(fore, in_), -15, 90, "closes"), ("side", toward(fore, AHEAD), -12, 12, "spreads to the thumb")]
            out[f"{digit} 2 {name}"] = [("bend", toward(fore, in_), 0, 105, "closes")]
            out[f"{digit} 3 {name}"] = [("bend", toward(fore, in_), 0, 75, "closes")]
        thumb = unit(sub(p("thumb 2"), p("thumb 1")))
        out[f"thumb 1 {name}"] = [("across", toward(thumb, in_), -15, 65, "comes before the palm"), ("bend", toward(thumb, fore), -20, 40, "closes to the fingers")]
        out[f"thumb 2 {name}"] = [("bend", toward(thumb, unit(add(in_, fore))), -10, 75, "closes")]
        out[f"thigh {name}"] = [("bend", toward(thigh, AHEAD), -25, 125, "swings ahead and up"), ("side", toward(thigh, out_), -25, 60, "opens sideways"),
                                ("twist", mul(thigh, -s), -35, 45, "turns the knee outward")]
        out[f"shin {name}"] = [("bend", toward(shin, mul(AHEAD, -1)), 0, 145, "bends the knee")]
        out[f"foot {name}"] = [("bend", toward(AHEAD, mul(UP, -1)), -25, 50, "points the toes"), ("side", toward(out_, UP), -15, 25, "lifts the outer edge"),
                               ("twist", toward(AHEAD, out_), -20, 20, "turns the toes outward")]
        out[f"toes {name}"] = [("bend", toward(AHEAD, UP), -20, 45, "lifts the toes")]
    return out

# A buttock has no angles of its own: it follows the thigh. Standing and walking it stays; as they sit down it goes under with the thigh and flattens: size along x, y, z of the file, before it is turned.
SEAT = {"angle": "bend", "from": 60, "to": 90, "turn": 40, "scale": [1.08, .80, .74]}

def hand(index, middle, ring, little, thumb):
    """A grip: how far the three joints of each finger bend; the thumb: across, bend, and its tip's bend."""
    out = {f"{d} {k}": {"bend": b} for d, bends in zip(DIGITS[1:], (index, middle, ring, little)) for k, b in enumerate(bends, 1)}
    return out | {"thumb 1": {"across": thumb[0], "bend": thumb[1]}, "thumb 2": {"bend": thumb[2]}}

# The two that hold something are what wrapped() of mannequin.py finds, the fingertips and the thumb touching it.
GRIPS = {
    "relaxed": (hand((12, 20, 10), (17, 26, 14), (22, 30, 16), (26, 32, 18), (12, 20, 15)), "hanging loose"),
    "flat":    (hand((0, 0, 0), (0, 0, 0), (0, 0, 0), (0, 0, 0), (0, 32, 0)), "stretched: leaning on a table, waving, a slap"),
    "fist":    (hand((82, 100, 62), (84, 102, 62), (86, 102, 62), (88, 100, 62), (33, 30, 60)), "closed, the thumb before the fingers"),
    "points":  (hand((0, 4, 2), (84, 102, 62), (86, 102, 62), (88, 100, 62), (33, 30, 60)), "the index finger out"),
    "holds":   (hand((25, 22, 15), (24, 22, 14), (22, 20, 14), (19, 17, 11), (-5, 25, 0)), "round something wide, 12 to 15 cm across: a jar, a ball; the palm flat against it"),
    "grips":   (hand((55, 50, 33), (55, 50, 33), (49, 45, 30), (42, 38, 26), (65, 20, 75)), "round something thin, 3 to 5 cm across: a handle, a rail, a glass"),
}

LICENCE = "CC0 1.0, public domain: https://creativecommons.org/publicdomain/zero/1.0/"

def save(parts, at, path, name):
    above = parents()
    assert set(above) == set(parts) == set(at), set(above) ^ set(parts) | set(above) ^ set(at)
    order = list(above)
    data, meshes, views, accessors = bytearray(), [], [], []
    nodes = [{"name": name, "children": [1]}]
    for part in order:
        origin, primitives = at[part], []
        for g in ([round_(t) for t in g] for g in parts[part]):
            use = {}
            for what, points in (("POSITION", [in_file(sub(p, origin)) for t in g for p, _ in t]), ("NORMAL", [in_file(n) for t in g for _, n in t])):
                views.append({"buffer": 0, "byteOffset": len(data), "byteLength": 12 * len(points)})
                accessors.append({"bufferView": len(views) - 1, "componentType": 5126, "count": len(points), "type": "VEC3",
                                  "min": [min(c) for c in zip(*points)], "max": [max(c) for c in zip(*points)]})
                data += b"".join(struct.pack("<3f", *p) for p in points)
                use[what] = len(accessors) - 1
            primitives.append({"attributes": use})
        node = {"name": part, "mesh": len(meshes), "translation": [round(c, 6) for c in in_file(sub(origin, at[above[part]]) if above[part] else origin)]}
        below = [order.index(n) + 1 for n in order if above[n] == part]
        if below: node["children"] = below
        nodes.append(node); meshes.append({"primitives": primitives})
    text = json.dumps({"asset": {"version": "2.0", "generator": "mcp/mannequin-source/skeleton.py; do not edit", "copyright": LICENCE}, "scene": 0, "scenes": [{"nodes": [0]}], "nodes": nodes, "meshes": meshes,
                       "accessors": accessors, "bufferViews": views, "buffers": [{"byteLength": len(data)}]}).encode()
    text += b" " * (-len(text) % 4)
    pathlib.Path(path).write_bytes(struct.pack("<5I", 0x46546C67, 2, 28 + len(text) + len(data), len(text), 0x4E4F534A) + text + struct.pack("<2I", len(data), 0x004E4942) + data)

if __name__ == "__main__":
    folder = pathlib.Path(sys.argv[-1]); folder.mkdir(exist_ok=True)
    for body, sizes in BODIES.items():
        file = folder / f"mannequin-{body.replace(' ', '-')}"
        parts, at = build(sizes)
        save(parts, at, file.with_suffix(".glb"), body.capitalize())
        turns = angles(at)
        joints = {n: {"parent": above, "angles": [{"name": a, "axis": [round(c, 6) for c in in_file(axis)], "from": low, "to": high, "more": more} for a, axis, low, high, more in turns.get(n, [])]}
                  for n, above in parents().items()}
        for s in "lr": joints[f"seat {s}"]["follows"] = {"joint": f"thigh {s}", "angle": SEAT["angle"], "from": SEAT["from"], "to": SEAT["to"],
                                                         "axis": [round(c, 6) for c in in_file(LEFT)], "turn": -SEAT["turn"], "scale": SEAT["scale"]}
        lines = ",\n".join(f"  {json.dumps(n)}: {json.dumps(j)}" for n, j in joints.items())
        file.with_suffix(".json").write_bytes(('{"generated": "by mcp/mannequin-source/skeleton.py; do not edit",\n "licence": ' + json.dumps(LICENCE) + ',\n "units": "metres and degrees; the axes are the file\'s: x to their left, y up, z ahead",\n "height": ' + str(sizes["height"]) + ',\n "joints": {\n' + lines + '\n },\n "grips": {\n' + ",\n".join(f"  {json.dumps(n)}: {json.dumps({'for': what, 'angles': a})}" for n, (a, what) in GRIPS.items()) + "\n }}\n").encode())
        print(f"SKELETON {body}: parts", len(parts), "angles", sum(map(len, turns.values())), "triangles", sum(len(g) for q in parts.values() for g in q))
