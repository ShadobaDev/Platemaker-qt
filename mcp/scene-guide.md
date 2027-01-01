# Making a 3D scene for Platemaker

A scene is a guide an artist draws over: a room, a street, people in it, drawn as lines and a pale shadow. Right sizes and
places matter; colours, textures and small detail do not show. Simple solids are enough.

## Before you build: panel by panel

Go through the panels and write down for each: who is in it, what their whole body does, what each hand and foot touches, and how each thing is then: shut, open,
on the table, in a hand. **Whatever differs from panel to panel is a version of its own.** Somebody who does eight things in eight panels is eight poses,
`Mara@leans`, `Mara@twists`, `Mara@sits`; a jar that is on the counter, then in her hands, then open is `jar@counter`, `jar@hands`, `jar@open`. One pose for
all the panels is no guide to draw over.

## What to make it with

Platemaker looked for you, on this computer: **{found}**

**Try them in this order,** and go on to the next only when one is not there or does not work, or when the user wants another. That a scene is simple is no
reason to pass one over: the user may want more in it next. Tools of Blender or Sculta you are connected to count as there. Install nothing unless
the user asks for it.

1. **Blender,** by tools of it you are connected to, or the program itself, with no window:
   `blender --background --factory-startup --python-exit-code 1 --python scene.py`. Build in metres with z up, and join what one thing is made of
   into one object with the thing's name. Do not build people out of Blender's own solids: Platemaker has mannequins ready.

   ```python
   import bpy, sys
   sys.path.insert(0, "{folder}")
   from scene_example import *                     # box, cylinder, egg, shot: see the file
   from mannequin import *                         # figure, POSES, BODIES, around, against, grip: people
   bpy.ops.wm.read_factory_settings(use_empty=True)
   box("stool", (1.5, 1.0, 0), (1.86, 1.36, .40))  # name, the lowest corner, the highest; the same name again: one thing of many parts
   # ... the rest of the room, with box() or bpy ...
   figure("Mara@sits", POSES["sits"], (1.68, 1.18), 0)      # name, pose, the floor under the hips (x, y), the way they face
   figure("Mara@stands", POSES["stands"], (3.2, 1.2), -90)
   into_blender()                                  # what box, cylinder, egg and figure made, as objects
   bpy.ops.export_scene.gltf(filepath="<folder>/kitchen.glb", export_format="GLB", export_apply=True, export_extras=True)
   ```
2. **Sculta,** by its tools or the program. Metres and z up as well. Export the whole scene (`"scene": true`, or `--scene`), and
   give each part of a thing `group("<the thing's name>")`. People are added afterwards with Platemaker's scripts, in Python: `load("<folder>/kitchen.glb")`,
   then `figure(...)`, then `save("<folder>/kitchen.glb")`.
3. **Platemaker's scripts** alone, when neither is there or works. They need nothing but Python; the scene at the end of `scene_example.py` shows how
   they are used.

   ```python
   import sys
   sys.path.insert(0, "{folder}")
   from scene_example import *
   from mannequin import *
   # ... box(), cylinder() and figure() as above, for all that is there ...
   save("<folder>/kitchen.glb")
   ```

The scripts are `{folder}/scene_example.py` and `{folder}/mannequin.py`: read what is said at their beginning for what the functions take. They are
read-only; import them, or write what you want otherwise in a file of your own. If you may not read that folder, ask the user to let you. Have you no
Python, write the solids in a language you have.

## The file

- One GLB file (glTF 2.0, binary) in the folder `scenes` tells, e.g. `kitchen.glb`; make the folder if it is not there yet. Writing the
  file over is fine: the panels that show it are drawn again.
- Read are triangles, with their normals if there are any, and nothing else: no materials, textures, lights, cameras, animations or poses
  of a skeleton. Faces show from both sides.
- Everything is inside the one file. Compressed geometry (Draco, meshopt) is refused. At most 20 million triangles and 2 GB,
  and ten million take seconds to read; a room of simple solids has a few thousand.

## Sizes and axes

- One unit is one metre, and the floor is at height 0.
- **In the file y is up**, as in every GLB. **Everywhere in Platemaker z is up:** the file's (x, y, z) is (x, -z, y) in a script and in what
  `scenes` tells. So a thing at x 2, y 3 on the floor and 0.75 high has its top at (2, 0.75, -3) in the file. In Blender, Sculta and
  Platemaker's script you build with z up, and they turn it when they write the file: do not turn it once more.
- Common sizes: a room 2.5 to 2.7 high, a door 0.9 by 2.0, a table 0.75 high, a seat 0.40 (the mannequin's knees bend there), a worktop 0.9, a window from 0.9 to 2.1, a wall 0.1
  to 0.2 thick; a jar 0.1 across and 0.15 high, a glass 0.07 by 0.12, a bottle 0.08 by 0.3, a plate 0.25.

## Things

- **One thing, one node at the top of the scene, with a name:** `table`, `left wall`, `Mara`. What a thing is made of (a table's legs) goes into its
  one mesh, or into nodes under its node. A name is how a panel hides a thing or picks its version, and how you find it in `scenes`.
- **Each wall, the floor and the ceiling are things of their own,** so that a panel can hide the wall the camera has to look through. Do not make
  a room as one box.
- **Versions of one thing** have its name and a word after an `@`: `door@shut` and `door@open`, `Mara@sits` and `Mara@stands`. A panel shows one of
  them, the first in the file unless it says another. Each version is the whole thing, where it is then: a standing Mara may be across the room
  from a sitting one.
- **What shines says so in the file:** its node's `extras` have `"light": true`. Do it for every lamp, candle, fire and window: with Platemaker's scripts `extras["lamp"] = {"light": True}` before `save()`,
  in Blender `bpy.data.objects["lamp"]["light"] = True`, exported with `export_extras=True`. No name does it, and nothing else gives light but the sun, which gets into no closed room.
  A thing shines from the middle of its box, so make the lamp and its cord two things, and each of several fires a thing of its own.
- Things stand on each other, not in each other: feet on the floor, a cup on the table's top. Somebody at a table sits before its edge, 0.2 clear of it, with only
  the thighs under it and the hands on it. Somebody at a counter has the hips 0.3 before its edge, never in it, and faces it. Somebody by a wall or a door stands 0.4 from it.

## People

`figure()` of `mannequin.py` puts a jointed mannequin into the scene, with the construction lines an artist looks for. Nobody has to use it: when the user
wants another figure, or none, do that. Call it once for each person and once for each pose of theirs.

- **Begin with a ready pose** and change what the panel tells: `POSES["stands"] | {"head": {"bend": 20}, "upper arm r": {"side": 60}}`. There are
  `"stands"`, `"hand on hip"`, `"arms crossed"`, `"walks"`, `"reaches up"`, `"punches"`, `"sits"`, `"sits, thinking"`, `"sits on the floor"`, `"kneels"`, `"lies"`.
  A joint named after the `|` is replaced whole, so say all of its angles. The angles of every joint, and what more of each does, are at the beginning of the file.
- **A hand that touches something is never guessed in angles.** Say what it touches, with the numbers you built the thing with, and the arm and the fingers
  follow: `contact={"hand l": around((1.6, 1.5, 1.1), .05), "hand r": against((1.9, 1.5, .9), (0, 0, -1))}` is the left round a jar of radius 0.05 whose middle
  is there, the right flat on a worktop. A foot on a step likewise; braced against a cupboard it presses down as well, `(0, -1, -.6)`; `"foot l": "floor"` puts a foot down that hangs in the air.
- **An arm reaches 0.55 from the shoulder,** a man's 0.6, a child's 0.4. Whoever holds or leans on something has it 0.25 to 0.45 before the body, and leans to it: `"belly"`, `"chest"`.
  An error says by how much a limb falls short: move the person or the thing, do not leave the contact out.
- They are set down on the floor by themselves, standing, sitting or lying. `(x, y)` is the floor under the hips: for somebody who sits, the middle of the seat.
- **`body=` says who they are:** `"woman"` (1.67, when nothing is said), `"man"` (1.80), `"teen girl"` (1.60), `"teen boy"` (1.70), `"child"` (1.22, about seven).
  Poses, joints and grips are the same for all. `tall=1.75` is another height for the same build: a small man is `body="man", tall=1.7`, never a woman made larger.
  The ready poses were made on the woman: on another body a hand that lies on something may be up to 4 cm above it, or in it, as a man's
  and a teenage boy's on their thighs in `"sits"`. Where it shows, say `contact`.
- `figure()` gives back where each part is: `mara = figure(...)`, then `mara["head"]`, `mara["hand l"]`, `mara["chest"]`, `mara["pelvis"]` are points to aim a camera at.
- What the script does not see, you look for in the picture: an arm through a body, a leg through a chair, two hands at one height on one thing.
- **A character says so in the file:** its node's `extras` have `"kind": "character"`. Then its lines and its fill can have colours of their own, and it is told from
  the place it is in. `figure()` writes it. For a figure made otherwise, a person, an animal, a robot, do it yourself, for each of its versions: in Blender
  `bpy.data.objects["Mara@sits"]["kind"] = "character"`, exported with `export_extras=True`; with Platemaker's scripts `extras["Mara@sits"] = {"kind": "character"}` before
  `save()`, after a `load()` too, which is the way for a scene from Sculta. `scenes` tells who is one.
- **To change a pose later,** nothing else has to be made again: `load()` the file, take the figure with `kept()`, change it, `save()`. `kept()` shows how.

## Setting it in panels

1. Write the file, then call `scenes` with it: are the names, the versions and the boxes what you meant? A person lying on the floor, or a room that is
   deeper than it is high where it should not be, is y and z taken for each other.
2. Look at the whole of it before anything else: `storyboard_picture` with `<scene file="kitchen.glb" start="whole"/>`, then with `start="above"`.
   Mend the file until it is right.
3. Then aim each panel, **with `shot()`, not by guessing.** Let the script that makes the scene print one line for each panel, and take it over:

   ```python
   print(1, shot(leans["chest"], 180, 1.4))                      # who faces 180, from the front, 1.4 m across: to the hips
   print(2, shot(twists["hand r"], 180, .6, side=30, above=20))  # the hands on the lid, from a little to her left and above
   print(6, shot(sits["chest"], 180, 1.8, above=45))             # from above, all of her
   ```
   The point is what the panel is about, and comes to the middle of the frame. `wide`, the third number, is what the frame shows across, there: 0.6 hands or a face, 0.8 head and
   shoulders, 1.4 down to the hips, 2 a whole person, 4 a room. A frame that is taller than wide shows as much more up and down. For two things in one picture, a jar
   before a face, take a point between them. In numbers, a camera's `at` is where it stands, x y z in metres; `yaw` 0 looks along y, 90 along x, 180 back along y, -90 back along x;
   `pitch` below 0 looks down; from (x, y, z) at (X, Y, Z), yaw is atan2(X - x, Y - y) and pitch atan2(Z - z, the distance along the floor). `start="eye"`, `"low"` or
   `"above"` begins at a person, and the answer gives that camera in numbers.
4. Say which version a panel shows whenever it is not the first one: `<version of="Mara">stands</version>` in its scene element. Until then no camera sees
   the standing Mara.
5. A wall or a ceiling between the camera and the room hides everything: name it, `<hidden>ceiling</hidden>`, or stand inside. The ceiling is in the way of
   every camera above it.
6. `takes-in` is the lens, in degrees across: 30 to 45 for people, 70 to 90 for a whole place seen from inside it.
7. **The light:** the sun is on unless `sun="no"`; `sun="-15 38"` says from where and how high. In a closed room put it out, and let the lamps do it. Every thing that shines is lit in every panel,
   but where the panel puts it out: `<unlit>lamp</unlit>`, after the hidden ones. When the answer says that no light reaches anything, there is no shadow: make a lamp shine. `occlusion="60"` darkens
   corners and where things touch, and gives depth to a room with little light.
8. The answer to `storyboard_picture` says what is seen in the frame, how much of it and where. Is the one the panel is about there, large enough, not cut by the
   frame's edge or behind something? A few per cent in a
   corner, or *Not seen*: the camera is wrong, aim again. *Left out*: it is no matter of the camera, the scene element leaves them out. Do this for every
   panel before you write anything.
9. Then write the scenes into the script, all at once, and look at the panels together with `to`.

## Telling the user

The user may know nothing of 3D: they rely on you to say what was done and what would make it better. End with a short report, in their language:

- **What you made it with, and why that:** what was there, what you tried first, and what went wrong with it, if anything did.
- **What is in the scene,** and panel by panel what is seen, with what is not as the script has it. Say plainly which panel they should look at themselves; a
  camera is moved in *Edit scene*.
- **What would make the next one better,** only what fits this scene, with the reason:
  - Without Blender: it is free (blender.org), and does the most: any shape, curved and cut ones, models made by others, and people beyond this mannequin.
  - Without Sculta: it is free, small and made for assistants (sculta.net), good for rooms, furniture and props; people are not its strength.
  - With neither, name both and say which you would take for what this chapter needs. Offer to help them install it; do it only when they say yes.
  - Else, what they can tell you: how a place is laid out, what stands in it, how a person holds themselves.
