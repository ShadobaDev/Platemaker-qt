# Platemaker GUI — TODO

Roadmap grouped by **which semver position a change forces**, not by priority or by the order
work happens in.

**How to read this**
- Version numbers are provisional, non-binding hints — a *kind of bump*, not a schedule.
- A section is the **minimum bump the change forces**. The GUI is post-1.0, so plain semver: a
  new backward-compatible **feature** bumps the **MINOR**; a **fix, cosmetic change or internal
  refactor** that does not change behaviour bumps the **PATCH**; only something that **strands the
  user** — e.g. a workspace format an older build cannot open — bumps the **MAJOR**.
- **Lib gate.** The GUI's contract is to its user, but the *timing* of some items depends on a
  libplatemaker version. The bucket states the user-facing impact; the item body says which lib
  version unblocks it.
- **Cascade.** Whichever section releases first takes its slot; the rest re-derive from the new
  baseline.

Baseline: **1.5.0 released (2026-12-05)** (`CMakeLists.txt`), lib pin **0.7.0**. What each release brought
is in the CHANGELOG.

---

## PATCH — after 1.6.0

Bug fixes, cosmetics and internal cleanups — no new capability, no change to an existing workflow.

- [~] **Pre-flight sanitize off the UI thread — won't do (by design).** `project.sanitize()` hashes
  every input + output on the main thread before launching, which can briefly pause the UI on a very
  large project. Decision after review: **leave it on the UI thread.**
  - The pre-flight hash is small next to the render that immediately follows and re-reads every input
    anyway; the user has already committed to a wait by pressing Render.
  - `sanitize()` **mutates** the live, UI-thread-owned model (the render worker runs on *value copies*,
    not the live model), so off-threading it means sanitize-on-a-copy + merge-back — real complexity and
    race surface for a pause this small.
  - Reacting to *config* changes does **not** need this: `sanitize()` really does two things — a cheap
    in-memory config-staleness pass (`detectCanvasConfigChange` / `detectInputCompositionChange`) and the
    expensive disk hashing. Config edits don't change file bytes, so they never need the hash. The
    output-profile axis is already surfaced live and cheaply via `outputsConfigStale()` on every
    `populate()`; the canvas-profile / reorder axes are caught at the next Refresh/render (only a minor
    tile-freshness lag — never a wrong render, since pre-flight re-derives full-vs-partial).
  - **Deferred option** if that tile-freshness lag ever matters: extract the cheap in-memory axes out of
    `sanitize()` into a `refreshConfigStaleness()` and call *only that* on config-change signals — no
    hashing, no threads. Not worth doing now.

- [~] **`MainWindow::m_savedSnapshot` — keep as-is (by design).** Original question: store a sha256
  instead of the full serialized string, and is it even useful. After analysis: **keep the full string.**
  - It is the **authoritative** unsaved-changes baseline: `isWorkspaceModified()` re-serializes the
    workspace and compares against it, and `maybeSave()` uses that — deliberately independent of the
    eager `m_dirty` flag so a forgotten `setDirty()` can never silently drop changes.
  - **Not made redundant by undo/redo.** The `QUndoStack`s revert edits, but not every change goes
    through undo (a render updates hashes via `setDirty(true)` but is never recorded; add/remove project
    is not undoable), so `QUndoStack::isClean()` would miss real modifications. Serialize-and-compare
    catches every serialized change — strictly more robust.
  - **sha256 rejected:** `isWorkspaceModified()` already re-serializes the whole workspace each call
    (that is the cost); a hash would not cut it, only shrink the stored baseline from ~KB to 32 bytes
    (negligible), and would foreclose a cheap in-memory **"Revert to last saved"** the full string
    enables (deferred idea, not built).
  - Separate minor smell noted for later: the title-bar `*` (driven by `m_dirty`) can be a false
    positive after undoing back to the saved state; harmless because the save prompt uses the
    authoritative check.


- [ ] **ImageTile** rework to be more eye-appealing

- [ ] **The mouse wheel does nothing during a drag (Windows).** Holding a script box, a Project input
  tile or an object-stack row and turning the wheel does not scroll the view, unless the mouse also
  moves. Only the script editor has a way around it: held near its top or bottom edge, a drag scrolls
  the view.
  - **Cause (measured).** `QDrag::exec` ends in Win32 `DoDragDrop`, which runs its own message loop.
    `WM_MOUSEWHEEL` goes to the focused main window. OLE's loop removes it and never dispatches it: in
    one drag, 95 wheel messages were sent, 0 reached the window procedure and 0 became Qt events. A
    wheel gets through only when a mouse move makes OLE call `QueryContinueDrag`, where Qt's
    `processEvents()` sometimes takes it first. No Microsoft document states this behaviour (not
    verified beyond the measurement). Wine's `DoDragDrop` does dispatch the wheel.
  - **Rejected: a thread message hook** (`SetWindowsHookEx`) that forwards the wheel. No shipped Qt DLL
    imports it, so it would be a new import, which antivirus scanners weigh.
  - **Proposed: an in-app drag controller** for drags that start and end in Platemaker. The press-move
    keeps Qt's mouse grab, and a frameless window shows the dragged item at the cursor. The widget under
    the cursor receives the same `QDragEnterEvent` / `QDragMoveEvent` / `QDragLeaveEvent` / `QDropEvent`
    with the same `QMimeData`, so drop targets keep their code. The wheel scrolls normally and is followed
    by a fresh `DragMove` at the same point. Esc cancels.
  - **Risks.** Item views in `InternalMove` mode check `QDropEvent::source()`, which a hand-made event
    may lack (not verified), so their row moves may need writing by hand. Cursor feedback becomes ours. A
    drag can no longer leave the app (none does today). Files dragged in from Explorer stay on the
    system loop. Linux and macOS: not verified.

---

## MINOR — next: 1.6.0

New, backward-compatible features. Several are gated on a lib version, noted in the item body.
(The `[x]` items below shipped/ready to ship; the open ones re-derive to the next MINOR.)

- [~] **Infinite strip and lookup system** — *viewer DONE (GUI); lookup + preview-render deferred.*
  See the full strip as one continuous image during work, instead of per-slice tiles. Shipped: a
  per-project **floating dock** (`widgets/stripeditor/`, `.ui` + `.cpp`/`.hpp`, opened from the Output tab's
  *View strip*), a window onto the **lib-rendered output slices** reassembled — WYSIWYG, the viewer never
  re-derives pixels. It carries a **custom title bar** (native min/max on a dock misbehave; a floating
  dock otherwise shows only close) whose buttons **dock it tabbed beside Workspace** (minimise), **fill
  the screen** (maximise ⇄ restore) or close it, while the bar still drives Qt's drag-to-dock so the dock
  stays dockable. The shared dock tab bar's close/double-click resolve the dock by title
  (`dockForTabBarTab`), so a tabified strip closes/floats correctly. `QGraphicsView`/`Scene` with **one** item drawing every slice (avoids the 1px inter-item seam),
  and **antialiasing off on the strip draw** so adjacent slices tile without edge-coverage bleed (the
  root cause of the hairline "frames" between pages). Memory-bounded (proxy + async decode + prefetch):
  header-only layout (`QImageReader::size`), a blurry **proxy** from the render-warmed `ThumbnailCache`
  (instant, no scroll gaps), and a **sharp** native decode of visible + prefetch slices on `QtConcurrent`
  into an LRU cache — off-screen slices evicted, so RAM tracks the viewport, not chapter length.
  Native-width default (shrink-to-fit only, never enlarged), fit-width / 100% / Ctrl+wheel zoom, optional
  slice-seam guides. See the wiki's [Strip editor shell](https://github.com/ShadobaDev/Platemaker-qt/wiki/Development-Strip-Editor-Shell).
  - **Feed changed (2026-09-04): the strip is built from the project's INPUT pages, not its committed
    output.** The original choice (committed output + a *Render & view* button, outputs being cheap and
    regenerable) did not survive contact with the authoring work it was meant to host: there is nothing
    to look at before the first render, a grade previewed on output is applied on top of the one the
    render already baked in, and an output slice can straddle two pages so neither a per-page exclusion
    nor a page-anchored bubble can be honoured at display time. It now feeds through the library's
    page-domain API (`layoutPagesFromHeaders` / `decodePageToRgba`, lib 0.6.0), so the strip exists before
    any render and rendering does not change what it shows. The seam guides moved with it: they now mark
    where the output *will be* cut, every `sliceHeight` down the strip.
  - *Deferred (not built):* the **lookup** half — click a strip position → which input page / output
    slice (the per-slice Y offsets + `OutputFile::sourceMap` foundation is already in place); a
    **preview-render-to-temp** feed to preview *uncommitted* edits (belongs with colour / text below);
    **display-resolution decode** (`QImageReader::setScaledSize`) so RAM also shrinks when zoomed out;
    and a dedicated side tool-panel + async-placeholder polish for very tall chapters.

- [ ] **Auto-sort rules** (`groupBoxAutosort`) — pattern/regex-based ordering:
  `lineEditInputNameRegex` body token (e.g. `chap_<num>` → chap_001, chap_002…),
  `lineEditPrependedRegex` (e.g. `title_<num>` first), `lineEditAppendedRegex`
  (e.g. `end_<num>` last); `pushButtonAutosortApply` applies. Complex token/regex
  parsing — dedicated future task. When implemented, **re-enable the group and drop the
  "Coming soon" stopgap** in `project.cpp` (see the completed PATCH item).

- [ ] **Output size estimation / limits (UI)** — show estimated avg/max slice size
  and total batch size, and warn on platform caps (Webtoon ≤ 2 MB/slice,
  ≤ 25 MB/chapter). Estimate computed by the lib (mirrored in lib TODO); GUI
  displays before render and/or reports after.

- [ ] **OS-level crash handler for hard faults (segfault / SEH) — DEFERRED, likely not worth it yet.**
  Verdict from the cost/benefit analysis: a minidump /
  Breakpad apparatus is a **bazooka** for a simple app with a small user base. It only pays off for
  crashes on **users' machines we cannot reproduce** — which we don't yet have evidence of; a crash we
  observe ourselves (see the segfault in the PATCH bucket) is reproducible, so the **Qt Creator debugger
  on the Debug build gives a full trace for free**. The symbol worry is also smaller than it seemed: we'd
  archive only **libplatemaker's** small `-g` debug info (never Qt's GB-scale symbols, never libvips'
  which don't exist), and that covers the boundary frame in *our* code — the only frame triage usually
  needs; Qt/vips show as `module+offset+version`, which is enough. **Revisit only if unreproducible field
  crashes appear**; then do the *minimal* form (Windows `SetUnhandledExceptionFilter` → text breadcrumb +
  optional `MiniDumpNormal`), not Breakpad. Full menu + pitfalls in the linked note.

- [ ] **Auto-save** on pipeline finish (optional setting)

- [ ] **A project with no output profile: one answer.** The render guard refuses a project whose output
  profile id is empty ("Choose an output profile"), while `resolveOutputProfileFor()` falls back for it (the
  first workspace profile, else a preset), and the preview and the staleness signature use that fallback, as
  the library treats an empty id as the workspace's default. Not harmful: a new project always gets a profile,
  so only an old workspace has an empty id. Pick one: refuse (the fallback then serves only a stale id) or
  render with the fallback (the guard goes).

- [ ] **Check the look on Linux.** `AppTheme` gives every platform the dark scheme, `AppStyle` over the
  platform's default style and the application stylesheet; Windows 10 gets Fusion with an explicit dark
  palette, Windows 11 its native windows11 style. Linux keeps its default style with no palette of ours,
  which has not been looked at: if it renders light or plain, give it the Fusion path's palette as Windows 10.

- [ ] **Adopt an imported drawing as a balloon** — a hand-drawn silhouette (someone's own SVG) becomes a
  real parametric object: recolourable, styleable, and able to grow tails. Today an import is artwork
  because it carries no *recipe* — the `<pm:content>` a Platemaker-written SVG has — and a foreign
  file's paths cannot be guessed into `shape.kind`. What is already in place is most of it: tails aim at
  an arbitrary outline (`tailPath()` takes a `QPainterPath` and ray-casts, so it does not care where the
  outline came from), the style filter and fill/stroke work on any path, and the lettering is drawn over
  whatever is underneath. What is missing is **a place in the composition for a custom silhouette**
  (`ShapeProperties` holds an enum; it would need an "imported path" variant) and **a dialog where the
  artist marks which path is the silhouette and where the tails attach** — i.e. writes the recipe for
  somebody else's drawing. The honest limit: one closed silhouette, not a drawing of two hundred paths,
  or "fill" and "outline" stop meaning anything.

- [ ] **The Artwork tool's label.** The code calls an imported picture a *picture* (`PictureObject`,
  `PictureToolOptions`); the rail, its menu entries (*Import artwork…*) and its undo steps still say *Artwork*.
  Whether the artist's word should be *Picture* too is a question for the interface, not the code: a picture
  may be a sprite, a sound effect, a logo or a screen grab, which *artwork* only sometimes describes.

- [ ] **A clickable workspace file (`<name>.platemaker`) — idea, to decide.** Today Platemaker has to be
  started before a workspace can be opened, and `*.platemaker.json` cannot be associated with it: Windows
  associates by the last extension, which is `.json`. The idea is **not** to replace the workspace file, but to
  add a small GUI-owned file beside it that the operating system opens with Platemaker, and that holds what
  belongs to the GUI rather than to the library's model — a layout version for the folder (a place to
  migrate from), the window's state, the active profiles, the open docks.
  - **Precedents:** VS Code's `.code-workspace` (a JSON file you open, naming folders and settings, beside the
    code's own files); Sublime Text's `.sublime-project` (shared) and `.sublime-workspace` (per-user state);
    Visual Studio's `.sln` above its projects, with per-user state in `.vs/`; Siemens TIA Portal's `.apNN`, the
    file you double-click in a project folder whose data lives in subfolders beside it; Ableton Live's
    `Ableton Project Info/` folder of metadata next to the `.als` set.
  - **To settle:** which file the one-workspace-per-folder rule counts, and what opening the `.json` directly
    still means; that Save As, the sweep and the package carry it (a package mirrors the folder, so it would
    travel as is); the installer's file association; what happens when the two disagree.
  - The package itself could get its own extension and association the same way (Ableton's `.alp` model) —
    smaller, and independent of the rest.

- [ ] **Line styles and balloon shapes.**
  - **Drip:** ink running down from the bottom edge. Every edge goes in from the outline, which keeps the
    balloon in its box; a drip goes out, so it is a look of its own (gravity, uneven lengths, round ends)
    rather than another edge.
  - **Fine-tuning:** the tile set and its order, defaults by eye, the UX of edit mode.
  - **The dry brush of the references** differs from ours by a rough applied to some strokes at random,
    not to the whole outline.
  - **Bow on a Box:** a speech balloon with concave sides, the Box drawn as a Polygon only while it bows,
    so its exact text area stays for every other one.
  - *Regular polygon / star…* is in the Shape section only; the object's menu could offer it too.
  - The flash's direction could be chosen from a shape's convex and concave vertices instead of a
    per-family value — an idea, not planned.
  - The dry brush: a tail's root that turns less than a corner (`k_cornerTurn`, 35°) is followed
    round, and an offset turned round a tight concave bend may fold; left for when it shows. Its hidden-
    part run-on (`k_partRunOn`) and corner thresholds are constants, not rows.
  - The thought tail: the next balloon's tail (`NextTailEditor`) has no look of its own; a chain's
    ellipses take their length along the tail from its length, so a fixed aspect would need a row of its
    own and would loosen the tip from the last one.

- [ ] **A tail side flush with the outline.** The classic speech tail: one side runs on from the balloon's
  outline, one line from the outline into the tail. A tail is symmetric about its line from its anchor to its
  tip and tapers to the tip, so a side meets the outline smoothly only where it is tangent to it *and* starts at
  the point it touches: two conditions, met at single anchor positions and nowhere along the anchor's limit
  (the anchor only keeps the base inside, `Geometry::fittedTail()`). Built into the shape instead: a per-tail
  *Flush side* (none, left, right; none by default, so every tail stays as it is). That side is the tangent from
  the tip to the outline, found on any shape by sampling the outline for the extreme direction seen from the tip,
  and starts where it touches; the other side is the base width away, inside. The anchor is not read while a
  side is flush; the bend sways the other side only. Not offered on a bridge or a Circles tail.

- [ ] **A fading fill per bubble of a joined balloon.** A chain wears one fill, and its fade is laid across the whole
    chain (`fillBox()`), so with a fade one way the first bubble can come out nearly plain and the next fully
    toned. The alternative is the same fade in every bubble, each over its own box. A mark of a bridge would take
    the fade of the bubble nearest it (as a Flash stroke takes the nearest core, `coreFor()`): cheap, but a fade
    one way then shows a seam halfway along the bridge, where the two bubbles' tones meet; blending them along the
    bridge has none, at a cost out of proportion to how rarely a chain is faded.

- [ ] **A lock per object (*not selectable*).** A finished balloon cannot be grabbed by accident while others are
  lettered next to it, which a long strip invites. An overlay flag beside mute, with a checkbox in OBJECT STACK;
  the canvas's hit test skips a locked object, the tree still selects it.

- [ ] **An advisory for a balloon across a slice seam.** The editor draws the line a balloon must not be split
  by; one more advisory reports a balloon that crosses it. A joined balloon is long, so more likely to.

- [ ] **The script file as XML, with a schema.** Before 1.6.0 ships, while no release has the script, so
  its format changes with nothing to convert. The current grammar of separators and `key: value` lines
  reads no easier once the binding metadata is written, and it is a grammar of Platemaker's own, which an
  editor or an assistant knows nothing of. XML with an XSD published beside it can be checked and completed
  by any XML editor, and an assistant writes it against the schema. Qt reads and writes it with
  `QXmlStreamReader` / `QXmlStreamWriter` (Qt Core); Qt 6 itself does not validate against an XSD, so the
  application reports a parse error by its line, and the schema serves the editors and the assistants.
  Kept: what is unknown to Platemaker (another namespace's elements, the author's notes) survives a save.

- [ ] **The script: what synchronising by hand leaves to automate.** Each only as an act the author asks for,
  never a default. A remembered base, so a difference changed on one side only settles itself; *push everything
  that does not conflict*, and what a translator may change, as a mode of the reload; *pair by order* in an
  import's diff; a page placed by its pixels (*auto-place page*); balloon presets named in the chapter's
  metadata.

- [ ] **The script: comments in an import's diff.** An imported file's comments (the chapter's, a page's, a
  text's) are shown on its side but not compared: no arrow takes them, *All ←* leaves them in the file, and a
  text that differs only by its comments reads as in step. Taking them needs a rule for a comment the script
  already has in another wording. Not needed now: comments are an extra.

- [ ] **Lettering: readings over a word (ruby / furigana).** A small text set above (or beside, in vertical
  text) a word, as a reading. Today several words in one balloon can set a small text over a word by hand.

- [ ] **Strip editor painting: what is still slow.** The on-screen painter fills a large path of many
  subpaths slowly, so it paints small marks and strokes a few at a time; three cases are still whole:
  - **The letters' own fill** (6–13 ms for about 140 letters): a letter's counters (o, e, a) are holes, which
    pieces cut between subpaths would fill; the glyphs would have to come as one path each.
  - **Drybrush's and Explosion's core**: a band with a hole, drawn with the hairs as one path. As an item of
    its own, the hairs could be drawn in pieces.
  - **A warp's letters** are flattened to 1 px polygons before bending; mapping the curves instead would give
    the painter fewer points.

- [ ] **Undo depth — low priority.** Each project's history keeps 20 steps. Raise it, or make it a setting,
  after measuring what a step costs in memory (a step holds compositions).

- [ ] **Tools and object kinds added from outside the editor (plugins) — idea, to decide after joined
  balloons.** The editor reads tools (`tools()`), shapes and edges (`ShapeInfo`, `EdgeInfo`) and property
  fields (`fields()`) from tables, and draws every object as a `Render::Item` list. That is a registry's shape.
  Every table is still keyed by a closed enum, though (`ToolKind`, `ShapeProperties::Kind`, `PropertyGroup`,
  `Row`). `Composition` holds exactly a balloon, a picture and words, and the editor is one executable that
  exports nothing. The library and the CLI need no change: they composite the finished SVG and keep the
  content JSON unread. So an object a plugin made renders without the plugin; only editing it needs the plugin.
  What it takes, in the order it would be built (all but the last are needed for any third kind, even a
  built-in one):
  - **Keep what is not understood.** A composition gains extension elements, `{id, kind, data}`, saved,
    compared and undone as they are. An object of an unknown kind is drawn from its saved SVG, as a picture
    is. Without this, saving a workspace opened without the plugin loses the plugin's objects.
  - **An element kind interface**, with the balloon, the picture and the words as its first implementations.
    It covers render items, bounds, handles and their drag, the hit test, the OBJECT STACK label and glyph, and
    the groups the kind carries. `carriesGroup()`, `Object::Kind` and the one place items are made then ask
    it. The built-in kinds keep their direct reads of `balloon` and `picture`.
  - **A tool behaviour hook.** A `Tool` row gets an optional handler for press, move and release, called by
    `CanvasInput` before its own switch, and its options page comes from a factory.
  - **A generic property panel** built from a group's `fields()`, with one row per field. A kind that needs
    more brings its own widget.
  - **Shapes by id.** `ShapeProperties::Kind` becomes a key, and an added shape keeps its parameters in its
    own section. `Golden.EveryShapeAndStyleIsWrittenAsBefore` must stay byte-identical.
  - **Only for DLLs:**
    - What was done: `widgets/composition/` and the extension API in a shared library, plugins loaded with
      `QPluginLoader` from the application's own `plugins/` folder, and an interface id with a version.
    - What it costs, for as long as plugins are supported:
      - Every plugin must be built with the application's MSVC and Qt, so a Qt bump breaks them all.
      - A plugin must be GPL-compatible to be distributed (the FSF's reading of the GPL).
      - Code from others runs in the signed process.
    - A workspace package never carries a plugin: that would be an executable inside a document.

  The alternative to DLLs is data: shapes read from a file (a parameterised SVG path) or a script run by
  `QJSEngine`. That needs the first and the shape steps and no binary interface, but it cannot add a tool
  with its own interaction. Leaning: open the editor inside (all but the DLL step) when a third kind is
  wanted, and DLLs only for a concrete author outside the project.

- [ ] **Masks: what is left.**
  - **Snapping a traced node to the page's ink.** While a mask's node is dragged in shape editing, it
    jumps onto the nearest edge of the page's ink within a few screen pixels, so a region traced along a
    panel's frame lies exactly on it. It helps only along a continuous line: on a ragged or broken
    outline (hair, sketchy ink) the node would jump between strands.
  - **The magic wand:** a mode that takes every area of the colour, not only the one clicked, if it is
    wanted; screentone is out of its reach (sampling a blurred copy of the page might reach it); its time
    on a real page in a Release build is not measured.
  - **Alt swaps Add / Subtract for one gesture;** a double click where a mask hides enters its Edit shape.
  - **A pattern's marks that fade as well as grow,** and an easing of the fade's tone.
  - **A fade's pattern cached per object** (`maskMarks()`), if a strip of fine patterned masks scrolls
    slowly.

- [ ] **A censor that moves with its balloon.** Today a censor over a balloon is an object of its own,
  placed above it.

- [ ] **A render advisory for a mask that cuts a censor:** where it does, what is below shows uncensored.
  Also when it starts to because an object joined or left a group.

- [ ] **Groups: what is left.** Nested groups; *Group by page*, one group per page from each object's
  anchor; a group's row showing its first members instead of a folder (measure the object list's refresh
  during a slider drag first).

---

- [ ] **An MCP server: an AI assistant drives the open Platemaker.** The author watches the assistant work in
  the running GUI: workspaces, projects, canvas and output profiles, templates, the script, and the strip's
  objects (balloons, their words, tails and styles, shapes, pictures, masks).
  - *Inside the GUI, not beside it.* Every tool calls the action a menu or a button calls, so it is drawn at
    once and is one undo step the author can take back. A separate process editing the workspace's files
    would need every panel to reload what changed under it, and its edits would bypass the undo stack. The
    CLI keeps its place for what needs no window (batch processing, CI); an assistant may call it as well.
  - *Transport:* the GUI listens on localhost only, with a token, and only while the author has turned it on.
    Either the GUI serves MCP over HTTP itself, or a small stdio bridge forwards to it through a local socket
    (`QLocalServer`); which one depends on what the MCP clients the author uses accept (not verified yet).
  - *Order:* first reading (the open workspace, its projects, a strip's objects, the script) and a picture of
    a page or the strip, so the assistant sees what it changed; then the script and balloons; then the rest.
  - *Screenshots for the manual:* a view of the GUI drawn to an image (`QWidget::grab()`) for a named screen
    and state, so the manual's pictures are regenerated, not retaken by hand. The same server can serve it.

- [ ] **Sketch templates from a description.** An assistant builds a page's rough from the author's
  description: the panel layout, stick figures in their poses, a background in perspective. The pages stay
  drawn by hand; the rough is a layer under them that saves the background's construction.
  - The panels and the figures are vector work an assistant can do through the MCP server above.
  - A background drawn from a 3D scene: a tool driven by a script (Blender has a Python API and renders
    lines, not shading, through *Line Art* and *Freestyle*) builds the room or the street from the
    description, places the camera to the panel and renders its lines as an image placed on the page.
  - Needs the MCP server first, and the investigation under *To establish / test*.

## MAJOR — next: 2.0.0

Nothing pending. Reserved for a change that strands the user — e.g. a workspace format an older
version cannot open. The format has stayed additive and reads both ways, so no such change is on
the horizon.

---

## To establish / test — no release impact

Investigations, testing and manual/wiki work that ships no code change on their own.

- [ ] **Decide the recommended output format and quality** — the manual currently lists PNG /
  JPEG / WebP neutrally because there is no considered recommendation to give. Users need one
  ("use X unless Y"). Needs a comparison on real pages: file size and visible quality for flat
  line art versus painted work, at a few JPEG quality values, against the platform's per-chapter
  size cap. The first published chapter used JPEG purely to fit 20 MB per chapter, which is a
  constraint rather than a considered choice. Feeds `Manual-Output-Profiles`.

- [ ] **Can a line drawing of a 3D scene serve as a background rough?** Before sketch templates are planned:
  an assistant builds a simple room from a description, sets the camera, renders its lines, and the result
  is judged on a real panel. Two candidates, each a separate program the assistant drives: Sculta (a 3D
  modeller made for agents, with its own MCP server and a PNG renderer that draws silhouettes; a line-art
  mode of its own not seen) and Blender run without its window (*Line Art* or *Freestyle*). Measure: the time
  from the description to the image, whether the perspective and the camera are right, and whether the lines
  save the author the construction or still have to be redrawn anyway.

---

## Distribution & installer trust (no paid signing) — no release impact

Windows SmartScreen warns on our installer because it is **unsigned**. Only a paid Authenticode
certificate removes that warning — OV ≈ 200-400 USD/yr (still needs SmartScreen reputation to build up),
EV ≈ 300-700 USD/yr (instant reputation), or Azure Trusted Signing ≈ 10 USD/mo (cheapest legit,
needs a 3-yr-old org or individual verification). A self-signed cert does **not** help — Windows
doesn't trust it. **Decision: don't pay.** The items below instead give users a *verifiable* integrity
and provenance trail; they do **not** remove the SmartScreen warning (set that expectation in docs).

- [ ] **Free code signing via SignPath.io OSS** — reconsider the "don't pay" stance: SignPath's Open
  Source program grants a **free real Authenticode cert** (OV-class), which is the one option that
  actually clears the Defender `Wacatac!ml` FP.

  | option | fixes the Wacatac FP? | what it is actually for |
  |---|---|---|
  | **Sigstore** (cosign/gitsign) | **No** | Artifact/commit provenance. Not an Authenticode signature — Windows, Defender and SmartScreen ignore it for `.exe`. We already get the equivalent from the build-provenance attestation in `release.yml`. |
  | **SignPath.io OSS** | **Yes — the one** | Free, real Authenticode cert + signing pipeline for verified OSS. A genuine publisher identity is what lifts a binary out of the anonymous-unsigned ML dice-roll. |
  | **GnuPG / GPG** | **No** | Detached sigs for tags/tarballs (pairs with our SHA256SUMS). Web-of-trust; Windows ignores it for execution. |

  Caveats: approval needs their OSS verification (public repo + OSI licence — GPL-3.0 qualifies), and it
  is not instant. The free certs are **OV, not EV** — that kills "unknown publisher" and is exactly what
  stops the `Wacatac!ml` FP, but SmartScreen *download* reputation still accrues over time (only a paid
  EV cert is instant). Signing runs on their infrastructure via a GitHub Actions step.

  **Paid fallback if approval stalls:** Azure Trusted Signing ≈ $10/mo (Microsoft-run Authenticode,
  short-lived certs, especially effective vs Defender — but historically wants a 3+ year org history,
  which can block an individual dev); OV ≈ $200–400/yr, EV ≈ $300–700/yr. This does not overturn the
  standing "don't pay" decision — it records that SignPath OSS is a *free* route to a real signature,
  which the earlier "only a paid cert removes the warning" framing missed.

  **Next research step:** confirm SignPath's exact OSS eligibility criteria and how their Actions signing
  step slots into `release.yml` — sign the installer **and** the portable exe before the VirusTotal scan.

- [ ] **Submit to winget (`winget-pkgs`)** — free community channel giving users a trusted
  `winget install Platemaker` path; the manifest validates the installer's SHA-256. Cleaner than a raw
  `.exe` download (doesn't remove SmartScreen on direct download, but the winget flow is smoother).
  Consider a Scoop bucket too for the dev audience.

---
