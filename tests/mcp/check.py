"""Scripted checks of Platemaker's MCP tools, no model: each tool called as a client would, on a fresh copy of the
demo, and what it changed read back. Exits 1 if any check fails.

Usage: python -I tests/mcp/check.py --exe <build>/Platemaker.exe [--work DIR]
"""
import base64
import json
import math
import os
import re
import shutil
import struct
import subprocess
import sys
import time
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))   # python -I leaves the script's folder out
import mcptest  # noqa: E402

PROJECT = "Chapter 01"
#! Placements are fractions of the strip's width, written back through doubles: equal within this.
PLACE_EPSILON = 1e-6
#! A balloon made centred on a point is centred by its bubble, its drawing a stroke's width larger: within this.
CENTRE_TOLERANCE = 0.02
#! What the library gives a new output profile (JpegOptions, PngOptions, WebpOptions), as its editor shows it.
NEW_PROFILE = {"spinBoxJpegQuality": "90", "spinBoxPngCompression": "6", "spinBoxWebpQuality": "80",
               "spinBoxWebpEffort": "4", "spinBoxTargetWidth": "800", "spinBoxSliceHeight": "1280"}
#! A hand of the mannequin that holds something is nearer to it than this and no deeper in it, in metres; a sole so near its floor.
TOUCHES = 0.0015
#! What a picture's answer says of a place, in per cent of the frame, may be off by so much: it counts in coarse steps.
OFF_CENTRE = 6
#! How tall each body of the mannequin is, in metres.
BODIES = {"woman": 1.67, "man": 1.8, "teen girl": 1.6, "teen boy": 1.7, "child": 1.22}
#! What people do in the scene the mannequin's check makes. The jar and the step are only numbers: what is measured is where the hands and soles are.
PEOPLE = """
import sys; sys.path.insert(0, sys.argv[1])
from scene_example import *
from mannequin import *
elbows = {"upper arm": {"bend": 25, "side": 25}, "forearm": {"bend": 80}}
cylinder("jar", (1.6, 1.75, 1), (1.6, 1.75, 1.2), .075)
figure("Mara@holds", POSES["stands"] | elbows, (1.6, 2.05), 180, contact={"hand l": around((1.6, 1.75, 1.1), .075)})
figure("Łucja", POSES["stands"] | {"thigh r": {"bend": 60}, "shin r": {"bend": 60}}, (3.3, 0, .5), 90, tall=1.85, contact={"foot r": against((3.68, -.12, .7), (0, 0, -1)), "foot l": "floor"})
for k, name in enumerate(POSES): figure(name, POSES[name], (k, 5))
for k, (body, tall) in enumerate(eval(sys.argv[4]).items()): figure("body " + body, elbows, (2 * k, 8), 180, body=body, contact={"hand r": around((2 * k - .09 * tall, 8 - .19 * tall, .65 * tall), .04)})
save(sys.argv[2])
print(shot((1.6, 1.75, 1.1), 180, .5))
for wrong in (lambda: figure("a", {"forearm l": {"bend": 160}}, (0, 0)), lambda: figure("a", {"elbow": {"bend": 1}}, (0, 0)), lambda: figure("a", {"shin": {"twist": 1}}, (0, 0)),
              lambda: figure("a", {}, (0, 0), contact={"hand l": around((3, 0, 1), .04)}), lambda: figure("a", {}, (0, 0), contact={"foot l": around((0, 0, 0), .04)}), lambda: figure("a", {"pelvis": {"bend": -90}, "upper arm": {"bend": -50}}, (0, 0)),
              lambda: grip("claw"), lambda: figure("a", {}, (0, 0), body="giant")):
    try: wrong(); print("taken")
    except ValueError as e: print("refused:", e)
things.clear(); extras.clear()
load(sys.argv[2])
for name, how in kept(sys.argv[2]).items(): things.pop(name); figure(name, **how)      # as they were, from what the file keeps
save(sys.argv[3])
"""
failures = []
#! A script written ahead of the art: one page, its texts bound to nothing yet, said in a panel.
SCRIPT = ('<?xml version="1.0" encoding="UTF-8"?>\n<script xmlns="https://github.com/ShadobaDev/Platemaker-qt/script">'
          '<page><panel>A and B at the corner.</panel><text speaker="A">Hey!</text><text speaker="A">Over here.</text><text speaker="B">Who?</text></page>'
          '</script>')
#! A censor as the program writes one: its shape drawn hidden, under the class the library shows.
CENSOR_SVG = ('<svg xmlns="http://www.w3.org/2000/svg" width="1600" height="900">'
              '<g class="platemaker-coverage" opacity="0"><rect width="1600" height="900" fill="black"/></g></svg>')
CENSOR = {"uid": "ov-censor", "sha256": "", "xFrac": 0.1, "yFrac": 0.1, "wFrac": 0.8, "enabled": True,
          "blend": "Normal", "role": "Censor", "censor": "Pixelate", "censorSizeFrac": 0.06}


def glb(boxes):
    """A GLB file of blocks: name -> (lowest corner, highest corner), in metres, z up as Platemaker tells them."""
    corners, nodes, meshes, views, accessors = b"", [], [], [], []
    for name, (low, high) in boxes.items():
        # Six faces of two triangles; a GLB has y up, so its (x, y, z) is Platemaker's (x, -z, y) read back.
        points = [(low[0] if x == 0 else high[0], low[1] if y == 0 else high[1], low[2] if z == 0 else high[2])
                  for x, y, z in ((0, 0, 0), (1, 0, 0), (1, 1, 0), (0, 1, 0), (0, 0, 1), (1, 0, 1), (1, 1, 1), (0, 1, 1))]
        faces = ((0, 3, 2, 1), (4, 5, 6, 7), (0, 1, 5, 4), (1, 2, 6, 5), (2, 3, 7, 6), (3, 0, 4, 7))
        data = b"".join(struct.pack("<3f", points[i][0], points[i][2], -points[i][1])
                        for f in faces for i in (f[0], f[1], f[2], f[0], f[2], f[3]))
        views.append({"buffer": 0, "byteOffset": len(corners), "byteLength": len(data)})
        accessors.append({"bufferView": len(views) - 1, "componentType": 5126, "count": len(data) // 12, "type": "VEC3",
                          "min": [low[0], low[2], -high[1]], "max": [high[0], high[2], -low[1]]})
        meshes.append({"primitives": [{"attributes": {"POSITION": len(accessors) - 1}}]})
        nodes.append({"name": name, "mesh": len(meshes) - 1})
        corners += data
    head = json.dumps({"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": list(range(len(nodes)))}], "nodes": nodes,
                       "meshes": meshes, "accessors": accessors, "bufferViews": views, "buffers": [{"byteLength": len(corners)}]}).encode()
    head += b" " * (-len(head) % 4)
    body = struct.pack("<II", len(head), 0x4E4F534A) + head + struct.pack("<II", len(corners), 0x004E4942) + corners
    return struct.pack("<III", 0x46546C67, 2, 12 + len(body)) + body


def crowd(triangles, times):
    """A GLB file of one mesh of so many @p triangles, there so many @p times: a small file of a large scene."""
    points = struct.pack("<9f", 0, 0, 0, 1, 0, 0, 0, 1, 0) * triangles
    head = json.dumps({"asset": {"version": "2.0"}, "scene": 0, "scenes": [{"nodes": list(range(times))}], "nodes": [{"mesh": 0}] * times,
                       "meshes": [{"primitives": [{"attributes": {"POSITION": 0}}]}], "buffers": [{"byteLength": len(points)}],
                       "accessors": [{"bufferView": 0, "componentType": 5126, "count": 3 * triangles, "type": "VEC3", "min": [0, 0, 0], "max": [1, 1, 0]}],
                       "bufferViews": [{"buffer": 0, "byteLength": len(points)}]}).encode()
    head += b" " * (-len(head) % 4)
    body = struct.pack("<II", len(head), 0x4E4F534A) + head + struct.pack("<II", len(points), 0x004E4942) + points
    return struct.pack("<III", 0x46546C67, 2, 12 + len(body)) + body


def check(ok, what, detail=""):
    print(("PASS " if ok else "FAIL ") + what + (f" ({detail})" if detail and not ok else ""))
    if not ok:
        failures.append(what)


def close(a, b):
    return abs(a - b) <= PLACE_EPSILON


def outline(bridge):
    return json.loads(bridge.call("project", {"project": PROJECT})[0])


def objects(bridge):
    return {o["uid"]: o for page in outline(bridge)["pages"] for o in page["objects"]}


def walk(place):
    for inner in place.get("in", []) + place.get("tabs", []):
        yield inner
        yield from walk(inner)


#! Menus filled as they open, from the author's own lists: their entries are told by their text.
LISTS_OF_THE_AUTHORS = {"recentMenu", "stripEditorsMenu"}


def unnamed_and_doubled(place, path=()):
    """The places in @p place with no name, and the names given twice in one place; a tab goes by its text."""
    names = []
    for inner in place.get("in", []):
        name = inner.get("name", "")
        here = path + (name or inner.get("text", inner["kind"]),)
        if not name and place.get("name") not in LISTS_OF_THE_AUTHORS:
            yield "no name: " + "/".join(here)
        if name in names:
            yield "twice: " + "/".join(here)
        if name:
            names.append(name)
        yield from unnamed_and_doubled(inner, here)


def check_names(bridge, window):
    faults = list(unnamed_and_doubled(json.loads(bridge.call("places", {"window": window, "hidden": True})[0])))
    check(not faults, f"every place of {window} has a name of its own", faults[:10])


def windows(bridge):
    return {w.get("name") or w.get("text"): w for w in json.loads(bridge.call("places")[0])}


def check_reaching(b):
    """Going to places and pressing them: every window behind a menu's entry, its names, and out again."""
    def go(place, **more):
        text, error, _ = b.call("go_to", {"place": place, **more})
        return "" if error else text

    def press(place, **more):
        text, error, _ = b.call("press", {"place": place, **more})
        return "" if error else text

    # Wayland closes a menu no click of the author's opened: nothing to check of menus there.
    menus = not os.environ.get("QT_QPA_PLATFORM", "").startswith("wayland")
    opened = go("menuProfiles")
    if menus:
        check(opened and "menuProfiles" in windows(b), "go_to opens a menu and leaves it open")
    picture = b.call("screenshot")[2]["content"][0]
    check(picture.get("type") == "image", "screenshot draws the window with its open menu")
    for entry, window in (("actionPreferences", "PreferencesDialog"), ("actionNew_canvas_profile", "CanvasProfileDialog"),
                          ("actionNew_output_profile", "OutputProfileDialog"), ("actionManage_templates", "TemplatesDialog"),
                          ("Version", "AboutDialog")):
        go(entry, window="MainWindow")
        opened = windows(b)
        check(window in opened and "menuProfiles" not in opened, f"go_to opens {window}", list(opened))
        if window in opened:
            check_names(b, window)
        if window == "OutputProfileDialog":
            starts = {p.get("name"): p.get("value") for p in
                      walk(json.loads(b.call("places", {"window": window, "hidden": True})[0]))}
            check({name: starts.get(name) for name in NEW_PROFILE} == NEW_PROFILE,
                  "a new output profile starts from the formats' defaults", starts)
        text, error, _ = b.call("go_to", {"window": "MainWindow", "place": "menuEdit"})
        check(error and "waits for an answer" in text, f"{window} waits: the main window is out of reach", text)
        b.call("window", {"window": window, "close": True})
        check(window not in windows(b), f"window closes {window}")
    check(go("Workflow", window="MainWindow") and go("Pages", window="MainWindow"), "go_to switches a chapter's page")

    def output_profile():
        return next(p for p in walk(json.loads(b.call("places", {"window": "MainWindow"})[0]))
                    if p.get("name") == "comboBoxOutputProfile")
    was = output_profile()
    for option in (next(o for o in was["options"] if o.endswith("(preset)") and o != was["value"]), was["value"]):
        press("comboBoxOutputProfile", window="MainWindow", value=option)
        check(output_profile()["value"] == option, f"press picks {option}, named as the map tells it", output_profile())
    text, error, _ = b.call("go_to", {"place": "actionSave_Ctrl_S"})
    check(error and "does something" in text, "go_to does not press what changes something", text)

    part = b.call("screenshot", {"place": "dockWidgetWorkspace"})[2]["content"][0]
    check(part.get("type") == "image", "screenshot draws one place", part)
    if menus:
        press("listWidgetProjects", window="MainWindow", row=PROJECT, how="right")
        menu = json.loads(b.call("places", {"window": "contextMenu"})[0]) if "contextMenu" in windows(b) else {}
        check([p.get("name") for p in menu.get("in", [])], "press opens a right-click menu", menu)
        check_names(b, "contextMenu")
        check("rename" in json.dumps(menu), "a project's row is picked by the name on its tile", menu)
        b.call("window", {"window": "contextMenu", "close": True})
        press("tile-" + PROJECT, window="MainWindow", how="right")
        check("contextMenu" in windows(b), "a right-click on a tile reaches the list under it")
        press("rename", window="contextMenu")
        asked = [w for w in windows(b).values() if w.get("waits")]
        check(len(asked) == 1, "press on its entry opens what it asks", asked)
        for w in asked:
            b.call("window", {"window": w.get("name") or w["text"], "close": True})
    press("actionPreferences", window="MainWindow")
    press("assistantTab", window="PreferencesDialog")
    press("pace", value="750 ms")
    check('"value":"750 ms"' in b.call("places", {"window": "PreferencesDialog"})[0], "press sets a number")
    b.call("window", {"window": "PreferencesDialog", "close": True})
    text, _, _ = b.call("window", {"width": 1600, "height": 900})
    check("1600 by 900" in text, "window sizes the main window", text)


def slices(workspace):
    return [path.read_bytes() for path in sorted((workspace.parent / "out").rglob("output_*"))]


def check_censor(b, workspace):
    """The chapter rendered again with a censor on its first page, put into the file: no tool adds one."""
    plain = slices(workspace)
    asset = workspace.with_name("censor.svg")
    asset.write_text(CENSOR_SVG, encoding="utf-8")
    content = json.loads(workspace.read_text(encoding="utf-8"))
    chapter = content["projectItems"][0]
    chapter["stripOverlays"] = [dict(CENSOR, assetPath=asset.as_posix(),
                                     anchorInputUid=chapter["inputFiles"][0]["uid"])]
    workspace.write_text(json.dumps(content), encoding="utf-8")
    text, error, _ = b.call("workspace_open", {"path": workspace.as_posix(), "discard": True})
    check(not error, "workspace_open opens the demo again, with a censor", text)
    mcptest.rendered(b, PROJECT)
    censored = slices(workspace)
    check(len(plain) > 1 and len(censored) == len(plain) and censored[0] != plain[0] and censored[-1] == plain[-1],
          "render obscures what a censor covers, and only that", (len(plain), len(censored)))

    # Objects whose files are gone from the folder: a balloon's is made again from the workspace; one drawn elsewhere,
    # as this censor, cannot be, and is asked about before a render.
    b.call("take_control", {"application": "mcp-test"})
    text, _, _ = b.call("balloon_add", {"project": PROJECT, "page": "002.png", "text": "Still here.", "level": 0.5})
    b.call("release_control")
    balloon = text.split()[-1].rstrip(".")
    overlays = workspace.parent / "overlays"
    drawn = list(overlays.glob("*.svg"))
    check(drawn, "balloon_add writes the balloon's file")
    shutil.rmtree(overlays)
    mcptest.rendered(b, PROJECT)
    lettered = slices(workspace)
    check(balloon in objects(b) and any(path.is_file() for path in drawn),
          "render makes a balloon's missing file again")
    check(lettered[0] == censored[0] and lettered != censored, "render draws that balloon")

    asset.unlink()
    b.call("take_control", {"application": "mcp-test"})
    b.call("text_set", {"project": PROJECT, "object": balloon, "text": "Changed."})
    b.call("release_control")
    status = mcptest.rendered(b, PROJECT)
    check("missing" in json.dumps(status) and slices(workspace) == lettered,
          "render stops when a censor's file is missing and cannot be made again", status)


def wait_for(done, seconds=30):
    """Until done(): press answers before it clicks, and what a click starts takes its time."""
    until = time.monotonic() + seconds
    while not done() and time.monotonic() < until:
        time.sleep(0.1)


def corners(path):
    """Every corner of a scene's things, z up; the script writes them where they are, no node moved."""
    raw = path.read_bytes()
    size = struct.unpack_from("<I", raw, 12)[0]
    g, data = json.loads(raw[20:20 + size]), raw[28 + size:]
    out = {}
    for node in g["nodes"]:
        for primitive in g["meshes"][node["mesh"]]["primitives"]:
            a = g["accessors"][primitive["attributes"]["POSITION"]]
            f = struct.unpack_from(f"<{3 * a['count']}f", data, g["bufferViews"][a["bufferView"]]["byteOffset"])
            out.setdefault(node["name"], []).extend(zip(f[0::3], (-z for z in f[2::3]), f[1::3]))
    return out


def check_mannequin(b, folder, scripts, guide):
    """The mannequin's script: hands and soles are where they were said to be, and what cannot be is refused."""
    first, again = folder / "example.glb", folder / "example again.glb"
    made = subprocess.run([sys.executable, "-X", "utf8", "-c", PEOPLE, str(scripts), str(first), str(again), repr(BODIES)], capture_output=True, text=True, encoding="utf-8")
    check(made.returncode == 0, "the mannequin's script runs", made.stderr)
    if made.returncode != 0:
        return
    at = corners(first)
    things = json.loads(b.call("scenes", {"file": first.name})[0]).get("things", [])
    told = {t["name"] for t in things}
    check(things and all(t.get("character", False) == (t["name"] != "jar") for t in things), "every figure is a character, and no thing is", things)
    jar = [math.hypot(x - 1.6, y - 1.75) for x, y, _ in at.pop("jar")]
    check(told - {"jar"} == {name.split("@")[0] for name in at} and "Łucja" in told, "Platemaker reads as many people as there are", told)
    gap = min(math.hypot(x - 1.6, y - 1.75) for x, y, z in at["Mara@holds"] if 1.0 < z < 1.2) - .075
    check(abs(gap) < TOUCHES, "a hand lies against what it holds, and not in it", gap)
    left, right = (min(z for x, y, z in at["Łucja"] if inside(x, y)) for inside in (lambda x, y: y > 0.02, lambda x, y: x > 3.55 and y < 0))
    check(abs(left - .5) < TOUCHES and abs(right - .7) < TOUCHES, "a sole stands on the floor, the other on a step", (left, right))
    tall = {name: max(z for _, _, z in at["body " + name]) for name in BODIES}
    check(all(abs(tall[name] - h) < TOUCHES for name, h in BODIES.items()), "every body has its own height", tall)
    gaps = {name: min(math.hypot(x - 2 * k + .09 * h, y - 8 + .19 * h) for x, y, z in at["body " + name] if abs(z - .65 * h) < .05) - .04 for k, (name, h) in enumerate(BODIES.items())}
    check(all(abs(gap) < TOUCHES for gap in gaps.values()), "every body's hand closes on what it holds", gaps)
    low = {name: min(z for _, _, z in c) for name, c in at.items() if name not in ("Mara@holds", "Łucja") and not name.startswith("body ")}
    check(low and all(abs(z) < TOUCHES for z in low.values()), "every ready pose comes down to the floor", low)
    check(all(f'"{name}"' in guide for name in low), "scene_guide names every ready pose", list(low))
    camera, *said = made.stdout.splitlines()
    told = b.call("storyboard_picture", {"project": PROJECT, "panel": 1, "scene": f'<scene file="{first.name}" {camera}/>'})[2]["content"]
    told = " ".join(c.get("text", "") for c in told)
    jar_at = re.search(r"jar \d+ %, across (\d+) to (\d+), down (\d+) to (\d+)", told)
    seen = [int(n) for n in jar_at.groups()] if jar_at else []
    check(seen and all(abs(a + z - 100) <= 2 * OFF_CENTRE for a, z in (seen[:2], seen[2:])), "shot() puts what it is aimed at in the middle", told)
    check(len(said) == 8 and all(s.startswith("refused:") for s in said), "a pose no body has, and a place out of reach, are refused", said)
    second = corners(again)
    read = [math.hypot(x - 1.6, y - 1.75) for x, y, _ in second.pop("jar")]
    check(len(read) == len(jar) and max(abs(p - q) for p, q in zip(read, jar)) < TOUCHES, "a scene read again has the things it had", (len(jar), len(read)))
    apart = max(math.dist(p, q) for name, c in at.items() for p, q in zip(c, second[name]))
    check(at.keys() == second.keys() and apart < TOUCHES, "a figure is made again from what the scene keeps", apart)
    first.unlink()
    again.unlink()


def main():
    args = mcptest.arguments(__doc__.splitlines()[0])
    workspace = mcptest.fresh_workspace(args.work)
    manifest = json.loads((mcptest.REPO / "mcp" / "tools.json").read_text(encoding="utf-8"))
    with mcptest.Instance(args.exe):
        b = mcptest.Bridge(args.exe)
        listed = [t["name"] for t in b.request("tools/list")["result"]["tools"]]
        check(listed == [t["name"] for t in manifest["tools"]], "tools/list gives the manifest's tools, in its order")

        broken = args.work / "broken" / "broken.platemaker.json"   # a file the library refuses, in a folder alone
        broken.parent.mkdir(exist_ok=True)
        broken.write_text('{"version": 3}', encoding="utf-8")
        text, error, _ = b.call("workspace_open", {"path": broken.as_posix(), "discard": True})
        check(error and "Cannot open workspace" in text, "workspace_open answers why a file is refused (no dialog)",
              text)
        beside = workspace.with_name("beside.platemaker.json")   # a second workspace in the demo's folder
        shutil.copy(workspace, beside)
        text, error, _ = b.call("workspace_open", {"path": workspace.as_posix(), "discard": True})
        check(error and "chooses the one to keep" in text, "workspace_open refuses a folder of several workspaces",
              text)
        beside.unlink()
        text, error, _ = b.call("workspace_open", {"path": workspace.as_posix(), "discard": True})
        check(not error, "workspace_open opens the demo", text)
        pages = outline(b)["pages"]
        check(len(pages) == 3 and all(p["count"] == 0 for p in pages), "the demo: 3 pages, no objects")
        check(mcptest.rendered(b, PROJECT)["last"]["rendered"] == [PROJECT], "render (anyway) renders the chapter")

        # The map: found by what the author reads.
        windows = json.loads(b.call("places")[0])
        check([w.get("name") for w in windows] == ["MainWindow"], "places gives the windows open", windows)
        places = {p.get("text"): p for p in walk(json.loads(b.call("places", {"window": "MainWindow"})[0]))}
        check(places.get("Manage profiles…", {}).get("kind") == "entry" and places["Manage profiles…"].get("name"),
              "places finds a menu's entry by its text, with its name")
        text, error, _ = b.call("places", {"window": "No such"})
        check(error and "The windows:" in text, "places says which windows there are when asked for another", text)

        text, error, _ = b.call("balloon_add", {"project": PROJECT, "page": "001.png", "text": "No."})
        check(error and "take_control" in text, "a write outside a session is refused", text)
        b.call("take_control", {"application": "mcp-test"})

        # Balloons and their tails.
        text, error, _ = b.call("balloon_add", {"project": PROJECT, "page": "001.png", "text": "Who is there?",
                                                "level": 0.5})
        uid = text.split()[-1].rstrip(".")
        check(not error and uid in objects(b), "balloon_add adds a balloon", text)
        in_front = [p["text"] for p in walk(json.loads(b.call("places", {"window": "MainWindow"})[0]))
                    if p["kind"] == "tab" and p.get("front")]
        check("Strip" in in_front and PROJECT in in_front,
              "places tells the chapter and the page in front", in_front)
        b.call("text_set", {"project": PROJECT, "object": uid, "text": "Over here!"})
        check(objects(b)[uid].get("text") == ["Over here!"], "text_set changes its words")
        before = objects(b)[uid]
        b.call("object_move", {"project": PROJECT, "objects": [uid], "dx": 0.05})
        moved = objects(b)[uid]
        check(close(moved["x"], before["x"] + 0.05) and close(moved["y"], before["y"]), "object_move moves it by dx")
        b.call("tail_set", {"project": PROJECT, "object": uid, "x": 0.1, "y": 0.1})
        tailed = objects(b)[uid]
        check(tailed.get("tails") == 1, "tail_set adds a tail")
        check(tailed["x"] < moved["x"] and tailed["y"] < moved["y"],
              "a tail up and left moves the drawing's top-left with it")
        text, error, _ = b.call("tail_set", {"project": PROJECT, "object": uid, "tail": 3, "x": 0, "y": 0})
        check(error and "has no tail 3" in text, "tail_set refuses a tail the balloon does not have", text)
        b.call("tail_set", {"project": PROJECT, "object": uid, "tail": 0, "remove": True})
        back = objects(b)[uid]
        check("tails" not in back and all(close(back[k], moved[k]) for k in ("x", "y", "w")),
              "removing the tail puts the placement back where it was")
        _, error, answer = b.call("page_picture", {"project": PROJECT, "page": "001.png"})
        check(not error and answer["content"][0].get("type") == "image", "page_picture answers a picture")

        # The script onto the strip: a page written ahead bound, a text made a balloon, another said in it too.
        # First, with no script yet, a storyboard goes on from the pages drawn.
        b.call("show", {"project": PROJECT, "view": "storyboard"})
        text, error, _ = b.call("press", {"place": "storyboardPages", "row": "Page 3"})
        check(not error, "the storyboard lists the pages drawn", text)
        text, error, _ = b.call("press", {"place": "storyboardContinue"})
        wait_for(lambda: "<panel" in b.call("script_read", {"project": PROJECT})[0])
        begun = b.call("script_read", {"project": PROJECT})[0]
        check(not error and len(re.findall(r'<page [^>]*id="', begun)) == 3 and begun.count("<panel") == 1 and begun.rindex('id="') < begun.index("<panel"),
              "Continue from here plans a panel after the last page drawn", text or begun)
        # Its page as a storyboard's, while it is bound to no page of the strip; then the script as it was.
        b.call("script_write", {"project": PROJECT, "script": SCRIPT})
        b.call("show", {"project": PROJECT, "view": "script"})
        framed = SCRIPT.replace("<panel>", '<panel height="80%" gap="10%">')
        text, _, _ = b.call("script_write", {"project": PROJECT, "script": framed})
        front = json.loads(b.call("view")[0]).get("view")
        check("1 text(s) and panel(s) added or changed" in text and "Another frame: panel 1." in text and front == "storyboard",
              "script_write tells a frame changed and shows it on the storyboard", (text, front))
        text, _, _ = b.call("script_write", {"project": PROJECT, "script": framed.replace('height="80%" gap="10%"', 'gap="10%" height="80%"')})
        check("0 text(s) and panel(s) added or changed" in text, "the order of attributes is no change", text)
        staged = framed.replace("A and B at", '<scene file="none.glb" start="low"/>A and B at')
        text, _, _ = b.call("script_write", {"project": PROJECT, "script": staged})
        check("1 text(s) and panel(s) added or changed" in text and "seen otherwise: panel 1." in text and "frame" not in text,
              "script_write tells a scene changed", text)

        # The scenes there are, what is in one, and a panel's picture: as it is, and with a scene only tried.
        folder = workspace.parent / "scenes"
        folder.mkdir(exist_ok=True)
        room = glb({"floor": ((0, 0, -0.1), (4, 3, 0)), "Mara@sits": ((1, 1, 0), (1.5, 1.5, 1.3)),
                                               "Mara@stands": ((1, 1, 0), (1.5, 1.5, 1.7))})
        (folder / "room.glb").write_bytes(room)
        (folder / "broken.glb").write_bytes(b"glTF")
        told = json.loads(b.call("scenes")[0])
        check(Path(told["folder"]) == folder and [s["file"] for s in told["scenes"]] == ["broken.glb", "room.glb"]
              and told["notThere"][0]["file"] == "none.glb" and told["notThere"][0]["shownBy"][0]["panels"] == [1],
              "scenes lists the files, and one a panel names that is not there", told)
        things = json.loads(b.call("scenes", {"file": "room.glb"})[0])["things"]
        check([t["name"] + "@" + t.get("version", "") for t in things] == ["floor@", "Mara@sits", "Mara@stands"]
              and all(abs(x - y) < 0.002 for x, y in zip(things[2]["from"] + things[2]["to"], (1, 1, 0, 1.5, 1.5, 1.7))),
              "scenes tells what is in one, z up", things)
        check(b.call("scenes", {"file": "broken.glb"})[1] and b.call("scenes", {"file": "../demo.platemaker.json"})[1],
              "scenes refuses a file that is no scene, or not in the folder")
        (folder / "room.glb").write_bytes(glb({"table": ((0, 0, 0), (1, 1, 1))}))
        check([t["name"] for t in json.loads(b.call("scenes", {"file": "room.glb"})[0])["things"]] == ["table"], "a scene written over is read again at once")
        (folder / "room.glb").write_bytes(room)
        (folder / "huge.glb").write_bytes(crowd(10_000, 2_001))
        text, error, _ = b.call("scenes", {"file": "huge.glb"})
        check(error and "has 20,010,000 triangles; the limit is 20,000,000" in text, "a scene too large is told with its size and the limit", text)
        (folder / "huge.glb").unlink()

        guide, error, _ = b.call("scene_guide")
        example = re.search(r"`([^`]*/scene_example\.py)`", guide)   # the script beside the program under test
        made = subprocess.run([sys.executable, example[1] if example else "", str(folder / "example.glb")], capture_output=True, text=True, encoding="utf-8")
        things = json.loads(b.call("scenes", {"file": "example.glb"})[0] if made.returncode == 0 else "{}").get("things", [])
        makers = re.search(r"\*\*Blender: (not found|`[^`]+`)\. Sculta: (not found|`[^`]+`)\.\*\*", guide)
        check(makers and all(m == "not found" or Path(m.strip("`")).is_file() for m in makers.groups()),
              "scene_guide tells what there is to make a scene with", makers)
        check(not error and {t.get("version") for t in things if t["name"] == "Mara"} == {"sits", "stands"},
              "the script scene_guide tells of writes a scene Platemaker reads", made.stderr or things)
        check([t["name"] for t in things if t.get("light")] == ["lamp"], "scenes tells what shines", things)
        # A line is drawn where two pieces of a thing meet, so they have to come out apart.
        code = "import sys; sys.path.insert(0, sys.argv[1]); from scene_example import *; egg('jar', (0, 0, 0), (0, 0, 1), 1); piece('jar'); egg('jar', (0, 0, 1), (0, 0, 2), 1); save(sys.argv[2])"
        made = subprocess.run([sys.executable, "-c", code, str(Path(example[1]).parent) if example else "", str(folder / "example.glb")],
                              capture_output=True, text=True, encoding="utf-8")
        raw = (folder / "example.glb").read_bytes() if made.returncode == 0 else b""
        meshes = json.loads(raw[20:20 + struct.unpack_from("<I", raw, 12)[0]])["meshes"] if raw else []
        check([len(m["primitives"]) for m in meshes] == [2], "the script keeps a thing's pieces apart", made.stderr or meshes)
        check_mannequin(b, folder, Path(example[1]).parent if example else Path(), guide)

        def picture(**arguments):
            _, error, answer = b.call("storyboard_picture", {"project": PROJECT, **arguments})
            parts = {c["type"]: c for c in answer["content"]}
            png = base64.b64decode(parts["image"]["data"]) if "image" in parts else b""
            return error, parts.get("text", {}).get("text", ""), png
        error, text, png = picture(panel=1)
        check(not error and png[:4] == b"\x89PNG" and "none.glb is not in" in text, "storyboard_picture tells a scene is not there", text)
        error, text, tried = picture(panel=1, scene='<scene file="room.glb" start="above"><version of="Mara">stands</version><hidden>piano</hidden></scene>')
        check(not error and tried != png and ' at="' in text and "start=" not in text and "only tried" in text and "Not in room.glb: piano" in text
              and "Mara@stands " in text and "Mara@sits" in text[text.index("Left out"):],
              "storyboard_picture tries a scene, gives its camera in numbers and tells what is seen", text)
        dark = picture(panel=1, scene='<scene file="room.glb" start="eye" sun="no" occlusion="60"><unlit>lamp</unlit></scene>')[1]
        check("No light reaches" in dark and "No light reaches" not in text and 'occlusion="60"' in dark and "<unlit>lamp</unlit>" in dark and "Not in room.glb: lamp" in dark,
              "storyboard_picture tells when nothing is lit, and a light that is not there", dark)
        element = text[text.index("<scene"):text.index("</scene>") + len("</scene>")]
        check(element in picture(panel=1, scene=element)[1], "the element it gives, tried, is the same camera", element)
        check(picture(panel=1)[2] == png and "none.glb" in b.call("script_read", {"project": PROJECT})[0], "a scene tried is not written")
        check(picture(panel=2)[0] and picture(panel=1, scene="room.glb")[0] and picture(panel=1, scene='<scene file="room.glb" start="close"/>')[0],
              "storyboard_picture refuses a panel there is not, and what is no scene element")
        b.call("script_write", {"project": PROJECT, "script": SCRIPT})
        text, _, _ = b.call("script_write", {"project": PROJECT, "script": SCRIPT.replace("Who?", "Who is it?")})
        front = json.loads(b.call("view")[0]).get("view")
        check("1 text(s)" in text and front == "script", "script_write shows changed words in the script", (text, front))
        b.call("script_write", {"project": PROJECT, "script": SCRIPT})
        b.call("show", {"project": PROJECT, "view": "storyboard"})
        b.call("press", {"place": "storyboardCut"})
        wait_for(lambda: ' cut="' in b.call("script_read", {"project": PROJECT})[0])
        text, error, _ = b.call("press", {"place": "storyboardMakeFiles"})
        wait_for(lambda: ' template="' in b.call("script_read", {"project": PROJECT})[0])
        made = re.findall(r' template="([^"]+)"', b.call("script_read", {"project": PROJECT})[0])
        files = [(workspace.parent / "templates" / f).read_bytes() for f in made]
        check(files and all(f[:4] == b"8BPS" and b"Guide" in f for f in files),
              "a page of the storyboard gets a PSD to draw on, its panels on a layer", text)
        # It is up to date now, so not ticked; and its own menu makes it all the same.
        offered = lambda: re.search(r"Make [^\"]*PSD file[^\"]*", b.call("places", {"window": "MainWindow"})[0])
        said = []
        for _ in range(2):
            b.call("press", {"place": "storyboardTickAll"})
            time.sleep(0.5)
            said.append(offered()[0])
        check("1" in said[0] and "1" not in said[1], "Select all ticks the pages, and then none", said)
        if not os.environ.get("QT_QPA_PLATFORM", "").startswith("wayland"):   # which closes a menu no click of the author's opened
            first = workspace.parent / "templates" / made[0]
            was = first.stat().st_mtime_ns
            b.call("press", {"place": "storyboardPages", "row": "Page 1", "how": "right"})
            text, error, _ = b.call("press", {"window": "contextMenu", "place": "makePageFile"})
            wait_for(lambda: first.stat().st_mtime_ns != was)
            check(not error and first.stat().st_mtime_ns != was, "a page's menu makes its PSD", text)
        b.call("script_write", {"project": PROJECT, "script": SCRIPT})
        text, error, _ = b.call("script_place", {"project": PROJECT, "page": 0, "text": 0, "x": 0.5, "y": 0.1})
        check(error and "script_bind" in text, "script_place refuses a text whose page is bound to nothing", text)
        text, error, _ = b.call("script_bind", {"project": PROJECT, "page": 0, "strip_page": "001.png"})
        check(not error, "script_bind binds a script page to a strip page", text)
        text, error, _ = b.call("script_place", {"project": PROJECT, "page": 0, "text": 0, "x": 0.5, "y": 0.1})
        said = text.split()[1] if not error else ""
        check(not error and objects(b).get(said, {}).get("text") == ["Hey!"], "script_place makes a balloon saying it",
              text)
        placed = objects(b)[said]
        check(abs(placed["x"] + placed["w"] / 2 - 0.5) <= CENTRE_TOLERANCE
              and abs(placed["y"] + placed["h"] / 2 - 0.1) <= CENTRE_TOLERANCE,
              "project gives the place in fractions of the page that script_place was given", placed)
        b.call("object_move", {"project": PROJECT, "objects": [said], "x": 0.2, "y": 0.3})
        moved_to = objects(b)[said]
        check(close(moved_to["x"], 0.2) and close(moved_to["y"], 0.3), "object_move places in fractions of the page")
        text, error, _ = b.call("script_place", {"project": PROJECT, "page": 0, "text": 0, "x": 0.5, "y": 0.1})
        check(error and "already" in text, "script_place refuses a text already on the strip", text)
        b.call("script_place", {"project": PROJECT, "page": 0, "text": 1, "balloon": said})
        check(objects(b)[said].get("text") == ["Hey!", "Over here."], "script_place says a second text in one balloon")
        check(b.call("script_read", {"project": PROJECT})[0].count('" id="') == 2,
              "the script knows which words say both texts")
        text, error, _ = b.call("words_set", {"project": PROJECT, "object": said, "words": 1,
                                              "x": 0.1, "y": 0.55, "w": 0.8, "h": 0.4})
        check(not error and "0.10, 0.55, 0.80 by 0.40" in text, "words_set puts a text area where it is asked", text)
        b.call("words_set", {"project": PROJECT, "object": said, "text": "(sigh)"})
        check(objects(b)[said].get("text") == ["Hey!", "Over here.", "(sigh)"], "words_set adds a text area")
        b.call("words_set", {"project": PROJECT, "object": said, "words": 2, "remove": True})
        check(objects(b)[said].get("text") == ["Hey!", "Over here."], "words_set removes one")
        text, error, _ = b.call("balloon_fit", {"project": PROJECT, "object": said})
        check(not error, "balloon_fit fits the balloon to its words", text)

        # An object as an assistant writes it back: its ids are text, and what is left out stays.
        def content():
            return json.loads(b.call("object", {"project": PROJECT, "object": said})[0])["content"]
        b.call("tail_set", {"project": PROJECT, "object": said, "x": 0.5, "y": 0.6})
        fitted = content()
        body = dict(fitted["balloon"]["bodies"][0])
        check(isinstance(body["id"], str) and f'id="{fitted["words"][0]["id"]}"'
              in b.call("script_read", {"project": PROJECT})[0], "object tells ids as text, as the script has them")
        body["size"] = [body["size"][0] * 1.5 + 0.3, body["size"][1] * 1.5 + 0.3]
        text, error, _ = b.call("object_write", {"project": PROJECT, "object": {
            "uid": said, "content": {"balloon": {"bodies": [body]}}}})
        bigger = content()
        check(not error and bigger["balloon"]["bodies"][0]["size"] == [round(s) for s in body["size"]]
              and bigger["words"] == fitted["words"] and bigger["balloon"]["tails"] == fitted["balloon"]["tails"],
              "object_write of a bigger body keeps the words, the tail and their ids", text)
        text, error, _ = b.call("strip_from_script", {"project": PROJECT})
        check(not any("corner" in said for o in objects(b).values() for said in o.get("text", [])),
              "what a panel shows is never lettered")
        b.call("show", {"project": PROJECT, "view": "storyboard"})
        b.call("press", {"place": "storyboardAddPanel"})
        text, error, _ = b.call("press", {"place": "storyboardGap", "value": 0})
        laid = b.call("script_read", {"project": PROJECT})[0]
        check(not error and laid.count("<panel") == 2 and 'gap="0%"' in laid,
              "the Storyboard page adds a panel to the script and keeps its frame there", text or laid)
        text = b.call("storyboard_picture", {"project": PROJECT, "panel": 1, "to": 2})[2]["content"]
        text = " ".join(c.get("text", "") for c in text)
        check("already drawn" in text and "panel 1." in text, "storyboard_picture tells which panels are on a page that is drawn", text)
        b.call("press", {"place": "pageMarginTop", "value": 200})
        text, error, _ = b.call("press", {"place": "storyboardCut"})
        wait_for(lambda: ' cut="' in b.call("script_read", {"project": PROJECT})[0])
        cut = b.call("script_read", {"project": PROJECT})[0]
        check(not error and ' cut="' in cut and cut.count("<panel") == 2 and cut.count("<text") == laid.count("<text"),
              "the storyboard is cut into pages, every panel and text kept", text or cut)
        check('page-margins="200 ' in cut, "the page to draw on is kept in the script", cut)
        check(sum(o.get("text") == ["Hey!", "Over here."] for o in objects(b).values()) == 1,
              "the script still knows the balloon written", text)
        b.call("balloon_fit", {"project": PROJECT, "object": said})
        small = content()["balloon"]["bodies"][0]["size"]
        text, error, _ = b.call("balloon_fit", {"project": PROJECT, "object": said, "padding": 0.5})
        roomy = content()["balloon"]["bodies"][0]["size"]
        check(not error and roomy[0] > small[0] and roomy[0] - small[0] == roomy[1] - small[1],
              "balloon_fit leaves the padding asked for on every side", text)
        overlay = Path(next(o for o in [json.loads(b.call("object", {"project": PROJECT, "object": said})[0])])["assetPath"])
        overlay.chmod(0o444)
        text, error, _ = b.call("balloon_fit", {"project": PROJECT, "object": said})
        overlay.chmod(0o644)
        check(error and "overlays" in text, "a balloon file that cannot be written makes the answer an error", text)

        # Pages.
        order = [p["uid"] for p in outline(b)["pages"]]
        b.call("pages_order", {"project": PROJECT, "pages": order[::-1]})
        check([p["uid"] for p in outline(b)["pages"]] == order[::-1], "pages_order reorders the pages")
        b.call("pages_add", {"project": PROJECT, "files": [(args.work / "demo" / "spare.png").as_posix()]})
        added = outline(b)["pages"]
        check(len(added) == 4 and added[-1]["file"] == "spare.png", "pages_add adds a page last")
        b.call("pages_remove", {"project": PROJECT, "pages": [added[-1]["uid"]]})
        check(len(outline(b)["pages"]) == 3, "pages_remove removes it")

        # Fonts and profiles.
        font = mcptest.REPO / "fonts" / "AlegreyaSansSC-Bold.ttf"
        text, error, _ = b.call("font_add", {"files": [font.as_posix()]})
        check(not error and font.name in b.call("fonts")[0], "font_add adds a font to the workspace", text)
        profiles = json.loads(b.call("profiles")[0])
        check(any(c.get("name") == "webtoon-2pages" for c in profiles["bundle"]["canvasProfiles"]),
              "profiles reads the canvas profile")

        # The strip, the script beside it and every page of the chapter are open by now.
        b.call("show", {"project": PROJECT, "view": "workflow"})
        check_names(b, "MainWindow")
        for view, window in (("profiles", "ProfilesWindow"), ("presets", "PresetsDialog"), ("fonts", "FontsWindow")):
            b.call("show", {"view": view})
            check_names(b, window)

        for window in ("ProfilesWindow", "PresetsDialog", "FontsWindow"):
            b.call("window", {"window": window, "close": True})
        check_reaching(b)

        text, error, _ = b.call("release_control")
        check(not error and "one step" in text, "release_control makes the session one step", text)
        check_censor(b, workspace)
        b.close()
    print(f"\n{len(failures)} failed" if failures else "\nall passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
