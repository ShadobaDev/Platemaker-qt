"""Scripted checks of Platemaker's MCP tools, no model: each tool called as a client would, on a fresh copy of the
demo, and what it changed read back. Exits 1 if any check fails.

Usage: python -I tests/mcp/check.py --exe <build>/Platemaker.exe [--work DIR]
"""
import json
import shutil
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))   # python -I leaves the script's folder out
import mcptest  # noqa: E402

PROJECT = "Chapter 01"
#! Placements are fractions of the strip's width, written back through doubles: equal within this.
PLACE_EPSILON = 1e-6
failures = []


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

        text, error, _ = b.call("balloon_add", {"project": PROJECT, "page": "001.png", "text": "No."})
        check(error and "take_control" in text, "a write outside a session is refused", text)
        b.call("take_control", {"application": "mcp-test"})

        # Balloons and their tails.
        text, error, _ = b.call("balloon_add", {"project": PROJECT, "page": "001.png", "text": "Who is there?",
                                                "level": 0.5})
        uid = text.split()[-1].rstrip(".")
        check(not error and uid in objects(b), "balloon_add adds a balloon", text)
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

        text, error, _ = b.call("release_control")
        check(not error and "one step" in text, "release_control makes the session one step", text)
        b.close()
    print(f"\n{len(failures)} failed" if failures else "\nall passed")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
