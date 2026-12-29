# The mannequin's sources

`mannequin.glb` and `mannequin.json` are made here, with Python alone:

    python mcp/mannequin-source/skeleton.py mcp

| File | What it is |
|---|---|
| `body.py` | The body in its neutral pose, from one table of sizes, `WOMAN`. Another body is another table: keep the names of the parts, and poses and grips serve it too |
| `skeleton.py` | The tree of parts, the joints with their axes and limits, the grips; writes the two files |
| `prototyping-mannequin.gltf` | Where hands and feet come from, CC0: `LICENCE-hands-and-feet.txt` |

Only the two files made, `scene_example.py` and `mannequin.py` go into the packages.

- Metres and degrees, in the file's axes: x to her left, y up, z ahead. The soles are at y 0, and in the neutral pose no part is turned.
- A drawn line is the border of two primitives: glbsketch inks it. So a smooth surface is cut along each construction line, and nothing is raised.
- `round_()` in `body.py` tilts one normal of very small triangles by 1.7 degrees: glbsketch 0.1.1 takes them for flat ones and leaves out the line between.
- A buttock has no angles but `follows`: it goes under with its thigh. `mannequin.py` applies it.
