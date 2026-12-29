"""Simple solids and people for a 3D scene of Platemaker, and a GLB file written with nothing but Python.
For an AI assistant (its tool scene_guide tells how): import it, in Blender's Python too. The scene at the end is an example, made by
python scene_example.py <folder>/kitchen.glb"""
import json, math, os, struct, sys

things = {}   # a thing's name: its pieces, each a list of triangles, each three (corner, normal). Metres, z up, as Platemaker tells them.
extras = {}   # a thing's name: what its node in the file keeps beside, for a script to read again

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

# Where a person's joints are, 1.7 tall: to the right, ahead, up. "l" is the left one, "r" the right one.
STANDS = {"hip": (0, 0, .92), "neck": (0, 0, 1.42), "head": (0, .02, 1.70),
          "elbow l": (-.24, -.03, 1.12), "wrist l": (-.25, .06, .88), "elbow r": (.24, -.03, 1.12), "wrist r": (.25, .06, .88),
          "knee l": (-.10, .02, .49), "ankle l": (-.11, -.02, .08), "knee r": (.10, .02, .49), "ankle r": (.12, -.02, .08)}
SITS = {"hip": (0, 0, .55), "neck": (0, .04, 1.05), "head": (0, .08, 1.33),
        "elbow l": (-.25, .08, .78), "wrist l": (-.18, .32, .80), "elbow r": (.25, .08, .78), "wrist r": (.18, .32, .80),
        "knee l": (-.11, .42, .52), "ankle l": (-.12, .40, .08), "knee r": (.11, .42, .52), "ankle r": (.12, .44, .08)}

def person(name, x, y, faces, joints):
    """Somebody whose feet are at x, y, looking the way a camera of that yaw does: 0 along y, 90 along x."""
    c, s = math.cos(math.radians(faces)), math.sin(math.radians(faces))
    def put(p, right=0, ahead=0, up=0): r, a = p[0] + right, p[1] + ahead; return (x + r*c + a*s, y - r*s + a*c, p[2] + up)
    j = joints
    egg(name, put(j["hip"], up=-.10), put(j["hip"], up=.18), .32, .22)
    egg(name, put(j["hip"], up=.08), put(j["neck"], up=.02), .36, .23)
    egg(name, put(j["neck"], up=-.08), put(j["head"], up=-.12), .11)
    egg(name, put(j["head"], up=-.25), put(j["head"]), .17, .20)
    egg(name, put(j["head"], ahead=.08, up=-.13), put(j["head"], ahead=.14, up=-.15), .04)   # the nose
    for k, way in (("l", -1), ("r", 1)):
        shoulder = put(j["neck"], right=way*.18, up=-.05)
        egg(name, shoulder, put(j["elbow " + k]), .10)
        egg(name, put(j["elbow " + k]), put(j["wrist " + k]), .08)
        egg(name, put(j["wrist " + k]), put(j["wrist " + k], ahead=.12, up=-.08), .08, .05)
        egg(name, put(j["hip"], right=way*.09), put(j["knee " + k]), .16)
        egg(name, put(j["knee " + k]), put(j["ankle " + k]), .11)
        egg(name, put(j["ankle " + k], ahead=-.06, up=-.03), put(j["ankle " + k], ahead=.20, up=-.05), .09, .07)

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
    return 'at="%g %g %g" yaw="%.1f" pitch="%.1f"' % (*stands, math.degrees(math.atan2(x, y)), math.degrees(math.atan2(z, math.hypot(x, y))))

if __name__ == "__main__":
    # The scene itself: a room 4 by 3, seen from the front, where y is lowest.
    box("floor", (0, 0, -.1), (4, 3, 0))
    box("back wall", (0, 3, 0), (4, 3.1, 2.6))
    box("left wall", (-.1, 0, 0), (0, 3, 2.6))
    box("table", (1, 1.6, .71), (2.4, 2.3, .75))
    for x in (1.05, 2.3):
        for y in (1.65, 2.2):
            box("table", (x, y, 0), (x + .05, y + .05, .71))   # one thing of many parts: the same name
    box("stool", (1.5, 1.0, .41), (1.86, 1.36, .45))
    box("stool", (1.64, 1.14, 0), (1.72, 1.22, .41))
    person("Mara@sits", 1.68, 1.2, 0, SITS)        # at the table, her back to the front
    person("Mara@stands", 3.2, 1.2, -90, STANDS)   # beside it, looking to the left
    save(sys.argv[1])   # the file, in the folder the scenes tool tells
    print("Mara's face:", camera((2.6, 1.9, 1.3), (1.68, 1.28, 1.2)))
