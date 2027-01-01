"""Simple solids for a 3D scene of Platemaker, and a GLB file written and read with nothing but Python. People: mannequin.py, beside this.
For an AI assistant (its tool scene_guide tells how): import it, in Blender's Python too. The scene at the end is an example, made by
python scene_example.py <folder>/kitchen.glb"""
import json, math, os, struct, sys

things = {}   # a thing's name: its pieces, each a list of triangles, each three (corner, normal). Metres, z up, as Platemaker tells them.
extras = {}   # a thing's name: what its node in the file keeps beside, for a script to read again; {"kind": "character"} makes it a character, {"light": True} a light

def sub(a, b): return tuple(p - q for p, q in zip(a, b))
def cross(a, b): return (a[1]*b[2] - a[2]*b[1], a[2]*b[0] - a[0]*b[2], a[0]*b[1] - a[1]*b[0])
def unit(a): n = math.hypot(*a) or 1; return tuple(p / n for p in a)

def piece(name):
    """What is added to the thing from here on is a piece of its own: where two pieces of a round surface meet, a line is drawn."""
    things.setdefault(name, []).append([])

def add(name, *triangles):
    things.setdefault(name, [[]])[-1].extend(triangles)

def flat(name, *corners):
    """A flat face, its corners in order round it."""
    n = unit(cross(sub(corners[1], corners[0]), sub(corners[2], corners[0])))
    for b, c in zip(corners[1:], corners[2:]):
        add(name, [(corners[0], n), (b, n), (c, n)])

def box(name, low, high):
    (a, b, c), (x, y, z) = low, high
    for f in (((a,b,c),(a,y,c),(x,y,c),(x,b,c)), ((a,b,z),(x,b,z),(x,y,z),(a,y,z)), ((a,b,c),(x,b,c),(x,b,z),(a,b,z)),
              ((x,b,c),(x,y,c),(x,y,z),(x,b,z)), ((x,y,c),(a,y,c),(a,y,z),(x,y,z)), ((a,y,c),(a,b,c),(a,b,z),(a,y,z))):
        flat(name, *f)

def egg(name, a, b, wide, deep=None, round_=16, along=10):
    """A smooth solid from a to b, wide across and deep front to back: a limb, a head, a chest."""
    axis, long = unit(sub(b, a)), math.dist(a, b)
    side = unit(cross(axis, (0, 1, 0) if abs(axis[1]) < 0.9 else (0, 0, 1))); front = cross(side, axis)
    def at(i, j):
        t, u = math.pi * i / along, 2 * math.pi * j / round_
        r, p, q = math.sin(t) ** 0.6, math.cos(u), math.sin(u)
        l = (1 - math.cos(t)) / 2
        spot = tuple(a[k] + axis[k]*long*l + side[k]*r*p*wide/2 + front[k]*r*q*(deep or wide)/2 for k in range(3))
        return spot, unit(tuple(side[k]*math.sin(t)*p/wide + front[k]*math.sin(t)*q/(deep or wide) - axis[k]*math.cos(t)/long for k in range(3)))
    for i in range(along):
        for j in range(round_):
            p, q, r, s = at(i, j), at(i + 1, j), at(i + 1, j + 1), at(i, j + 1)
            add(name, [p, q, r], [p, r, s])

def cylinder(name, a, b, radius, round_=32):
    """A jar, a glass, a rail, a post: from the middle of one end to the middle of the other."""
    axis = unit(sub(b, a)); side = unit(cross(axis, (0, 1, 0) if abs(axis[1]) < 0.9 else (0, 0, 1))); front = cross(side, axis)
    ways = [tuple(p*math.cos(u) + q*math.sin(u) for p, q in zip(side, front)) for u in (2 * math.pi * j / round_ for j in range(round_))]
    def ring(middle): return [tuple(c + radius * n for c, n in zip(middle, way)) for way in ways]
    low, high = ring(a), ring(b)
    for j in range(round_):
        k = (j + 1) % round_; p, q, r, s = (low[j], ways[j]), (low[k], ways[k]), (high[k], ways[k]), (high[j], ways[j])
        add(name, [p, q, r], [p, r, s])
    flat(name, *reversed(low)); flat(name, *high)

def save(path):
    data, nodes, meshes, views, accessors = bytearray(), [], [], [], []
    for name, pieces in things.items():
        nodes.append({"name": name, "mesh": len(meshes)} | ({"extras": extras[name]} if name in extras else {})); meshes.append({"primitives": []})
        for triangles in filter(None, pieces):
            use = {}
            for what, which in (("POSITION", 0), ("NORMAL", 1)):
                points = [(p[which][0], p[which][2], -p[which][1]) for t in triangles for p in t]   # a GLB has y up
                views.append({"buffer": 0, "byteOffset": len(data), "byteLength": 12 * len(points)})
                accessors.append({"bufferView": len(views) - 1, "componentType": 5126, "count": len(points), "type": "VEC3",
                                  "min": [min(c) for c in zip(*points)], "max": [max(c) for c in zip(*points)]})
                data += b"".join(struct.pack("<3f", *p) for p in points)
                use[what] = len(accessors) - 1
            meshes[-1]["primitives"].append({"attributes": use})
    head = json.dumps({"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": list(range(len(nodes)))}], "nodes": nodes, "meshes": meshes,
                       "accessors": accessors, "bufferViews": views, "buffers": [{"byteLength": len(data)}]}).encode()
    head += b" " * (-len(head) % 4)
    os.makedirs(os.path.dirname(path) or ".", exist_ok=True)
    with open(path, "wb") as f:
        f.write(struct.pack("<5I", 0x46546C67, 2, 28 + len(head) + len(data), len(head), 0x4E4F534A) + head + struct.pack("<2I", len(data), 0x004E4942) + data)

def read_glb(path):
    """What a GLB file says of itself, and what gives the values of one of its accessors."""
    with open(path, "rb") as f: raw = f.read()
    n = struct.unpack_from("<I", raw, 12)[0]; g, data = json.loads(raw[20:20 + n]), raw[28 + n:]
    def values(i, kinds):
        a = g["accessors"][i]; kind = kinds.get(a["componentType"])
        if not kind or "bufferView" not in a: raise ValueError(f"{path} is compressed: export it plain")
        v = g["bufferViews"][a["bufferView"]]; form = "<" + kind; step = v.get("byteStride") or struct.calcsize(form); start = v.get("byteOffset", 0) + a.get("byteOffset", 0)
        return [struct.unpack_from(form, data, start + k * step) for k in range(a["count"])]
    return g, values

def load(path):
    """Adds the things of a GLB file: a room made with Sculta, or a scene made before. things.pop("Mara@sits") then takes one of them out."""
    g, values = read_glb(path); nodes = g["nodes"]
    def up(v): return v[0], -v[2], v[1]
    def move(m, v, place=1): return tuple(m[0][k]*v[0] + m[1][k]*v[1] + m[2][k]*v[2] + place*m[3][k] for k in range(3))      # m: three axes and a place
    def below(m, node):
        if "matrix" in node: own = [node["matrix"][k:k + 3] for k in (0, 4, 8, 12)]
        else:
            x, y, z, w = node.get("rotation", (0, 0, 0, 1)); turned = (1-2*(y*y+z*z), 2*(x*y+w*z), 2*(x*z-w*y)), (2*(x*y-w*z), 1-2*(x*x+z*z), 2*(y*z+w*x)), (2*(x*z+w*y), 2*(y*z-w*x), 1-2*(x*x+y*y))
            own = [tuple(c * k for c in axis) for axis, k in zip(turned, node.get("scale", (1, 1, 1)))] + [node.get("translation", (0, 0, 0))]
        return [move(m, axis, 0) for axis in own[:3]] + [move(m, own[3])]
    def take(i, above, name):
        node = nodes[i]; m = below(above, node); across = [cross(m[1], m[2]), cross(m[2], m[0]), cross(m[0], m[1]), (0, 0, 0)]      # what keeps a normal square to a stretched face
        way = -1 if sum(p * q for p, q in zip(m[0], across[0])) < 0 else 1
        for p in g["meshes"][node["mesh"]]["primitives"] if "mesh" in node else ():
            if p.get("mode", 4) != 4: continue
            spots = [up(move(m, v)) for v in values(p["attributes"]["POSITION"], {5126: "3f"})]
            turned = [up(unit(move(across, v)) if way > 0 else unit(sub((0, 0, 0), move(across, v)))) for v in values(p["attributes"]["NORMAL"], {5126: "3f"})] if "NORMAL" in p["attributes"] else None
            order = [k for k, in values(p["indices"], {5121: "B", 5123: "H", 5125: "I"})] if "indices" in p else range(len(spots))
            piece(name)
            for t in zip(order[0::3], order[1::3], order[2::3]):
                if turned: add(name, [(spots[k], turned[k]) for k in t])
                else: flat(name, *(spots[k] for k in t))
        for c in node.get("children", ()): take(c, m, name)
    top, m = [(i, [(1, 0, 0), (0, 1, 0), (0, 0, 1), (0, 0, 0)]) for i in g["scenes"][g.get("scene", 0)]["nodes"]], None
    while len(top) == 1 and "mesh" not in nodes[top[0][0]] and len(nodes[top[0][0]].get("children", ())) > 1:      # a node round the whole scene is no thing
        i, m = top[0]; top = [(c, below(m, nodes[i])) for c in nodes[i]["children"]]
    for i, m in top:
        name = nodes[i].get("name") or f"thing {i}"; take(i, m, name)
        if "extras" in nodes[i]: extras[name] = nodes[i]["extras"]

def into_blender():
    """In Blender: the things made so far become objects of its scene, to be exported with what else is there."""
    import bpy
    for name, pieces in things.items():
        mesh, triangles = bpy.data.meshes.new(name), [t for p in pieces for t in p]
        mesh.from_pydata([p for t in triangles for p, _ in t], [], [(i, i + 1, i + 2) for i in range(0, 3 * len(triangles), 3)])
        mesh.normals_split_custom_set([n for t in triangles for _, n in t])
        if len(pieces) > 1:   # a GLB keeps apart what is of different materials, and nothing else
            for k in range(len(pieces)): mesh.materials.append(bpy.data.materials.get(f"piece {k}") or bpy.data.materials.new(f"piece {k}"))
            mesh.polygons.foreach_set("material_index", [k for k, p in enumerate(pieces) for _ in p])
        thing = bpy.data.objects.new(name, mesh); bpy.context.collection.objects.link(thing)
        for key, value in extras.get(name, {}).items(): thing[key] = value   # written with export_extras=True

def camera(stands, looks_at):
    """The attributes of a scene element that looks from one point at another."""
    x, y, z = sub(looks_at, stands)
    return 'at="%g %g %g" yaw="%g" pitch="%g"' % (*(round(c, 3) + 0 for c in stands), round(math.degrees(math.atan2(x, y)), 1) + 0, round(math.degrees(math.atan2(z, math.hypot(x, y))), 1) + 0)

def shot(point, faces, wide, side=0, above=0, takes_in=40):
    """The attributes of a scene element that has a point in the middle of its frame, from the front of somebody who faces that way.
    wide: how many metres of the world the frame is to show across, there. side: degrees round to their left, -90 their right, 180 behind them; above: degrees up, below 0 from below."""
    yaw, up, far = math.radians(faces - side), math.radians(above), wide / 2 / math.tan(math.radians(takes_in / 2))
    way = math.sin(yaw) * math.cos(up), math.cos(yaw) * math.cos(up), math.sin(up)
    return camera(tuple(p + far * w for p, w in zip(point, way)), point) + ' takes-in="%g"' % takes_in

if __name__ == "__main__":
    # The scene itself: a room 4 by 3, seen from the front, where y is lowest.
    from scene_example import *   # what mannequin adds to is the module's, not this program's own
    from mannequin import *
    box("floor", (0, 0, -.1), (4, 3, 0))
    box("back wall", (0, 3, 0), (4, 3.1, 2.6))
    box("left wall", (-.1, 0, 0), (0, 3, 2.6))
    box("table", (1, 1.6, .71), (2.4, 2.3, .75))
    for x in (1.05, 2.3):
        for y in (1.65, 2.2):
            box("table", (x, y, 0), (x + .05, y + .05, .71))   # one thing of many parts: the same name
    box("stool", (1.5, 1.0, .36), (1.86, 1.36, .40))
    box("stool", (1.64, 1.14, 0), (1.72, 1.22, .36))
    cylinder("cord", (1.7, 1.95, 1.9), (1.7, 1.95, 2.6), .01)
    cylinder("lamp", (1.7, 1.95, 1.72), (1.7, 1.95, 1.9), .14); extras["lamp"] = {"light": True}   # it shines from its middle: the cord is no part of it
    cylinder("jar", (1.86, 1.72, .75), (1.86, 1.72, .95), .05)
    leans = POSES["sits"] | {"belly": {"bend": 10}, "chest": {"bend": 10}, "neck": {"bend": -8}}
    mara = figure("Mara@sits", leans, (1.68, 1.18), 0,           # at the table, her back to the front; one hand on it, the other round the jar
                  contact={"hand l": against((1.48, 1.68, .75), (0, 0, -1)), "hand r": around((1.86, 1.72, .86), .05)})
    figure("Mara@stands", POSES["stands"], (3.2, 1.2), -90)      # beside it, looking to the left
    save(sys.argv[1])   # the file, in the folder the scenes tool tells
    print("Mara, close:", shot(mara["head"], 0, .8, side=-40))   # 0.8 m across: head and shoulders
