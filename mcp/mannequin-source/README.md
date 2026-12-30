# The mannequins' sources

`mannequin-<body>.glb` and `mannequin-<body>.json` are made here, for every body, with Python alone:

    python mcp/mannequin-source/skeleton.py mcp

The pictures in *Help → Resources…*, `mannequin-<body>.png`, are drawn with glbsketch, all at one scale:

    glbsketch mcp/mannequin-woman.glb mcp/mannequin-woman.png --at 0,-11,.92 --yaw 0 --pitch 0 --width 10.6 --size 220x400 --no-lamp --line 1.2 --sun 150,40

| File | What it is |
|---|---|
| `body.py` | A body in its neutral pose, from a table of sizes: `WOMAN` is whole, the others say what differs, and `BODIES` names them. Keep the names of the parts, and poses and grips serve a new body too. It also has to be named in `BODIES` of `mannequin.py`, in `CMakeLists.txt`, in `mainwindow/resources.cpp` and, with its picture, in `app/resources.qrc` |
| `skeleton.py` | The tree of parts, the joints with their axes and limits, the grips; writes the two files of each body |
| `LICENCE-mannequins.txt` | The models, their joints and their pictures are CC0; the scripts are Platemaker's, GPL-3.0 |
| `prototyping-mannequin.gltf` | Where hands and feet come from, CC0: `LICENCE-hands-and-feet.txt` |

Only the files made, `scene_example.py` and `mannequin.py` go into the packages.

- Metres and degrees, in the file's axes: x to their left, y up, z ahead. The soles are at y 0, and in the neutral pose no part is turned.
- A drawn line is the border of two primitives: glbsketch inks it. So a smooth surface is cut along each construction line, and nothing is raised.
- `round_()` in `body.py` tilts one normal of very small triangles by 1.7 degrees: glbsketch 0.1.1 takes them for flat ones and leaves out the line between.
- A buttock has no angles but `follows`: it goes under with its thigh. `mannequin.py` applies it.
