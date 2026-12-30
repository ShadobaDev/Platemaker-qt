cmake_minimum_required(VERSION 3.25)
project(Platemaker VERSION 1.8.0 LANGUAGES CXX)

find_package(Qt6 6.8 REQUIRED COMPONENTS Core Widgets Concurrent Svg)
if(LINUX)
    find_package(Qt6 6.8 REQUIRED COMPONENTS DBus)   # the desktop's accent colour (AppTheme)
endif()

qt_standard_project_setup()

# qt_standard_project_setup() enables AUTOMOC/AUTOUIC but NOT AUTORCC — turn it on so
# the .qrc below (SVG icons) is compiled into the binary (otherwise :/icons/* is missing).
set(CMAKE_AUTORCC ON)

# Embed Windows version metadata (product name / version / company / description shown by Explorer's
# Details tab and Process Explorer), generated from the project version so it stays in sync. app.rc
# keeps the icon; this .rc adds VERSIONINFO only. Compiled by the RC tool alongside app.rc.
configure_file(app/version.rc.in "${CMAKE_CURRENT_BINARY_DIR}/version.rc" @ONLY)

qt_add_executable(Platemaker
    WIN32 MACOSX_BUNDLE
    # App entry point.
    app/main.cpp
    # App icon
    app/app.rc
    # Windows version metadata (generated from PROJECT_VERSION — see app/version.rc.in)
    "${CMAKE_CURRENT_BINARY_DIR}/version.rc"
    # Qt resources — SVG icons (close button + menu icons), compiled by AUTORCC.
    app/resources.qrc
    # Custom style — icon + text on menu-bar items.
    app/appstyle/appstyle.cpp app/appstyle/appstyle.hpp
    app/apptheme/apptheme.cpp app/apptheme/apptheme.hpp
    app/accent/accent.cpp app/accent/accent.hpp
    app/programfile/programfile.hpp

    # MainWindow — class split across per-concern .cpp (same MainWindow class).
    # Each .ui lives next to its .cpp, so AUTOUIC resolves ui_*.h by default.
    mainwindow/mainwindow.cpp mainwindow/mainwindow.hpp
    mainwindow/workspace.cpp mainwindow/projects.cpp mainwindow/render.cpp mainwindow/scripts.cpp
    mainwindow/renderbatch.cpp
    mainwindow/profiles.cpp mainwindow/templates.cpp mainwindow/about.cpp mainwindow/resources.cpp mainwindow/fonts.cpp mainwindow/package.cpp
    mainwindow/scenes.cpp mainwindow/pagetemplates.cpp mainwindow/behindprogress.cpp mainwindow/behindprogress.hpp
    mainwindow/advisories.cpp mainwindow/assistant.cpp mainwindow/assistant_script.cpp mainwindow/assistant_objects.cpp
    mainwindow/assistant_styles.cpp mainwindow/assistant_pages.cpp
    mainwindow/assistant_profiles.cpp mainwindow/assistant_scenes.cpp mainwindow/assistant.hpp
    mainwindow/mainwindow.ui

    # Project — class split across per-concern .cpp (same Project class).
    widgets/project/project.cpp widgets/project/project.hpp
    widgets/project/input.cpp widgets/project/output.cpp
    widgets/project/overlaystate.hpp
    widgets/project/project.ui

    # The undo history: one timeline, its scopes, one kind of step (QtGui only, so the unit tests build it).
    widgets/history/history.cpp widgets/history/history.hpp

    # The AI assistant's way in: MCP over a local socket (never a network one), and the bridge its client starts.
    # The socket is ours (localpipe), not Qt Network's: the application links no network library.
    mcp/localpipe.hpp
    mcp/mcptools.cpp mcp/mcptools.hpp
    mcp/mcpserver.cpp mcp/mcpserver.hpp
    mcp/mcpbridge.cpp mcp/mcpbridge.hpp
    mcp/mcpcontrol.cpp mcp/mcpcontrol.hpp
    mcp/mcpplaces.cpp mcp/mcpplaces.hpp

    # Widgets / dialogs — each in its own folder under widgets/ (.cpp/.hpp/.ui together).
    widgets/imagetile/imagetile.cpp widgets/imagetile/imagetile.hpp widgets/imagetile/imagetile.ui
    widgets/projecttile/projecttile.cpp widgets/projecttile/projecttile.hpp
    widgets/canvasprofiledialog/canvasprofiledialog.cpp widgets/canvasprofiledialog/canvasprofiledialog.hpp widgets/canvasprofiledialog/canvasprofiledialog.ui
    widgets/managecanvasprofilesdialog/managecanvasprofilesdialog.cpp widgets/managecanvasprofilesdialog/managecanvasprofilesdialog.hpp widgets/managecanvasprofilesdialog/managecanvasprofilesdialog.ui
    widgets/manageoutputprofilesdialog/manageoutputprofilesdialog.cpp widgets/manageoutputprofilesdialog/manageoutputprofilesdialog.hpp widgets/manageoutputprofilesdialog/manageoutputprofilesdialog.ui
    widgets/outputprofiledialog/outputprofiledialog.cpp widgets/outputprofiledialog/outputprofiledialog.hpp widgets/outputprofiledialog/outputprofiledialog.ui
    widgets/profilepickerdialog/profilepickerdialog.cpp widgets/profilepickerdialog/profilepickerdialog.hpp widgets/profilepickerdialog/profilepickerdialog.ui
    widgets/templatesdialog/templatesdialog.cpp widgets/templatesdialog/templatesdialog.hpp widgets/templatesdialog/templatesdialog.ui
    widgets/outputformatoptionswidget/outputformatoptionswidget.cpp widgets/outputformatoptionswidget/outputformatoptionswidget.hpp widgets/outputformatoptionswidget/outputformatoptionswidget.ui
    widgets/savednotes/savednotes.hpp
    widgets/aboutdialog/aboutdialog.cpp widgets/aboutdialog/aboutdialog.hpp widgets/aboutdialog/aboutdialog.ui
    widgets/preferencesdialog/preferencesdialog.cpp widgets/preferencesdialog/preferencesdialog.hpp
    widgets/resourcesdialog/resourcesdialog.cpp widgets/resourcesdialog/resourcesdialog.hpp
    widgets/licencedialog/licencedialog.cpp widgets/licencedialog/licencedialog.hpp widgets/licencedialog/licencedialog.ui
    widgets/renderworker/renderworker.cpp widgets/renderworker/renderworker.hpp

    # Strip editor (namespace StripEdit) — the continuous "infinite strip" authoring surface built from
    # the project's input pages (QGraphicsView), the scene item that draws and edits one overlay on it,
    # the page geometry it answers placement questions from, and its two tool-options panels.
    widgets/stripeditor/editor.cpp widgets/stripeditor/editor.hpp widgets/stripeditor/editor.ui
    widgets/stripeditor/objects/object.cpp widgets/stripeditor/objects/object.hpp
    widgets/stripeditor/objects/selection.cpp widgets/stripeditor/objects/selection.hpp
    widgets/stripeditor/objects/shapeeditmode.cpp widgets/stripeditor/objects/shapeeditmode.hpp
    widgets/stripeditor/objects/panelbinder.cpp widgets/stripeditor/objects/panelbinder.hpp
    widgets/stripeditor/objects/document.cpp widgets/stripeditor/objects/document.hpp
    widgets/stripeditor/objects/resize.cpp widgets/stripeditor/objects/resize.hpp
    widgets/stripeditor/objects/selectionchrome.cpp widgets/stripeditor/objects/selectionchrome.hpp
    widgets/stripeditor/objects/bubbleobject.cpp widgets/stripeditor/objects/bubbleobject.hpp
    widgets/stripeditor/objects/pictureobject.cpp widgets/stripeditor/objects/pictureobject.hpp
    widgets/stripeditor/objects/striplayout.cpp widgets/stripeditor/objects/striplayout.hpp
    widgets/stripeditor/canvas/pagesource.cpp widgets/stripeditor/canvas/pagesource.hpp
    widgets/stripeditor/canvas/stripitem.cpp widgets/stripeditor/canvas/stripitem.hpp
    widgets/stripeditor/canvas/canvasinput.cpp widgets/stripeditor/canvas/canvasinput.hpp
    widgets/stripeditor/canvas/sampling.cpp widgets/stripeditor/canvas/sampling.hpp
    widgets/stripeditor/objects/objectcontroller.cpp widgets/stripeditor/objects/objectcontroller.hpp
    widgets/stripeditor/objects/placement.cpp widgets/stripeditor/objects/placement.hpp
    widgets/stripeditor/objects/maskarea.cpp widgets/stripeditor/objects/maskarea.hpp
    widgets/stripeditor/objects/maskgesture.cpp widgets/stripeditor/objects/maskgesture.hpp
    widgets/stripeditor/objects/seethrough.hpp
    widgets/stripeditor/toolrail/toolregistry.cpp widgets/stripeditor/toolrail/toolregistry.hpp
    widgets/stripeditor/toolrail/toolrail.cpp widgets/stripeditor/toolrail/toolrail.hpp
    widgets/stripeditor/toolrail/colourpair.cpp widgets/stripeditor/toolrail/colourpair.hpp
    widgets/stripeditor/toolrail/cursors.cpp widgets/stripeditor/toolrail/cursors.hpp
    widgets/stripeditor/objectstack/rowglyph.cpp widgets/stripeditor/objectstack/rowglyph.hpp
    widgets/stripeditor/objectstack/objectstack.cpp widgets/stripeditor/objectstack/objectstack.hpp
    widgets/stripeditor/objectstack/objectmenu.cpp widgets/stripeditor/objectstack/objectmenu.hpp
    widgets/stripeditor/objectstack/canvasmenu.cpp widgets/stripeditor/objectstack/canvasmenu.hpp
    widgets/stripeditor/presetstore.cpp widgets/stripeditor/presetstore.hpp
    widgets/stripeditor/presets/presetsdialog.cpp widgets/stripeditor/presets/presetsdialog.hpp widgets/stripeditor/presets/presetsdialog.ui
    widgets/stripeditor/scrolledpage.hpp
    widgets/stripeditor/segmented.hpp
    widgets/stripeditor/tilesize.hpp
    widgets/stripeditor/properties/propertygroup.hpp
    widgets/stripeditor/properties/propertygroupeditor.hpp
    widgets/stripeditor/properties/fieldrows.hpp
    widgets/stripeditor/properties/blendeditor.cpp widgets/stripeditor/properties/blendeditor.hpp
    widgets/stripeditor/properties/propertygroupset.cpp widgets/stripeditor/properties/propertygroupset.hpp
    widgets/stripeditor/properties/shapeeditor.cpp widgets/stripeditor/properties/shapeeditor.hpp
    widgets/stripeditor/properties/regularpolygondialog.cpp widgets/stripeditor/properties/regularpolygondialog.hpp widgets/stripeditor/properties/regularpolygondialog.ui
    widgets/stripeditor/properties/skineditor.cpp widgets/stripeditor/properties/skineditor.hpp
    widgets/stripeditor/properties/styleeditor.cpp widgets/stripeditor/properties/styleeditor.hpp
    widgets/stripeditor/properties/effectseditor.cpp widgets/stripeditor/properties/effectseditor.hpp
    widgets/stripeditor/properties/textureeditor.cpp widgets/stripeditor/properties/textureeditor.hpp
    widgets/stripeditor/properties/paintrows.hpp
    widgets/stripeditor/properties/shadowrows.hpp
    widgets/stripeditor/properties/nexttaileditor.cpp widgets/stripeditor/properties/nexttaileditor.hpp
    widgets/stripeditor/properties/taillisteditor.cpp widgets/stripeditor/properties/taillisteditor.hpp
    widgets/stripeditor/properties/taileditor.cpp widgets/stripeditor/properties/taileditor.hpp
    widgets/stripeditor/properties/maskeditor.cpp widgets/stripeditor/properties/maskeditor.hpp
    widgets/stripeditor/properties/censoreditor.cpp widgets/stripeditor/properties/censoreditor.hpp
    widgets/stripeditor/properties/texteditor.cpp widgets/stripeditor/properties/texteditor.hpp
    widgets/stripeditor/properties/colouradjustment.cpp widgets/stripeditor/properties/colouradjustment.hpp
    widgets/stripeditor/tooloptions/gradetooloptions.cpp widgets/stripeditor/tooloptions/gradetooloptions.hpp widgets/stripeditor/tooloptions/gradetooloptions.ui
    widgets/stripeditor/tooloptions/bubbletooloptions.cpp widgets/stripeditor/tooloptions/bubbletooloptions.hpp
    widgets/stripeditor/tooloptions/tooloptionsstack.cpp widgets/stripeditor/tooloptions/tooloptionsstack.hpp
    widgets/stripeditor/tooloptions/picturetooloptions.cpp widgets/stripeditor/tooloptions/picturetooloptions.hpp
    widgets/stripeditor/tooloptions/masktooloptions.cpp widgets/stripeditor/tooloptions/masktooloptions.hpp
    widgets/stripeditor/tooloptions/censortooloptions.cpp widgets/stripeditor/tooloptions/censortooloptions.hpp
    widgets/stripeditor/objectstate/objectstate.cpp widgets/stripeditor/objectstate/objectstate.hpp
    widgets/stripeditor/objectstate/stripstate.cpp widgets/stripeditor/objectstate/stripstate.hpp
    widgets/stripeditor/objectstate/objectstatestack.cpp widgets/stripeditor/objectstate/objectstatestack.hpp
    widgets/stripeditor/objectstate/categorytabs.cpp widgets/stripeditor/objectstate/categorytabs.hpp
    widgets/collapsiblesection/collapsiblesection.cpp widgets/collapsiblesection/collapsiblesection.hpp

    # The object record — what a bubble IS (shape, text, styling), its SVG codec and its rasteriser.
    # The library composites a flat RGBA bitmap and has no text engine, so the editable source lives here.
    widgets/composition/names.cpp widgets/composition/names.hpp widgets/composition/propertygroups.hpp
    widgets/composition/composition.cpp widgets/composition/composition.hpp
    widgets/composition/elementid.cpp widgets/composition/elementid.hpp
    widgets/composition/chain.cpp widgets/composition/chain.hpp
    widgets/composition/fields.hpp
    widgets/composition/compositionstore.cpp widgets/composition/compositionstore.hpp
    widgets/composition/geometry.hpp
    widgets/composition/handles.cpp widgets/composition/handles.hpp
    widgets/composition/shapes.cpp widgets/composition/shapes.hpp
    widgets/composition/typedtext.hpp
    widgets/composition/bezier.cpp widgets/composition/bezier.hpp
    widgets/composition/styles.cpp widgets/composition/styles.hpp
    widgets/composition/edgewalk.cpp widgets/composition/edgewalk.hpp
    widgets/composition/lengthof.hpp
    widgets/composition/outline.cpp widgets/composition/outline.hpp
    widgets/composition/silhouette.cpp widgets/composition/lettering.cpp
    widgets/composition/painter.cpp widgets/composition/painter.hpp
    widgets/composition/renderlist.cpp widgets/composition/renderlist.hpp
    widgets/composition/svg.cpp widgets/composition/svg.hpp

    # The chapter's manuscript: its file, read, written and kept per project; what an arrow does to either side.
    widgets/script/scriptfile.cpp widgets/script/scriptfile.hpp
    widgets/script/retext.cpp widgets/script/retext.hpp
    widgets/script/stripdiff.cpp widgets/script/stripdiff.hpp
    widgets/script/importdiff.cpp widgets/script/importdiff.hpp widgets/script/lcs.hpp
    widgets/script/scriptstore.cpp widgets/script/scriptstore.hpp
    # The script editor: a chapter's manuscript as page-boxes and text-boxes, edited in place.
    widgets/scripteditor/scripteditor.cpp widgets/scripteditor/scripteditor.hpp
    # The storyboard: the script's panels as frames on a strip, before the chapter is drawn.
    widgets/storyboard/colourbox.hpp
    widgets/storyboard/cutting.cpp widgets/storyboard/cutting.hpp
    widgets/storyboard/pagefiles.cpp widgets/storyboard/pagefiles.hpp
    widgets/storyboard/panelpainter.cpp widgets/storyboard/panelpainter.hpp
    widgets/storyboard/scenecolours.cpp widgets/storyboard/scenecolours.hpp
    widgets/storyboard/sceneview.cpp widgets/storyboard/sceneview.hpp
    widgets/storyboard/scenechoice.cpp widgets/storyboard/scenechoice.hpp
    widgets/storyboard/sceneform.cpp widgets/storyboard/sceneform.hpp
    widgets/storyboard/scenestage.cpp widgets/storyboard/scenestage.hpp
    widgets/storyboard/scenestore.cpp widgets/storyboard/scenestore.hpp
    widgets/storyboard/storyboardcolumn.cpp widgets/storyboard/storyboardcolumn.hpp
    widgets/storyboard/storyboard.cpp widgets/storyboard/storyboard.hpp
    widgets/storyboard/storyboardstrip.cpp widgets/storyboard/storyboardstrip.hpp
    widgets/storyboard/storyboardpage.cpp widgets/storyboard/storyboardpage.hpp
    # The diff view: two sides scrolled together page by page, with the bar that ends a diff.
    widgets/diffview/diffview.cpp widgets/diffview/diffview.hpp widgets/diffview/scrollsync.hpp

    # Stage card — one step in the Project "Workflow" pipeline map (custom-painted, no .ui).
    widgets/stagecard/stagecard.cpp widgets/stagecard/stagecard.hpp

    # Flow layout — wraps items to fit the width (the strip editor's reflowing tool grid).
    widgets/flowlayout/flowlayout.cpp widgets/flowlayout/flowlayout.hpp

    # Custom dock title bar (min = dock⇄detach, max = fill screen, close) shared by all docks.
    widgets/docktitlebar/docktitlebar.cpp widgets/docktitlebar/docktitlebar.hpp

    # Dock attention: undo/redo raises the dock that shows the step, and flashes it when it was
    # somewhere other than where the user was looking.
    widgets/docktitlebar/dockattention.cpp widgets/docktitlebar/dockattention.hpp

    # Vertical label — one line of text read bottom to top (the collapsed Action panel).
    widgets/verticallabel/verticallabel.cpp widgets/verticallabel/verticallabel.hpp

    # The app's button size, one for all bars.
    widgets/barbutton/barbutton.hpp

    # Badges — the rounded chips, shared by the item-view delegates and the status bar.
    widgets/badge/badge.cpp widgets/badge/badge.hpp
    widgets/flash/flash.cpp widgets/flash/flash.hpp
    widgets/placename/placename.hpp
    widgets/pageswitcher/pageswitcher.cpp widgets/pageswitcher/pageswitcher.hpp
    widgets/badge/badgeitemdelegate.cpp widgets/badge/badgeitemdelegate.hpp
    # A scroll gesture stays on what it started on.
    widgets/wheelguard/wheelguard.cpp widgets/wheelguard/wheelguard.hpp
    # The strip editor's number boxes: − and + either side of a bar.
    widgets/numberbox/numberbox.hpp
    widgets/numberbox/numberbox.cpp
    widgets/numberbox/barvalue.hpp
    widgets/splitterhandles/splitterhandles.hpp
    widgets/profiledistinction/profiledistinction.cpp widgets/profiledistinction/profiledistinction.hpp
    widgets/profileimpact/profileimpact.cpp widgets/profileimpact/profileimpact.hpp

    # Advisories — the application-wide registry of "this will not do what you meant".
    widgets/advisories/advisories.cpp widgets/advisories/advisories.hpp
    widgets/advisories/advisorybar.cpp widgets/advisories/advisorybar.hpp

    # The workspace folder — one workspace per folder, and what may be written in it.
    widgets/workspacefolder/workspacefolder.cpp widgets/workspacefolder/workspacefolder.hpp
    widgets/workspacefolder/workspacelock.cpp widgets/workspacefolder/workspacelock.hpp
    widgets/workspacefolder/fontfiles.cpp widgets/workspacefolder/fontfiles.hpp
)

# Every class/header lives in its own folder; add each to the include path so
# basename includes (#include "canvasprofiledialog.hpp", "mainwindow.hpp", …) resolve
# from any source file regardless of folder.
target_include_directories(Platemaker PRIVATE
    ${CMAKE_CURRENT_SOURCE_DIR}/app/appstyle
    ${CMAKE_CURRENT_SOURCE_DIR}/app/apptheme
    ${CMAKE_CURRENT_SOURCE_DIR}/app/accent
    ${CMAKE_CURRENT_SOURCE_DIR}/app/programfile
    ${CMAKE_CURRENT_SOURCE_DIR}/mainwindow
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/project
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/history
    ${CMAKE_CURRENT_SOURCE_DIR}/mcp
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/imagetile
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/projecttile
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/canvasprofiledialog
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/managecanvasprofilesdialog
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/manageoutputprofilesdialog
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/outputprofiledialog
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/profilepickerdialog
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/templatesdialog
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/outputformatoptionswidget
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/savednotes
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/aboutdialog
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/preferencesdialog
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/resourcesdialog
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/licencedialog
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/renderworker
    # The strip editor is one include root: its files include each other by folder
    # (#include "objects/object.hpp"), so an include line says which screen region it reaches into.
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/stripeditor
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/stagecard
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/flowlayout
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/collapsiblesection
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/composition
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/script
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/scripteditor
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/storyboard
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/diffview
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/docktitlebar
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/verticallabel
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/badge
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/flash
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/placename
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/wheelguard
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/numberbox
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/splitterhandles
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/pageswitcher
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/barbutton
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/profiledistinction
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/profileimpact
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/advisories
    ${CMAKE_CURRENT_SOURCE_DIR}/widgets/workspacefolder
)

# The strip editor's layer rules (which region may include which), checked before every build: a
# violation stops it with file:line. Always out of date on purpose; it reads the sources in well under
# a second. The rules and their exceptions are in the script.
set(PLATEMAKER_CHECK_LAYERS
    ${CMAKE_COMMAND} "-DROOT=${CMAKE_CURRENT_SOURCE_DIR}/widgets/stripeditor"
                     -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/check_layers.cmake")
add_custom_target(check_layers ALL
    COMMAND ${PLATEMAKER_CHECK_LAYERS}
    COMMENT "Checking the strip editor's layer rules"
    VERBATIM)
add_dependencies(${PROJECT_NAME} check_layers)

# ---------------------------------------------------------------------------
# Unit tests — off by default, so an ordinary Qt Creator build is unaffected.
#
# The GUI has no test suite of its own beyond the property model: what can be tested without a window
# is the part that should not need one. See tests/gui-unit-tests/CMakeLists.txt.
# ---------------------------------------------------------------------------
# The option itself is declared further down, once libplatemaker has been found: the tests read the
# library's model headers, so its target has to exist before their directory is added.

include(FetchContent)

# ─── platemaker ────────────────────────────────────────────────────────────────
# Discovery order:
#   1. LIBPLATEMAKER_DIR cache variable — explicit local dev package (set once, cached)
#   2. find_package                     — system install or CMAKE_PREFIX_PATH
#   3. FetchContent                     — downloads pre-built package from GitHub Releases
# ───────────────────────────────────────────────────────────────────────────────
# Minimum libplatemaker version required by the GUI. A plain variable, not a cache entry: it is a
# requirement of these sources, so raising it here must reach every existing build directory.
set(LIBPLATEMAKER_VERSION "0.7.3")
set(LIBPLATEMAKER_DIR "" CACHE PATH "Path to a local platemaker dev package")
message("Local libplatemaker path: ${LIBPLATEMAKER_DIR}")

if(LIBPLATEMAKER_DIR)
    list(PREPEND CMAKE_PREFIX_PATH "${LIBPLATEMAKER_DIR}")
    message("Set libplatemaker path: ${LIBPLATEMAKER_DIR}")
endif()

# Pinned: without a minimum, an older install would configure cleanly and only fail later as confusing
# compile errors. The same variable drives the download URL below, so the required and fetched versions
# cannot drift apart. The floor is 0.7.3: a PSD template can hold further layers with masks, as the guide on a storyboard's pages. The package's config-version
# file is SameMinorVersion, so a later 0.MINOR is rejected as well.
find_package(platemaker ${LIBPLATEMAKER_VERSION} CONFIG QUIET)

if(NOT platemaker_FOUND)
    include(FetchContent)

    # Pick the dev package matching the compiler this GUI is being built with — the lib ships a
    # per-toolchain package (…-windows-msvc-… vs …-windows-mingw-…) because MSVC and MinGW are
    # ABI-incompatible (the package config's own guard rejects a mismatch). MSVC is true for
    # MSVC/clang-cl, false for MinGW/GCC.
    if(WIN32)
        if(MSVC)
            set(_pm_archive "platemaker-dev-${LIBPLATEMAKER_VERSION}-windows-msvc-release.zip")
        else()
            set(_pm_archive "platemaker-dev-${LIBPLATEMAKER_VERSION}-windows-mingw-release.zip")
        endif()
    else()
        set(_pm_archive "platemaker-dev-${LIBPLATEMAKER_VERSION}-linux-x86_64-release.tar.gz")
    endif()

    FetchContent_Declare(
        platemaker_pkg
        URL "https://github.com/ShadobaDev/PlateMaker/releases/download/${LIBPLATEMAKER_VERSION}/${_pm_archive}"
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(platemaker_pkg)
    FetchContent_GetProperties(platemaker_pkg SOURCE_DIR _pm_src)

    # The release archive extracts flat — LICENSE/bin/include/lib sit directly in
    # the source dir, with the package config at lib/cmake/platemaker/. So the
    # package root *is* _pm_src; there is no platemaker-dev-* subdirectory to glob
    # for. (Globbing for one yielded an empty list, and list(GET) on it aborted the
    # configure with "index 0 out of range" — which read like a download failure.)
    list(PREPEND CMAKE_PREFIX_PATH "${_pm_src}")
    find_package(platemaker ${LIBPLATEMAKER_VERSION} CONFIG REQUIRED)
endif()

target_link_libraries(${PROJECT_NAME} PRIVATE Platemaker::platemaker)

# ─── glbsketch ──────────────────────────────────────────────────────────────────
# Draws the storyboard's 3D scenes. Built from its sources with the application; it brings cgltf the same way.
set(GLBSKETCH_VERSION "0.1.2")
FetchContent_Declare(glbsketch
    URL      "https://github.com/ShadobaDev/glbsketch/archive/refs/tags/${GLBSKETCH_VERSION}.zip"
    URL_HASH SHA256=0f5a981b3a8f22a8378468be4427ab1d6625b3e3cfd9c87ba7319b7cfa65f571
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
block()
    set(CMAKE_AUTOMOC OFF)
    set(CMAKE_AUTOUIC OFF)
    set(CMAKE_AUTORCC OFF)
    # Optimised in a debug build too: a ray for every pixel, unoptimised, is too slow to look at.
    if(MSVC)
        string(REGEX REPLACE "/(Od|Ob0|RTC1)" "" CMAKE_CXX_FLAGS_DEBUG "${CMAKE_CXX_FLAGS_DEBUG}")
        string(APPEND CMAKE_CXX_FLAGS_DEBUG " /O2")
    else()
        string(APPEND CMAKE_CXX_FLAGS_DEBUG " -O2")
    endif()
    FetchContent_MakeAvailable(glbsketch)
endblock()
FetchContent_GetProperties(glbsketch SOURCE_DIR glbsketch_SOURCE_DIR)
target_link_libraries(${PROJECT_NAME} PRIVATE glbsketch::glbsketch)

# GUI unit tests (see the note above): here, after the library, because they borrow its include path.
option(PLATEMAKER_GUI_BUILD_TESTS "Build the GUI unit tests (GoogleTest)" OFF)
if(PLATEMAKER_GUI_BUILD_TESTS)
    enable_testing()
    add_subdirectory(tests/gui-unit-tests)
    add_test(NAME strip_editor_layers COMMAND ${PLATEMAKER_CHECK_LAYERS})
endif()

# About-dialog metadata injected as compile definitions — only the facts this app owns:
#   PLATEMAKER_GUI_VERSION  — this app's project() version
#   PLATEMAKER_GUI_LICENCE  — the GUI's own licence
#   PLATEMAKER_QT_LICENCE   — Qt's licence (Qt is linked directly, so the GUI legitimately knows it)
#   PLATEMAKER_FONT_VERSION — the version of the bundled group-title font (fonts/), also in the SBOM
#   GLBSKETCH_VERSION, CGLTF_VERSION — the libraries compiled into the application, also in the SBOM
# Keeping them here means a licence change is a one-line build-file edit, not a code hunt.
#
# libplatemaker, libvips and nlohmann/json are deliberately NOT here: the About dialog reads
# their versions and licences from the lib at runtime (buildInfo() / linkedComponents()), so the
# GUI never asserts facts about code it does not own that could silently go stale.
# SPDX identifiers (they key the licence-text files the About dialog opens).
set(PLATEMAKER_GUI_LICENCE  "GPL-3.0-only")
set(PLATEMAKER_QT_LICENCE   "LGPL-3.0-only")
set(PLATEMAKER_FONT_VERSION "2.003")
set(CGLTF_VERSION           "1.15")   # what glbsketch ${GLBSKETCH_VERSION} is built with

target_compile_definitions(${PROJECT_NAME} PRIVATE
    PLATEMAKER_GUI_VERSION="${PROJECT_VERSION}"
    PLATEMAKER_GUI_LICENCE="${PLATEMAKER_GUI_LICENCE}"
    PLATEMAKER_QT_LICENCE="${PLATEMAKER_QT_LICENCE}"
    PLATEMAKER_FONT_VERSION="${PLATEMAKER_FONT_VERSION}"
    GLBSKETCH_VERSION="${GLBSKETCH_VERSION}"
    CGLTF_VERSION="${CGLTF_VERSION}")

# -----------------------------------------------------------------------------
# Product SBOM + licence texts (credits/)
#
# The lib ships its own SPDX SBOM (libplatemaker + libvips + nlohmann/json) and the licence
# texts, located via platemaker_CREDITS_DIR from its package config. Here we MERGE that into a
# product-level SBOM: keep the lib's packages verbatim (so the GUI never re-declares code it does
# not own), append the two components the GUI itself links — Qt and Platemaker — and rewrite the
# relationship graph with Platemaker at the root. This mirrors what Yocto's image-level SBOM does
# (merge the component documents into one), done here with CMake's own string(JSON) — no extra
# tool. The result is the machine-readable inventory (CRA / commercial consumers) that ships
# beside the licence texts the LGPL requires us to distribute.
# -----------------------------------------------------------------------------
if(NOT DEFINED platemaker_CREDITS_DIR OR NOT EXISTS "${platemaker_CREDITS_DIR}/sbom.spdx.json")
    message(FATAL_ERROR "libplatemaker package has no credits/sbom.spdx.json "
        "(platemaker_CREDITS_DIR='${platemaker_CREDITS_DIR}'). Update the lib package to >= 0.2.2.")
endif()

# credits/ is assembled at configure time, so a reinstalled lib must re-run configure — otherwise the
# build keeps the previous lib's licence set (a new component would show "not bundled").
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${platemaker_CREDITS_DIR}/sbom.spdx.json")

set(_pm_app_credits "${CMAKE_BINARY_DIR}/credits")
file(REMOVE_RECURSE "${_pm_app_credits}")
file(MAKE_DIRECTORY "${_pm_app_credits}/licenses")

# Licence texts: take the lib's set, add Platemaker's own (GPL-3.0). Qt (LGPL-3.0-only) shares the
# LGPL-3.0 body the lib already ships (LGPL-3.0-or-later.txt), so the viewer maps it there — no
# duplicate file.
file(COPY "${platemaker_CREDITS_DIR}/licenses/" DESTINATION "${_pm_app_credits}/licenses")
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/LICENSE"
               "${_pm_app_credits}/licenses/GPL-3.0-only.txt" COPYONLY)
# The bundled group-title font: the OFL asks for its copyright notice and licence beside every copy.
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/fonts/OFL.txt"
               "${_pm_app_credits}/licenses/OFL-1.1.txt" COPYONLY)
# The two compiled in, each with its own copyright notice.
FetchContent_GetProperties(cgltf SOURCE_DIR _pm_cgltf)
configure_file("${glbsketch_SOURCE_DIR}/LICENSE.MIT" "${_pm_app_credits}/licenses/glbsketch.MIT.txt" COPYONLY)
configure_file("${_pm_cgltf}/LICENSE" "${_pm_app_credits}/licenses/cgltf.MIT.txt" COPYONLY)
# The mannequins are free of Platemaker's own licence, and may be taken out of it.
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/mcp/mannequin-source/LICENCE-mannequins.txt"
               "${_pm_app_credits}/licenses/mannequins.CC0-1.0.txt" COPYONLY)
# Their hands and feet: CC0 asks for nothing, this says where they are from.
configure_file("${CMAKE_CURRENT_SOURCE_DIR}/mcp/mannequin-source/LICENCE-hands-and-feet.txt"
               "${_pm_app_credits}/licenses/prototyping-mannequin.CC0-1.0.txt" COPYONLY)

# The lib's Windows package also ships a human THIRD-PARTY-NOTICES.txt (the full bundled DLL graph:
# glib, libpng, libimagequant, …). Carry it into the product credits so it reaches the installed app
# and the About dialog's "full notices" link. (Absent on a Linux/system-libvips lib package.)
if(EXISTS "${platemaker_CREDITS_DIR}/THIRD-PARTY-NOTICES.txt")
    file(COPY "${platemaker_CREDITS_DIR}/THIRD-PARTY-NOTICES.txt" DESTINATION "${_pm_app_credits}")
endif()

# Merge the SBOM with string(JSON): keep the lib's packages[], append Qt + Platemaker, rewrite the
# relationships and the document identity to describe the product.
file(READ "${platemaker_CREDITS_DIR}/sbom.spdx.json" _pm_sbom)
string(JSON _pm_npkg LENGTH "${_pm_sbom}" packages)

set(_pm_qt_pkg "{
  \"SPDXID\": \"SPDXRef-Package-Qt\",
  \"name\": \"Qt\",
  \"versionInfo\": \"${Qt6_VERSION}\",
  \"supplier\": \"Organization: The Qt Company\",
  \"downloadLocation\": \"https://github.com/qt/qtbase\",
  \"filesAnalyzed\": false,
  \"licenseConcluded\": \"LGPL-3.0-only\",
  \"licenseDeclared\": \"LGPL-3.0-only\",
  \"copyrightText\": \"NOASSERTION\",
  \"externalRefs\": [ { \"referenceCategory\": \"PACKAGE-MANAGER\", \"referenceType\": \"purl\", \"referenceLocator\": \"pkg:github/qt/qtbase@${Qt6_VERSION}\" } ]
}")
set(_pm_app_pkg "{
  \"SPDXID\": \"SPDXRef-Package-Platemaker\",
  \"name\": \"Platemaker\",
  \"versionInfo\": \"${PROJECT_VERSION}\",
  \"supplier\": \"Person: Bartlomiej Mucha (shadobadev@gmail.com)\",
  \"downloadLocation\": \"https://github.com/ShadobaDev/Platemaker-qt\",
  \"filesAnalyzed\": false,
  \"licenseConcluded\": \"GPL-3.0-only\",
  \"licenseDeclared\": \"GPL-3.0-only\",
  \"copyrightText\": \"Copyright (c) 2026 Bartlomiej Mucha <shadobadev@gmail.com>\",
  \"externalRefs\": [ { \"referenceCategory\": \"PACKAGE-MANAGER\", \"referenceType\": \"purl\", \"referenceLocator\": \"pkg:github/ShadobaDev/Platemaker-qt@${PROJECT_VERSION}\" } ]
}")
string(JSON _pm_sbom SET "${_pm_sbom}" packages "${_pm_npkg}" "${_pm_qt_pkg}")
math(EXPR _pm_npkg1 "${_pm_npkg}+1")
string(JSON _pm_sbom SET "${_pm_sbom}" packages "${_pm_npkg1}" "${_pm_app_pkg}")
set(_pm_font_pkg "{
  \"SPDXID\": \"SPDXRef-Package-AlegreyaSansSC\",
  \"name\": \"Alegreya Sans SC\",
  \"versionInfo\": \"${PLATEMAKER_FONT_VERSION}\",
  \"supplier\": \"Organization: Huerta Tipografica\",
  \"downloadLocation\": \"https://github.com/huertatipografica/Alegreya-Sans\",
  \"filesAnalyzed\": false,
  \"licenseConcluded\": \"OFL-1.1\",
  \"licenseDeclared\": \"OFL-1.1\",
  \"copyrightText\": \"Copyright 2013 The Alegreya Sans Project Authors\"
}")
math(EXPR _pm_npkg2 "${_pm_npkg}+2")
string(JSON _pm_sbom SET "${_pm_sbom}" packages "${_pm_npkg2}" "${_pm_font_pkg}")

# Product relationships: KEEP the lib's graph intact — libplatemaker → libvips / nlohmann AND the
# whole bundled-DLL closure (libvips → glib, libpng, … plus the compiler-runtime edges) that the lib
# SBOM now carries — then re-root the document on Platemaker and add the two edges the GUI owns.
# (An earlier version REPLACED the array wholesale, which dropped every bundled-DLL edge and left the
# packages as orphans — so this must augment, not overwrite.)
string(JSON _pm_sbom SET "${_pm_sbom}" relationships 0 relatedSpdxElement
       "\"SPDXRef-Package-Platemaker\"")   # relationships[0] is DOCUMENT DESCRIBES … → Platemaker now
string(JSON _pm_nrel LENGTH "${_pm_sbom}" relationships)
string(JSON _pm_sbom SET "${_pm_sbom}" relationships "${_pm_nrel}"
       "{ \"spdxElementId\": \"SPDXRef-Package-Platemaker\", \"relationshipType\": \"DEPENDS_ON\", \"relatedSpdxElement\": \"SPDXRef-Package-libplatemaker\" }")
math(EXPR _pm_nrel1 "${_pm_nrel}+1")
string(JSON _pm_sbom SET "${_pm_sbom}" relationships "${_pm_nrel1}"
       "{ \"spdxElementId\": \"SPDXRef-Package-Platemaker\", \"relationshipType\": \"DEPENDS_ON\", \"relatedSpdxElement\": \"SPDXRef-Package-Qt\" }")
math(EXPR _pm_nrel2 "${_pm_nrel}+2")
string(JSON _pm_sbom SET "${_pm_sbom}" relationships "${_pm_nrel2}"
       "{ \"spdxElementId\": \"SPDXRef-Package-Platemaker\", \"relationshipType\": \"CONTAINS\", \"relatedSpdxElement\": \"SPDXRef-Package-AlegreyaSansSC\" }")

# The libraries compiled in: glbsketch, and cgltf inside it.
function(_pm_sbom_add list item)
    string(JSON n LENGTH "${_pm_sbom}" ${list})
    string(JSON sbom SET "${_pm_sbom}" ${list} ${n} "${item}")
    set(_pm_sbom "${sbom}" PARENT_SCOPE)
endfunction()
foreach(_pm_one IN ITEMS
        "glbsketch|${GLBSKETCH_VERSION}|ShadobaDev/glbsketch|Person: Bartlomiej Mucha (shadobadev@gmail.com)|Copyright (c) 2026 Bartlomiej Mucha <shadobadev@gmail.com>|Platemaker"
        "cgltf|${CGLTF_VERSION}|jkuhlmann/cgltf|Person: Johannes Kuhlmann|Copyright (c) 2018-2021 Johannes Kuhlmann|glbsketch")
    string(REPLACE "|" ";" _pm_one "${_pm_one}")
    list(GET _pm_one 0 _pm_name)
    list(GET _pm_one 1 _pm_version)
    list(GET _pm_one 2 _pm_repo)
    list(GET _pm_one 3 _pm_supplier)
    list(GET _pm_one 4 _pm_copyright)
    list(GET _pm_one 5 _pm_in)
    _pm_sbom_add(packages "{
  \"SPDXID\": \"SPDXRef-Package-${_pm_name}\",
  \"name\": \"${_pm_name}\",
  \"versionInfo\": \"${_pm_version}\",
  \"supplier\": \"${_pm_supplier}\",
  \"downloadLocation\": \"https://github.com/${_pm_repo}\",
  \"filesAnalyzed\": false,
  \"licenseConcluded\": \"MIT\",
  \"licenseDeclared\": \"MIT\",
  \"copyrightText\": \"${_pm_copyright}\",
  \"externalRefs\": [ { \"referenceCategory\": \"PACKAGE-MANAGER\", \"referenceType\": \"purl\", \"referenceLocator\": \"pkg:github/${_pm_repo}@${_pm_version}\" } ]
}")
    _pm_sbom_add(relationships
        "{ \"spdxElementId\": \"SPDXRef-Package-${_pm_in}\", \"relationshipType\": \"CONTAINS\", \"relatedSpdxElement\": \"SPDXRef-Package-${_pm_name}\" }")
endforeach()

# What the mannequin's hands and feet are made of. The page gives it no version: the sum tells which file it was.
file(SHA256 "${CMAKE_CURRENT_SOURCE_DIR}/mcp/mannequin-source/prototyping-mannequin.gltf" _pm_sum)
_pm_sbom_add(packages "{
  \"SPDXID\": \"SPDXRef-Package-PrototypingMannequin\",
  \"name\": \"Prototyping Mannequin\",
  \"supplier\": \"Person: burning_barb\",
  \"downloadLocation\": \"https://burning-barb.itch.io/mannequin\",
  \"filesAnalyzed\": false,
  \"checksums\": [ { \"algorithm\": \"SHA256\", \"checksumValue\": \"${_pm_sum}\" } ],
  \"licenseConcluded\": \"CC0-1.0\",
  \"licenseDeclared\": \"CC0-1.0\",
  \"copyrightText\": \"NONE\"
}")
_pm_sbom_add(relationships
    "{ \"spdxElementId\": \"SPDXRef-Package-Platemaker\", \"relationshipType\": \"CONTAINS\", \"relatedSpdxElement\": \"SPDXRef-Package-PrototypingMannequin\" }")

string(TIMESTAMP _pm_sbom_stamp "%Y%m%d%H%M%S" UTC)
string(JSON _pm_sbom SET "${_pm_sbom}" name "\"Platemaker-${PROJECT_VERSION}\"")
string(JSON _pm_sbom SET "${_pm_sbom}" documentNamespace
       "\"https://github.com/ShadobaDev/Platemaker-qt/spdx/Platemaker-${PROJECT_VERSION}-${_pm_sbom_stamp}\"")
file(WRITE "${_pm_app_credits}/sbom.spdx.json" "${_pm_sbom}")

# Ship credits/ beside the executable (installed) and copy it into the build tree so the in-app
# viewer works when running from Qt Creator without installing.
install(DIRECTORY "${_pm_app_credits}/" DESTINATION "${CMAKE_INSTALL_BINDIR}/credits")
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${_pm_app_credits}" "$<TARGET_FILE_DIR:${PROJECT_NAME}>/credits"
    COMMENT "Copying credits/ (SBOM + licences) next to the executable"
    VERBATIM
)

# assistant/: what the AI assistant reads from the disk, the scripts it makes a 3D scene and its people with (scene_guide
# tells where they are) and the mannequins they pose. Read-only once installed: they are imported, not changed. A changed
# file links the program anew, so that the copy beside it is new as well.
set(_pm_assistant scene_example.py mannequin.py)
foreach(_pm_body woman man teen-girl teen-boy child)
    list(APPEND _pm_assistant mannequin-${_pm_body}.glb mannequin-${_pm_body}.json)
endforeach()
list(TRANSFORM _pm_assistant PREPEND "${CMAKE_CURRENT_SOURCE_DIR}/mcp/")
install(FILES ${_pm_assistant} DESTINATION "${CMAKE_INSTALL_BINDIR}/assistant"
    PERMISSIONS OWNER_READ GROUP_READ WORLD_READ)
set_property(TARGET ${PROJECT_NAME} APPEND PROPERTY LINK_DEPENDS ${_pm_assistant})
add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E make_directory "$<TARGET_FILE_DIR:${PROJECT_NAME}>/assistant"
    COMMAND ${CMAKE_COMMAND} -E copy_if_different ${_pm_assistant} "$<TARGET_FILE_DIR:${PROJECT_NAME}>/assistant"
    COMMENT "Copying the assistant's scripts next to the executable"
    VERBATIM
)

# Windows: copy platemaker.dll and all libvips runtime DLLs next to the executable
if(WIN32)
    add_custom_command(TARGET ${PROJECT_NAME} POST_BUILD
        COMMAND ${CMAKE_COMMAND} -E copy_directory
            "$<TARGET_FILE_DIR:Platemaker::platemaker>"
            "$<TARGET_FILE_DIR:${PROJECT_NAME}>"
        COMMENT "Copying platemaker runtime DLLs"
        VERBATIM
    )
endif()

target_link_libraries(Platemaker
    PRIVATE
        Qt::Core
        Qt::Widgets
        Qt::Concurrent
        Qt::Svg   # pulls in the qsvg image plugin (SVG icons) — windeployqt deploys it
)
if(WIN32)
    # DirectWrite: which files an installed font is made of, for the workspace package (fontfiles.cpp).
    target_link_libraries(Platemaker PRIVATE dwrite)
endif()
if(LINUX)
    target_link_libraries(Platemaker PRIVATE Qt::DBus)
    # DT_RPATH, not DT_RUNPATH: a package carries libvips and what it needs, distribution libraries with no path of
    # their own, and only an RPATH of the program is searched for the libraries of its libraries.
    target_link_options(Platemaker PRIVATE -Wl,--disable-new-dtags)
endif()
# The AI assistant's local socket, per system: a named pipe (advapi32 for its DACL) or a Unix-domain socket.
if(WIN32)
    target_sources(Platemaker PRIVATE mcp/localpipe_win.cpp)
    target_link_libraries(Platemaker PRIVATE advapi32)
else()
    target_sources(Platemaker PRIVATE mcp/localpipe_unix.cpp)
endif()

# A switch over an enum with no default must name every value: a table such as categoryOf() then fails to build
# until a value added later is given its place, instead of falling through unseen.
if(MSVC)
    target_compile_options(Platemaker PRIVATE /we4062)
else()
    target_compile_options(Platemaker PRIVATE -Werror=switch)
endif()

install(TARGETS Platemaker
    BUNDLE  DESTINATION .
    RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)

# Linux: Qt deploys the X11 platform plugin only, so Wayland's is asked for by name; the plugins for a screen with
# no desktop on it stay out.
if(LINUX)
    set(_pm_platform_plugins INCLUDE_PLUGINS qwayland)
    set(_pm_no_desktop egldeviceintegrations)
endif()

qt_generate_deploy_app_script(
    TARGET Platemaker
    OUTPUT_SCRIPT deploy_script
    NO_UNSUPPORTED_PLATFORM_ERROR
    # Do NOT let windeployqt bundle the compiler runtime. For MSVC that means the ~25 MB
    # vc_redist.x64.exe (a full nested installer-exe) is skipped — it bloated the installer to ~52 MB and
    # its dropper-like shape tripped Defender's Wacatac ML on the installer. The MSVC runtime is instead
    # shipped app-local via InstallRequiredSystemLibraries below (a few small DLLs). For MinGW the runtime
    # comes from the lib package's own bin/ plus the MSYS2 override below.
    NO_COMPILER_RUNTIME

    # The app is a Qt Widgets image tool — no networking, no touch input. windeployqt otherwise pulls the
    # generic 'qtuiotouchplugin', which drags in Qt6Network.dll + the TLS/network-info backends
    # (qschannelbackend, qcertonlybackend, qnetworklistmanager). Shipping an unused network+TLS stack is
    # dead weight and part of the "can exfiltrate data" profile AV/ML heuristics weight; dropping those
    # plugin types (Qt 6.10+) also removes the Qt6Network.dll dependency they pulled in.
    EXCLUDE_PLUGIN_TYPES generic tls networkinformation ${_pm_no_desktop}
    ${_pm_platform_plugins}
)
install(SCRIPT ${deploy_script})   # windeployqt — deploys Qt's DLLs (not the compiler runtime; see above)

# ─── Install platemaker's own runtime DLLs LAST ────────────────────────────────
# windeployqt (above) ships its own copies of libgcc_s_seh-1.dll / libwinpthread-1.dll
# / libstdc++-6.dll from Qt's bundled MinGW toolchain. platemaker/libuhdr were built
# with a different MinGW (MSYS2 mingw64) whose ABI is incompatible (missing symbols
# like pthread_cond_timedwait64). These install() calls MUST run after
# install(SCRIPT ${deploy_script}) above so they win the "last one wins" file copy,
# overwriting windeployqt's incompatible runtime DLLs with the matching ones.
if(WIN32)
    # All of platemaker's own runtime DLLs (libvips, libuhdr, etc.) — same folder
    # the POST_BUILD step already copies from.
    install(DIRECTORY "$<TARGET_FILE_DIR:Platemaker::platemaker>/"
        DESTINATION ${CMAKE_INSTALL_BINDIR}
        FILES_MATCHING PATTERN "*.dll"
    )

    # MinGW only: platemaker/libuhdr were built with MSYS2 MinGW64 — its compiler runtime DLLs
    # (winpthreads/libgcc) are not part of the platemaker package itself, but Platemaker.exe needs an
    # ABI-matching copy of them at install time, or it fails to load libuhdr-1.dll with
    # "punktu wejścia procedury pthread_cond_timedwait64". The MSVC build has no MinGW runtime — skip.
    if(MINGW)
        set(PLATEMAKER_MSYS2_MINGW64_BIN "C:/msys64/mingw64/bin" CACHE PATH
            "bin/ dir of the MSYS2 MinGW64 toolchain platemaker/libuhdr were built with")
        if(EXISTS "${PLATEMAKER_MSYS2_MINGW64_BIN}/libwinpthread-1.dll")
            install(FILES
                "${PLATEMAKER_MSYS2_MINGW64_BIN}/libwinpthread-1.dll"
                "${PLATEMAKER_MSYS2_MINGW64_BIN}/libgcc_s_seh-1.dll"
                DESTINATION ${CMAKE_INSTALL_BINDIR}
            )
        else()
            message(WARNING "MSYS2 MinGW64 runtime not found at ${PLATEMAKER_MSYS2_MINGW64_BIN} — "
                             "Platemaker.exe may fail to load libuhdr-1.dll on machines without MSYS2.")
        endif()
    endif()

    # MSVC only: ship the Visual C++ runtime app-local (vcruntime140*.dll, msvcp140.dll — a few small
    # DLLs) instead of the ~25 MB vc_redist.x64.exe that NO_COMPILER_RUNTIME (above) disabled. This is the
    # canonical CMake mechanism and Microsoft-supported app-local redistribution; it keeps the installer
    # lean and drops the nested-installer-exe shape that tripped Defender's Wacatac ML on the installer.
    if(MSVC)
        set(CMAKE_INSTALL_SYSTEM_RUNTIME_DESTINATION "${CMAKE_INSTALL_BINDIR}")
        include(InstallRequiredSystemLibraries)
    endif()
endif()

# --- Inno Setup installer target -------------------------------------------
if(WIN32)
    find_program(ISCC_EXECUTABLE ISCC
        PATHS
            "C:/Program Files (x86)/Inno Setup 6"
            "C:/Program Files/Inno Setup 6"
            "$ENV{LOCALAPPDATA}/Programs/Inno Setup 6"
        DOC "Inno Setup compiler (ISCC.exe)"
    )

    set(INSTALLER_INSTALL_PREFIX "${CMAKE_CURRENT_SOURCE_DIR}/install"
        CACHE PATH "Staging prefix used by cmake --install before Inno Setup packaging")

    if(ISCC_EXECUTABLE)
        # Paths of the artifact Inno Setup emits (OutputDir / OutputBaseFilename in Platemaker.iss)
        # and the checksum file we write beside it. Keep in sync with Platemaker.iss if those change.
        set(_pm_installer_exe
            "${CMAKE_CURRENT_SOURCE_DIR}/installer-output/Platemaker-${PROJECT_VERSION}-Setup.exe")
        set(_pm_checksums
            "${CMAKE_CURRENT_SOURCE_DIR}/installer-output/Platemaker-${PROJECT_VERSION}-SHA256SUMS.txt")

        add_custom_target(installer
            DEPENDS Platemaker
            COMMAND ${CMAKE_COMMAND} --install "${CMAKE_BINARY_DIR}"
                    --prefix "${INSTALLER_INSTALL_PREFIX}"
            COMMAND ${ISCC_EXECUTABLE}
                    "/DMyAppVersion=${PROJECT_VERSION}"
                    "${CMAKE_CURRENT_SOURCE_DIR}/Platemaker.iss"
            # Emit SHA256SUMS.txt next to the installer (sha256sum format) for release verification.
            COMMAND ${CMAKE_COMMAND}
                    "-DINSTALLER_FILE=${_pm_installer_exe}"
                    "-DOUTPUT=${_pm_checksums}"
                    -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/make_checksums.cmake"
            WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
            COMMENT "Installing, packaging and checksumming Platemaker ${PROJECT_VERSION}..."
            VERBATIM
        )
        message(STATUS "Inno Setup found: ${ISCC_EXECUTABLE} -- run: cmake --build . --target installer")
    else()
        message(STATUS "Inno Setup not found -- install via: winget install JRSoftware.InnoSetup")
    endif()

    # --- Portable ZIP target (no Inno Setup needed) --------------------------
    # Same staged install/ tree as the installer, flattened so the exe sits at the folder root after unzip
    # (no digging into bin/). Reuses make_checksums.cmake for the .zip's SHA256SUMS; zips with the built-in
    # `cmake -E tar` (no external zip tool). Output lands in installer-output/ beside the setup exe.
    set(_pm_portable_out "${CMAKE_CURRENT_SOURCE_DIR}/installer-output")
    set(_pm_portable_zip  "${_pm_portable_out}/Platemaker-${PROJECT_VERSION}-portable.zip")
    set(_pm_portable_sums "${_pm_portable_out}/Platemaker-${PROJECT_VERSION}-portable-SHA256SUMS.txt")

    add_custom_target(portable
        DEPENDS Platemaker
        COMMAND ${CMAKE_COMMAND} --install "${CMAKE_BINARY_DIR}"
                --prefix "${INSTALLER_INSTALL_PREFIX}"
        COMMAND ${CMAKE_COMMAND}
                "-DSRC=${INSTALLER_INSTALL_PREFIX}"
                "-DVERSION=${PROJECT_VERSION}"
                "-DDEST=${_pm_portable_out}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/make_portable.cmake"
        # chdir into the output dir so the archive stores the top-level Platemaker-<ver>/ folder, not an
        # absolute path. --format=zip is CMake's own libarchive — no external zip tool.
        COMMAND ${CMAKE_COMMAND} -E chdir "${_pm_portable_out}"
                ${CMAKE_COMMAND} -E tar cf "Platemaker-${PROJECT_VERSION}-portable.zip" --format=zip
                "Platemaker-${PROJECT_VERSION}"
        COMMAND ${CMAKE_COMMAND}
                "-DINSTALLER_FILE=${_pm_portable_zip}"
                "-DOUTPUT=${_pm_portable_sums}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/make_checksums.cmake"
        WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
        COMMENT "Building portable ZIP for Platemaker ${PROJECT_VERSION}..."
        VERBATIM
    )
    message(STATUS "Portable ZIP target available -- run: cmake --build . --target portable")
endif()

