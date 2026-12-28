# Making a 3D scene for Platemaker

A scene is a guide an artist draws over: a room, a street, people in it, drawn as lines and a pale shadow. Right sizes and
places matter; colours, textures and small detail do not show. Simple solids are enough.

## The file

- One GLB file (glTF 2.0, binary) in the folder `scenes` tells, e.g. `kitchen.glb`. Make it with whatever you have: a 3D program, a
  library, or a script that writes the file itself. Writing it over is fine: the panels that show it are drawn again.
- Read are triangles, with their normals if there are any, and nothing else: no materials, textures, lights, cameras, animations or poses
  of a skeleton. Faces show from both sides.
- Everything is inside the one file. Compressed geometry (Draco, meshopt) is refused. At most 2 million triangles; a room of simple
  solids has a few thousand.

## Sizes and axes

- One unit is one metre, and the floor is at height 0.
- **In the file y is up**, as in every GLB. **Everywhere in Platemaker z is up:** the file's (x, y, z) is (x, -z, y) in a script and in what
  `scenes` tells. So a thing at x 2, y 3 on the floor and 0.75 high has its top at (2, 0.75, -3) in the file. The easy way is to build with z up
  and turn every point into (x, z, -y) only when writing it.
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

- The joints (elbow, wrist, hip, knee, ankle) are points, and each limb lies between two of them, as in the example at the end: another pose is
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

## An example

It writes a scene with nothing but Python, `python example.py <folder>/kitchen.glb`. Keep the functions as they are, and change the scene at its end.
