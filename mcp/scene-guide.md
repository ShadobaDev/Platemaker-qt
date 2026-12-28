# Making a 3D scene for Platemaker

A scene is a guide an artist draws over: a room, a street, people in it, drawn as lines and a pale shadow. Right sizes and
places matter; colours, textures and small detail do not show. Simple solids are enough.

## What to make it with

Platemaker looked for you, on this computer: **{found}**

**Try them in this order,** and go on to the next only when one is not there or does not work, or when the user wants another. That a scene is simple is no
reason to pass one over: the user may want more in it next. Tools of Blender or Sculta you are connected to count as there. Install nothing unless
the user asks for it.

1. **Blender,** by tools of it you are connected to, or the program itself, with no window:
   `blender --background --factory-startup --python-exit-code 1 --python scene.py`. Build in metres with z up, and join what one thing is made of
   into one object with the thing's name. Do not build people out of Blender's own solids: Platemaker's script has them ready.

   ```python
   import bpy, sys
   sys.path.insert(0, "{folder}")
   from scene_example import *                     # box, egg, person, camera: see the file
   bpy.ops.wm.read_factory_settings(use_empty=True)
   box("stool", (1.5, 1.0, 0), (1.86, 1.36, .45))  # name, the lowest corner, the highest; the same name again: one thing of many parts
   # ... the rest of the room, with box() or bpy ...
   person("Mara@sits", 1.7, 1.2, 0, SITS)          # name, where the feet are (x, y), the way they face, the pose
   person("Mara@stands", 3.2, 1.2, -90, STANDS)
   into_blender()                                  # what box, egg and person made, as objects
   bpy.ops.export_scene.gltf(filepath="<folder>/kitchen.glb", export_format="GLB", export_apply=True)
   ```
2. **Sculta,** by its tools or the program. Metres and z up as well. Export the whole scene (`"scene": true`, or `--scene`), and
   give each part of a thing `group("<the thing's name>")`. For people take the joints of the script below, `SITS` and `STANDS`, with a rounded solid
   along each limb.
3. **Platemaker's script** alone, when neither is there or works. It needs nothing but Python; the scene at its end shows how it is used.

   ```python
   import sys
   sys.path.insert(0, "{folder}")
   from scene_example import *
   # ... box() and person() as above, for all that is there ...
   save("<folder>/kitchen.glb")
   ```

The script is `{folder}/scene_example.py`: read it for what its functions take. It is read-only; import it, or write what you want otherwise in a
file of your own. If you may not read that folder, ask the user to let you. Have you no Python, write the same in a language you have.

## The file

- One GLB file (glTF 2.0, binary) in the folder `scenes` tells, e.g. `kitchen.glb`; make the folder if it is not there yet. Writing the
  file over is fine: the panels that show it are drawn again.
- Read are triangles, with their normals if there are any, and nothing else: no materials, textures, lights, cameras, animations or poses
  of a skeleton. Faces show from both sides.
- Everything is inside the one file. Compressed geometry (Draco, meshopt) is refused. At most 2 million triangles; a room of simple
  solids has a few thousand.

## Sizes and axes

- One unit is one metre, and the floor is at height 0.
- **In the file y is up**, as in every GLB. **Everywhere in Platemaker z is up:** the file's (x, y, z) is (x, -z, y) in a script and in what
  `scenes` tells. So a thing at x 2, y 3 on the floor and 0.75 high has its top at (2, 0.75, -3) in the file. In Blender, Sculta and
  Platemaker's script you build with z up, and they turn it when they write the file: do not turn it once more.
- Common sizes: a room 2.5 to 2.7 high, a door 0.9 by 2.0, a table 0.75 high, a seat 0.45, a worktop 0.9, a window from 0.9 to 2.1, a wall 0.1
  to 0.2 thick.

## Things

- **One thing, one node at the top of the scene, with a name:** `table`, `left wall`, `Mara`. What a thing is made of (a table's legs) goes into its
  one mesh, or into nodes under its node. A name is how a panel hides a thing or picks its version, and how you find it in `scenes`.
- **Each wall, the floor and the ceiling are things of their own,** so that a panel can hide the wall the camera has to look through. Do not make
  a room as one box.
- **Versions of one thing** have its name and a word after an `@`: `door@shut` and `door@open`, `Mara@sits` and `Mara@stands`. A panel shows one of
  them, the first in the file unless it says another. Each version is the whole thing, where it is then: a standing Mara may be across the room
  from a sitting one.
- A thing named `lamp` is where the lamp's light comes from. Without one it hangs under the middle of the ceiling.
- Things stand on each other, not in each other: feet on the floor, a cup on the table's top. Somebody at a table sits before its edge, 0.2 clear of it, with only
  the thighs under it and the hands on it. Somebody by a wall or a door stands 0.4 from it.

## A person

A dummy an artist reads at a glance: who stands where, how tall, which way they face, what the arms do.

- The joints (elbow, wrist, hip, knee, ankle) are points, and each limb lies between two of them, as in Platemaker's script: another pose is
  other points and the same lengths. A person at rest is never quite straight.
- Somebody 1.7 tall has the eyes at about 1.6 standing, and at about 1.2 sitting on a seat 0.45 high, the hips at 0.55.
- All parts of one pose are one thing. Two people are two things, with a name each.

## Setting it in panels

1. Write the file, then call `scenes` with it: are the names, the versions and the boxes what you meant? A person lying on the floor, or a room that is
   deeper than it is high where it should not be, is y and z taken for each other.
2. Look at the whole of it before anything else: `storyboard_picture` with `<scene file="kitchen.glb" start="whole"/>`, then with `start="above"`.
   Mend the file until it is right.
3. Then aim each panel. Take the point it is about (a face: the middle of the person's box, 0.15 under its top), and stand off from it: 1 metre for a
   face, 1.5 for head and shoulders, 3 for a whole person, on the side they face. `at` is where the camera stands, x y z in metres; `yaw` 0 looks along y,
   90 along x, 180 back along y, -90 back along x; `pitch` below 0 looks down. From (x, y, z) at (X, Y, Z), yaw is atan2(X - x, Y - y) and pitch
   atan2(Z - z, the distance along the floor). `start="eye"`, `"low"` or `"above"` begins at a person, and the answer gives that camera in numbers.
4. Say which version a panel shows whenever it is not the first one: `<version of="Mara">stands</version>` in its scene element. Until then no camera sees
   the standing Mara.
5. A wall or a ceiling between the camera and the room hides everything: name it, `<hidden>ceiling</hidden>`, or stand inside. The ceiling is in the way of
   every camera above it.
6. `takes-in` is how wide the camera sees, in degrees: 70 to 90 for a place, 30 to 45 for a face.
7. The answer to `storyboard_picture` says what is seen in the frame, how much of it and where. Is the one the panel is about there, large enough, not cut by the
   frame's edge or behind something? A few per cent in a
   corner, or *Not seen*: the camera is wrong, aim again. *Left out*: it is no matter of the camera, the scene element leaves them out. Do this for every
   panel before you write anything.
8. Then write the scenes into the script, all at once, and look at the panels together with `to`.

## Telling the user

The user may know nothing of 3D: they rely on you to say what was done and what would make it better. End with a short report, in their language:

- **What you made it with, and why that:** what was there, what you tried first, and what went wrong with it, if anything did.
- **What is in the scene,** and panel by panel what is seen, with what is not as the script has it. Say plainly which panel they should look at themselves; a
  camera is moved in *Edit scene*.
- **What would make the next one better,** only what fits this scene, with the reason:
  - Without Blender: it is free (blender.org), and does the most: any shape, curved and cut ones, models made by others, and people beyond this dummy.
  - Without Sculta: it is free, small and made for assistants (sculta.net), good for rooms, furniture and props; people are not its strength.
  - With neither, name both and say which you would take for what this chapter needs. Offer to help them install it; do it only when they say yes.
  - Else, what they can tell you: how a place is laid out, what stands in it, how a person holds themselves.
