"""Prints a checksum of every balloon file and output slice the demo gives with a fixed set of balloons (balloons.json),
so two systems can be compared: a project must come out the same wherever it is edited and rendered.

The balloons say nothing: letters are outlined by each system's own font engine, a hundredth of a pixel apart, which is
left so. All the rest is the same to the last byte, so nothing here is compared within a margin.

Usage: python -I tests/mcp/digest.py --exe <build>/Platemaker [--work DIR] > one-system.txt
Run it on each system and compare the two outputs; they must not differ.
"""
import hashlib
import json
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))   # python -I leaves the script's folder out
import mcptest  # noqa: E402

PROJECT = "Chapter 01"


def main():
    args = mcptest.arguments(__doc__.splitlines()[0])
    workspace = mcptest.fresh_workspace(args.work)
    balloons = json.loads((Path(__file__).resolve().parent / "balloons.json").read_text(encoding="utf-8"))
    with mcptest.Instance(args.exe):
        b = mcptest.Bridge(args.exe)
        b.call("workspace_open", {"path": workspace.as_posix(), "discard": True})
        mcptest.rendered(b, PROJECT)   # the strip needs its pages
        b.call("take_control", {"application": "mcp-test"})
        for balloon in balloons:
            text, error, _ = b.call("object_write", {"project": PROJECT, "object": balloon})
            if error:
                raise SystemExit(text)
        b.call("release_control")
        ended = mcptest.rendered(b, PROJECT)
        if ended["last"]["rendered"] != [PROJECT]:
            raise SystemExit(f"not rendered: {ended}")
        b.close()
    # A balloon's file is named by chance: told by what is in it, in order.
    for name, files in (("balloon", (workspace.parent / "overlays").glob("*.svg")), ("slice", (workspace.parent / "out").glob("*.jpg"))):
        sums = [(f.name if name == "slice" else "", hashlib.sha256(f.read_bytes()).hexdigest()) for f in files]
        for i, (file, digest) in enumerate(sorted(sums), 1):
            print(f"{name} {file or i} {digest}")


if __name__ == "__main__":
    main()
