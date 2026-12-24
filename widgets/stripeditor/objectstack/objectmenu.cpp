#include "objectstack/objectmenu.hpp"

#include "objectstack/canvasmenu.hpp"

#include "objects/object.hpp"
#include "objects/objectcontroller.hpp"
#include "objects/striplayout.hpp"
#include "presetstore.hpp"
#include "properties/blendeditor.hpp"   // blendModes(): the menu and OBJECT STATE's row name the modes from one list
#include "properties/propertygroup.hpp"
#include "toolrail/colourpair.hpp"

#include <QAction>
#include <QFileDialog>
#include <QFileInfo>
#include <QGraphicsView>
#include <QIcon>
#include <QInputDialog>
#include <QKeySequence>
#include <QMenu>
#include <QMessageBox>
#include <QKeyEvent>
#include <QMouseEvent>
#include <QTimer>

#include <algorithm>
#include <optional>
#include <utility>

namespace StripEdit {

ObjectMenu::ObjectMenu(ObjectController& objects, const StripLayout& layout, PresetStore& presets,
                       QWidget* tree, QGraphicsView* view, QWidget* dialogParent, QObject* parent)
    : QObject(parent)
    , m_objects(objects)
    , m_layout(layout)
    , m_presets(presets)
    , m_tree(tree)
    , m_view(view)
    , m_dialogParent(dialogParent)
{
    // Duplicate / Delete as real QActions: Qt::ActionsContextMenu then builds the list's right-click
    // menu from them for free, and the same objects carry the keyboard shortcuts. They are added to
    // the canvas as well, so they work wherever the bubble was selected — but scoped per widget, so
    // Delete keeps deleting characters while the panel's text box has focus.
    m_actDuplicate = new QAction(tr("Duplicate"), this);
    m_actDuplicate->setObjectName(QStringLiteral("actDuplicate"));
    m_actDuplicate->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_D));
    m_actDuplicate->setShortcutContext(Qt::WidgetShortcut);
    connect(m_actDuplicate, &QAction::triggered, &m_objects, &ObjectController::duplicateSelectedOverlay);

    m_presetMenu = new QMenu(tr("Apply preset"), dialogParent);
    m_presetMenu->setObjectName(QStringLiteral("presetMenu"));
    connect(m_presetMenu, &QMenu::aboutToShow, this, &ObjectMenu::rebuildPresetMenu);

    m_reanchorMenu = new QMenu(tr("Re-anchor to"), dialogParent);
    m_reanchorMenu->setObjectName(QStringLiteral("reanchorMenu"));
    connect(m_reanchorMenu, &QMenu::aboutToShow, this, &ObjectMenu::rebuildReanchorMenu);

    // Blend, at last reachable. Built once; which entry is ticked is decided when it opens, because that
    // is the only moment it can be true.
    m_blendMenu = new QMenu(tr("Blend"), dialogParent);
    m_blendMenu->setObjectName(QStringLiteral("blendMenu"));
    for (const auto& [mode, name] : blendModes()) {
        QAction* a = m_blendMenu->addAction(name);
        a->setObjectName(QStringLiteral("blend%1").arg(static_cast<int>(mode)));
        a->setCheckable(true);
        a->setData(static_cast<int>(mode));
        connect(a, &QAction::triggered, this, [this, mode] { m_objects.setSelectionBlend(mode); });
    }
    connect(m_blendMenu, &QMenu::aboutToShow, this, [this] {
        // Ticked from the same answer OBJECT STATE's row shows: with a set that disagrees, nothing is ticked
        // and the row says *Mixed*. One question, one computation.
        const auto shared = m_objects.selectionBlend();
        for (QAction* a : m_blendMenu->actions())
            a->setChecked(shared && a->data().toInt() == static_cast<int>(*shared));
    });

    // The pair, spent from the menu as well as from the canvas — the gesture the bucket offers is easy to
    // miss, and an entry that names it is how it stops being folklore.
    m_actFill = new QAction(tr("Fill with primary colour"), this);
    m_actFill->setObjectName(QStringLiteral("actFill"));
    connect(m_actFill, &QAction::triggered, this, [this] {
        if (m_colours)
            m_objects.applyColourToSelection(m_colours->primary(), Geometry::Part::Fill);
    });
    m_actOutline = new QAction(tr("Outline with secondary colour"), this);
    m_actOutline->setObjectName(QStringLiteral("actOutline"));
    connect(m_actOutline, &QAction::triggered, this, [this] {
        if (m_colours)
            m_objects.applyColourToSelection(m_colours->secondary(), Geometry::Part::Outline);
    });

    m_actResetLook = new QAction(tr("Reset to default"), this);
    m_actResetLook->setObjectName(QStringLiteral("actResetLook"));
    connect(m_actResetLook, &QAction::triggered, this, &ObjectMenu::resetLookRequested);

    m_actSavePreset = new QAction(tr("Save as preset…"), this);
    m_actSavePreset->setObjectName(QStringLiteral("actSavePreset"));
    connect(m_actSavePreset, &QAction::triggered, this, &ObjectMenu::saveSelectionAsPreset);

    // **Convert crosses the one boundary there is.** An object either has a silhouette — to fill, to
    // roughen, to grow tails from — or it has not, and that decides which property groups it carries at
    // all. *Which* silhouette is a property, edited in OBJECT STATE or brought by *Apply preset ▸*; it has no
    // business in a menu about kinds. Two entries, therefore, not ten.
    //
    // A menu offers only what applies to every selected object, and here that intersection is either
    // both or neither: every authored object can become either
    // kind, and something that is not an authored object — imported artwork, or a tail — can become
    // nothing, which is what greys the menu.
    m_convertMenu = new QMenu(tr("Convert to"), dialogParent);
    m_convertMenu->setObjectName(QStringLiteral("convertMenu"));
    m_actToText   = m_convertMenu->addAction(tr("Text"));
    m_actToText->setCheckable(true);
    connect(m_actToText, &QAction::triggered, this,
            [this] {
                ShapeProperties text;
                text.kind = ShapeProperties::Kind::None;
                m_objects.convertSelectionTo(text);
            });
    m_actToBalloon = m_convertMenu->addAction(tr("Balloon"));
    m_actToBalloon->setCheckable(true);
    // The silhouette it arrives at is the one the tool's options are set to, so there is one answer to
    // "which balloon" and not two.
    connect(m_actToBalloon, &QAction::triggered, this, [this] {
        m_objects.convertSelectionTo(m_objects.toolBalloonShape());
    });
    connect(m_convertMenu, &QMenu::aboutToShow, this, [this] {
        // Ticked only when the selection agrees, exactly as Blend is: with a set that disagrees,
        // nothing is ticked, which is the same answer OBJECT STATE gives when it says Mixed. The tick is on
        // the *kind*, so any silhouette ticks Balloon — the shape tiles say which one.
        std::optional<bool> shaped;
        bool                agree = true;
        for (const QString& uid : std::as_const(m_objects.selectedOverlays())) {
            if (m_objects.carriers().contains(uid) || !m_objects.isParametric(uid))
                continue;
            const bool hasShape = m_objects.compositionOf(uid).balloon.has_value();
            if (!shaped)
                shaped = hasShape;
            else if (*shaped != hasShape)
                agree = false;
        }
        m_actToText->setChecked(shaped && agree && !*shaped);
        m_actToBalloon->setChecked(shaped && agree && *shaped);
    });

    m_actForward = new QAction(tr("Bring forward"), this);
    m_actForward->setObjectName(QStringLiteral("actForward"));
    connect(m_actForward, &QAction::triggered, this, [this] { m_objects.moveSelectedInStack(true); });
    m_actBackward = new QAction(tr("Send back"), this);
    m_actBackward->setObjectName(QStringLiteral("actBackward"));
    connect(m_actBackward, &QAction::triggered, this, [this] { m_objects.moveSelectedInStack(false); });
    m_actToFront = new QAction(tr("Bring to front"), this);
    m_actToFront->setObjectName(QStringLiteral("actToFront"));
    connect(m_actToFront, &QAction::triggered, this, [this] { m_objects.moveSelectedInStack(true, true); });
    m_actToBack = new QAction(tr("Send to back"), this);
    m_actToBack->setObjectName(QStringLiteral("actToBack"));
    connect(m_actToBack, &QAction::triggered, this, [this] { m_objects.moveSelectedInStack(false, true); });

    // Groups: made of the selection, and taken apart. A group row picked in the stack is its members, so the same
    // entries act on it.
    m_actGroup = new QAction(tr("Group"), this);
    m_actGroup->setObjectName(QStringLiteral("actGroup"));
    m_actGroup->setShortcut(QKeySequence(Qt::CTRL | Qt::Key_G));
    m_actGroup->setShortcutContext(Qt::WidgetShortcut);
    connect(m_actGroup, &QAction::triggered, &m_objects, &ObjectController::groupSelection);
    m_addToGroupMenu = new QMenu(tr("Add to group"), dialogParent);
    m_addToGroupMenu->setObjectName(QStringLiteral("addToGroupMenu"));
    connect(m_addToGroupMenu, &QMenu::aboutToShow, this, [this] {
        m_addToGroupMenu->clear();
        for (const auto& g : m_objects.groups()) {
            const QString uid = QString::fromStdString(g.uid);
            connect(m_addToGroupMenu->addAction(QString::fromStdString(g.name)), &QAction::triggered, this,
                    [this, uid] { m_objects.addSelectionToGroup(uid); });
        }
    });
    m_actUngroupFrom = new QAction(tr("Remove from group"), this);
    m_actUngroupFrom->setObjectName(QStringLiteral("actUngroupFrom"));
    connect(m_actUngroupFrom, &QAction::triggered, &m_objects, &ObjectController::removeSelectionFromGroup);
    m_actUngroup = new QAction(tr("Ungroup"), this);
    m_actUngroup->setObjectName(QStringLiteral("actUngroup"));
    m_actUngroup->setShortcut(QKeySequence(Qt::CTRL | Qt::SHIFT | Qt::Key_G));
    m_actUngroup->setShortcutContext(Qt::WidgetShortcut);
    connect(m_actUngroup, &QAction::triggered, &m_objects, &ObjectController::ungroupSelection);
    m_actRenameGroup = new QAction(tr("Rename group"), this);
    m_actRenameGroup->setObjectName(QStringLiteral("actRenameGroup"));
    connect(m_actRenameGroup, &QAction::triggered, &m_objects, &ObjectController::renameSelectedGroup);

    // Artwork's own two. They are not on a balloon's menu, because a balloon has no "own size": its
    // drawing is generated at whatever size it is given.
    m_actNaturalSize = new QAction(tr("Original size"), this);
    m_actNaturalSize->setObjectName(QStringLiteral("actNaturalSize"));
    connect(m_actNaturalSize, &QAction::triggered, this, [this] { m_objects.scaleSelectedPicture(100.0); });
    m_actFitToStrip = new QAction(tr("Fit to strip width"), this);
    m_actFitToStrip->setObjectName(QStringLiteral("actFitToStrip"));
    connect(m_actFitToStrip, &QAction::triggered, &m_objects, &ObjectController::fitSelectedPictureToStrip);

    // The same two OBJECT STATE offers under the panel — a right-click is where sizing an object is
    // looked for, beside the artwork's own two.
    m_actFitToText = new QAction(tr("Fit to text"), this);
    m_actFitToText->setObjectName(QStringLiteral("actFitToText"));
    connect(m_actFitToText, &QAction::triggered, &m_objects, &ObjectController::fitSelectionToText);
    m_actAddWords = new QAction(tr("Add words"), this);
    m_actAddWords->setObjectName(QStringLiteral("actAddWords"));
    connect(m_actAddWords, &QAction::triggered, &m_objects, &ObjectController::addWords);
    m_actAddBubble = new QAction(tr("Add bubble"), this);
    m_actAddBubble->setObjectName(QStringLiteral("actAddBubble"));
    connect(m_actAddBubble, &QAction::triggered, &m_objects, &ObjectController::addBubble);
    m_actAddTail = new QAction(tr("Add tail"), this);
    m_actAddTail->setObjectName(QStringLiteral("actAddTail"));
    m_actAddTail->setToolTip(tr("For a sound with more than one source. Drag the new handle to aim it."));
    connect(m_actAddTail, &QAction::triggered, &m_objects, &ObjectController::addTail);
    m_actAddMask = new QAction(tr("Add mask to object"), this);
    m_actAddMask->setObjectName(QStringLiteral("actAddMask"));
    m_actAddMask->setToolTip(tr("Hide part of this object: a region of its own, which moves and resizes with it."));
    connect(m_actAddMask, &QAction::triggered, &m_objects, &ObjectController::addMask);
    // A mask object's view on the strip, toggled here; set in its Mask section too. The render applies it either way.
    m_actHued = new QAction(tr("Hued"), this);
    m_actHued->setObjectName(QStringLiteral("actHued"));
    m_actHued->setCheckable(true);
    m_actHued->setToolTip(tr("Show where the mask lies, black where it hides, half see-through; off, only what it "
                             "does. Only on the strip: the render applies the mask."));
    connect(m_actHued, &QAction::triggered, this, [this](bool on) { m_objects.setSelectionHued(on); });
    m_actJoin = new QAction(tr("Join"), this);
    m_actJoin->setObjectName(QStringLiteral("actJoin"));
    connect(m_actJoin, &QAction::triggered, &m_objects, &ObjectController::joinSelection);

    // Shape editing: entered here or by a double-click on the balloon, left here, by Esc, or
    // by a click outside it. Esc is a shortcut of its own, not an entry: the menu has nothing to show
    // for it.
    m_actEditShape = new QAction(tr("Edit shape"), this);
    m_actEditShape->setObjectName(QStringLiteral("actEditShape"));
    m_actEditShape->setCheckable(true);
    connect(m_actEditShape, &QAction::triggered, &m_objects.shapeEdit(), &ShapeEditMode::setOn);
    // Esc steps out one level: a tail held to join first, then shape editing, then words or a bubble picked on their own. Not a QShortcut:
    // the main window's *Stop* is Esc too, and two shortcuts on one key fire neither. The canvas claims the key
    // (ShortcutOverride) only while there is a level to leave, so Esc still stops a render otherwise.
    m_view->installEventFilter(this);
    connect(&m_objects.shapeEdit(), &ShapeEditMode::changed, this, &ObjectMenu::updateEntries);

    // A Curve's own: the type of the node picked in shape editing — a right-click on a node
    // picks it, so the menu it opens is that node's — and the conversion that makes a Curve of a balloon.
    m_nodeTypeMenu = new QMenu(tr("Point type"), dialogParent);
    m_nodeTypeMenu->setObjectName(QStringLiteral("nodeTypeMenu"));
    const QList<QPair<ShapeNode::Type, QString>> types{
        {ShapeNode::Type::Corner,    tr("Corner")},
        {ShapeNode::Type::Smooth,    tr("Smooth")},
        {ShapeNode::Type::Symmetric, tr("Symmetric")},
    };
    for (const auto& [type, name] : types) {
        QAction* a = m_nodeTypeMenu->addAction(name);
        a->setObjectName(QStringLiteral("nodeType%1").arg(static_cast<int>(type)));
        a->setCheckable(true);
        a->setData(static_cast<int>(type));
        connect(a, &QAction::triggered, this, [this, type] { m_objects.shapeEdit().setPickedNodeType(type); });
    }
    m_actAddHandles = new QAction(tr("Add handles"), this);
    m_actAddHandles->setObjectName(QStringLiteral("actAddHandles"));
    connect(m_actAddHandles, &QAction::triggered, &m_objects.shapeEdit(), &ShapeEditMode::growPickedHandles);
    m_actToCurve = new QAction(tr("Convert to curve"), this);
    m_actToCurve->setObjectName(QStringLiteral("actToCurve"));
    connect(m_actToCurve, &QAction::triggered, &m_objects.shapeEdit(), &ShapeEditMode::convertToCurve);

    // A new deal of whatever the style draws at random: a flash's strokes, a brush's, a texture's wobble.
    m_actReroll = new QAction(tr("Re-roll"), this);
    m_actReroll->setObjectName(QStringLiteral("actReroll"));
    m_actReroll->setToolTip(tr("Deal the style's randomness again: a flash's or a brush's strokes, a "
                               "texture's wobble."));
    connect(m_actReroll, &QAction::triggered, &m_objects, &ObjectController::rerollSelection);

    m_actDelete = new QAction(tr("Delete"), this);
    m_actDelete->setObjectName(QStringLiteral("actDelete"));
    m_actDelete->setShortcut(QKeySequence::Delete);
    m_actDelete->setShortcutContext(Qt::WidgetShortcut);
    connect(m_actDelete, &QAction::triggered, &m_objects, &ObjectController::deleteSelectedOverlay);

    // Artwork drawn elsewhere — a balloon inked on a tablet, a logo — placed as an overlay like any
    // other. Always available, unlike Duplicate/Delete, because it needs no selection.
    m_actImport = new QAction(tr("Import artwork…"), this);
    m_actImport->setObjectName(QStringLiteral("actImport"));
    connect(m_actImport, &QAction::triggered, this, &ObjectMenu::importPicture);

    // The menu is the widgets' own action list, so the canvas and the tree
    // cannot drift apart and every entry keeps its shortcut. Sections are separators in that same list:
    // what the object *looks like*, then where it sits in the stack, then what happens to it as a whole.
    // A separator's text is its group's title, which the canvas menu's list shows; a QMenu draws a line, and
    // drops the leading one.
    const auto separator = [this](const QString& title = QString()) {
        auto* a = new QAction(title, this);
        a->setSeparator(true);
        return a;
    };
    for (QWidget* w : {static_cast<QWidget*>(m_tree), static_cast<QWidget*>(m_view)}) {
        w->addAction(separator(tr("Look")));
        w->addAction(m_presetMenu->menuAction());
        w->addAction(m_actResetLook);
        w->addAction(m_actSavePreset);
        w->addAction(m_actFill);
        w->addAction(m_actOutline);
        w->addAction(m_blendMenu->menuAction());
        w->addAction(separator(tr("Arrange")));
        w->addAction(m_actToFront);
        w->addAction(m_actForward);
        w->addAction(m_actBackward);
        w->addAction(m_actToBack);
        w->addAction(separator(tr("Group")));
        w->addAction(m_actGroup);
        w->addAction(m_addToGroupMenu->menuAction());
        w->addAction(m_actUngroupFrom);
        w->addAction(m_actUngroup);
        w->addAction(m_actRenameGroup);
        w->addAction(separator(tr("Shape and text")));
        w->addAction(m_actNaturalSize);
        w->addAction(m_actFitToStrip);
        w->addAction(m_actFitToText);
        w->addAction(m_actAddWords);
        w->addAction(m_actAddBubble);
        w->addAction(m_actAddTail);
        w->addAction(m_actAddMask);
        w->addAction(m_actHued);
        w->addAction(m_actJoin);
        w->addAction(m_actEditShape);
        w->addAction(m_nodeTypeMenu->menuAction());
        w->addAction(m_actAddHandles);
        w->addAction(m_actToCurve);
        w->addAction(m_actReroll);
        w->addAction(separator(tr("Object")));
        w->addAction(m_convertMenu->menuAction());
        w->addAction(m_reanchorMenu->menuAction());
        w->addAction(m_actDuplicate);
        w->addAction(m_actDelete);
        w->addAction(separator());
        w->addAction(m_actImport);
    }
    m_tree->setContextMenuPolicy(Qt::ActionsContextMenu);
    // The canvas builds its own: the buttons and list of CanvasMenu, or the same QMenu as the tree's.
    m_view->setContextMenuPolicy(Qt::CustomContextMenu);
    connect(m_view, &QWidget::customContextMenuRequested, this, [this](QPoint at) {
        if (std::exchange(m_flickOpened, false))
            return;   // the press opened it already
        openCanvasMenu(at, false);
    });
    // The flick opens the menu on the press and chooses on the release. Installed before CanvasInput's
    // filter, so it runs after it: a tool that takes the right button (the eyedropper) keeps it.
    m_view->viewport()->installEventFilter(this);

    const auto icon = [](QAction* a, const char* name) {
        a->setIcon(QIcon(QStringLiteral(":/icons/") + QLatin1String(name)));
    };
    icon(m_presetMenu->menuAction(), "objectmenu/apply-preset.svg");
    icon(m_actResetLook, "objectmenu/reset.svg");
    icon(m_actSavePreset, "objectmenu/save-preset.svg");
    icon(m_actFill, "objectmenu/fill.svg");
    icon(m_actOutline, "objectmenu/outline.svg");
    icon(m_blendMenu->menuAction(), "objectmenu/blend.svg");
    icon(m_actToFront, "objectmenu/to-front.svg");
    icon(m_actForward, "objectmenu/forward.svg");
    icon(m_actBackward, "objectmenu/backward.svg");
    icon(m_actToBack, "objectmenu/to-back.svg");
    icon(m_actGroup, "objectmenu/group.svg");
    icon(m_addToGroupMenu->menuAction(), "objectmenu/add-to-group.svg");
    icon(m_actUngroupFrom, "objectmenu/remove-from-group.svg");
    icon(m_actUngroup, "objectmenu/ungroup.svg");
    icon(m_actRenameGroup, "objectmenu/rename.svg");
    icon(m_actNaturalSize, "objectmenu/natural-size.svg");
    icon(m_actFitToStrip, "objectmenu/fit-strip.svg");
    icon(m_actFitToText, "objectmenu/fit-text.svg");
    icon(m_actAddWords, "objectmenu/add-words.svg");
    icon(m_actAddBubble, "tools/bubble.svg");
    icon(m_actAddTail, "objectmenu/add-tail.svg");
    icon(m_actAddMask, "tools/maskobject.svg");
    icon(m_actHued, "objectmenu/hued.svg");
    icon(m_actJoin, "objectmenu/join.svg");
    icon(m_actEditShape, "objectmenu/edit-shape.svg");
    icon(m_nodeTypeMenu->menuAction(), "objectmenu/point-type.svg");
    icon(m_actAddHandles, "objectmenu/add-handles.svg");
    icon(m_actToCurve, "objectmenu/to-curve.svg");
    icon(m_actReroll, "objectmenu/reroll.svg");
    icon(m_convertMenu->menuAction(), "objectmenu/convert.svg");
    icon(m_reanchorMenu->menuAction(), "objectmenu/reanchor.svg");
    icon(m_actDuplicate, "objectmenu/duplicate.svg");
    icon(m_actDelete, "script/delete.svg");
    icon(m_actImport, "tools/artwork.svg");

    connect(&m_objects, &ObjectController::selectionChanged, this, &ObjectMenu::updateEntries);
    // ...and after an edit: a style changed in the panel can make Re-roll apply, or stop it applying.
    connect(&m_objects, &ObjectController::stackChanged, this, &ObjectMenu::updateEntries);
}

void ObjectMenu::updateEntries()
{
    // An action that acts on one object stays disabled while several things are selected rather than
    // quietly acting on the primary: a control that does something other than what the panel names is a
    // lie. A tail can only be deleted.
    const QStringList&                      picked      = m_objects.selectedOverlays();
    const QList<ElementRef>& pickedTails = m_objects.selectedTails();
    const bool oneObject = picked.size() == 1 && pickedTails.isEmpty();
    if (m_actDuplicate) m_actDuplicate->setEnabled(oneObject);
    const QStringList groups = m_objects.pickedGroups();   // whole, or empty and picked by their row
    if (m_actDelete)    m_actDelete->setEnabled(!picked.isEmpty() || !groups.isEmpty());
    if (m_presetMenu)   m_presetMenu->menuAction()->setEnabled(m_objects.presetTargetCount() > 0);
    if (m_actResetLook) m_actResetLook->setEnabled(m_objects.presetTargetCount() > 0);
    if (m_reanchorMenu) m_reanchorMenu->menuAction()->setEnabled(oneObject);
    // Blend is a property every object has, so a set can take it. So is a place in the stack: several picked rows
    // move together, greyed where none can go further (the end of the stack, or of a member's group).
    const bool anyObject = picked.size() > m_objects.carriers().size();
    const bool forward   = anyObject && m_objects.canMoveSelection(true);
    const bool backward  = anyObject && m_objects.canMoveSelection(false);
    if (m_blendMenu)   m_blendMenu->menuAction()->setEnabled(anyObject);
    if (m_actForward)  m_actForward->setEnabled(forward);
    if (m_actBackward) m_actBackward->setEnabled(backward);
    if (m_actToFront)  m_actToFront->setEnabled(forward);
    if (m_actToBack)   m_actToBack->setEnabled(backward);
    if (m_actFill)     m_actFill->setEnabled(anyObject && m_colours);
    if (m_actOutline)  m_actOutline->setEnabled(anyObject && m_colours);
    if (m_actSavePreset) m_actSavePreset->setEnabled(oneObject);
    // Groups: of objects, never of a tail or words alone.
    const QStringList whole = m_objects.wholeGroupsSelected();
    if (m_actGroup)       m_actGroup->setEnabled(anyObject);
    if (m_addToGroupMenu) m_addToGroupMenu->menuAction()->setEnabled(anyObject && !m_objects.groups().empty());
    if (m_actUngroupFrom) m_actUngroupFrom->setVisible(m_objects.selectionInAGroup());
    if (m_actUngroup)     m_actUngroup->setVisible(!whole.isEmpty());
    if (m_actRenameGroup) m_actRenameGroup->setVisible(groups.size() == 1);

    // **A menu entry that cannot apply is not greyed, it is absent.** Greying says *not now*; these
    // never apply to a picture somebody else drew — it has no preset, no fill and no outline to give
    // it, and nothing to re-type. A balloon's menu is a balloon's.
    //
    // **Every** selected object has to be able to take it, not merely one of them — the same
    // intersection rule *Convert to ▸* follows. Offering *Fill with primary colour* for a
    // selection of a balloon and a picture would be offering to do it to both, and it would quietly
    // do it to one: a menu that acts on part of what is selected is a menu that lied about its
    // subject.
    // A mask object has no look: it draws nothing. A censor's is its effect, in its own section.
    const auto drawsALook = [this](const QString& uid) {
        const Composition c = m_objects.compositionOf(uid);
        return !isMaskObject(c) && !isCensor(c);
    };
    const bool allCensors = !picked.isEmpty() && pickedTails.isEmpty()
        && std::all_of(picked.cbegin(), picked.cend(),
                       [this](const QString& uid) { return isCensor(m_objects.compositionOf(uid)); });
    const bool allParametric = !picked.isEmpty()
        && std::all_of(picked.cbegin(), picked.cend(), [&](const QString& uid) {
               return (m_objects.isParametric(uid) && drawsALook(uid)) || m_objects.carriers().contains(uid);
           });
    for (QAction* a : {m_actSavePreset, m_actFill, m_actOutline})
        if (a)
            a->setVisible(allParametric);
    if (m_presetMenu) m_presetMenu->menuAction()->setVisible(allParametric);
    if (m_actResetLook) m_actResetLook->setVisible(allParametric);
    // ...and the two that only artwork has.
    const bool picture = m_objects.selectionIsPicture();
    if (m_actNaturalSize) m_actNaturalSize->setVisible(picture);
    if (m_actFitToStrip)  m_actFitToStrip->setVisible(picture);
    // One object's box or one balloon's padding, as in OBJECT STATE: absent for a picture (its box is
    // its pixels) and for lettering with no balloon (no outline to keep from); greyed for a set.
    const Composition one = oneObject ? m_objects.compositionOf(picked.first()) : Composition();
    if (m_actFitToText) {
        m_actFitToText->setVisible(allParametric);
        m_actFitToText->setEnabled(oneObject);
    }
    // A balloon's or a picture's: words with a seat to sit on. A text object is its one words.
    if (m_actAddWords)
        m_actAddWords->setVisible(m_objects.canAddWords());
    if (m_actAddBubble)
        m_actAddBubble->setVisible(m_objects.canAddBubble());
    if (m_actAddTail)
        m_actAddTail->setVisible(m_objects.canAddTail());
    if (m_actAddMask)
        m_actAddMask->setVisible(m_objects.canAddMask());
    // A mask object's view: absent for anything else. It has no blend either: it is not drawn.
    const std::optional<bool> hued = m_objects.selectionHued();
    // ...nor a censor that obscures: the library lays its patch Over.
    const bool obscures = isObscuring(one);
    if (m_blendMenu)
        m_blendMenu->menuAction()->setVisible(!hued.has_value() && !obscures);
    if (m_actHued) {
        m_actHued->setVisible(hued.has_value());
        m_actHued->setChecked(hued.value_or(false));
    }
    if (m_actJoin)
        m_actJoin->setVisible(m_objects.canJoin());
    // A kind is something only an authored object has. One that is not — imported artwork, or a tail —
    // can reach nothing, and the intersection of "everything" with "nothing" is what greys this out.
    const bool authoredOnly =
        !picked.isEmpty() && pickedTails.isEmpty()
        && std::all_of(picked.cbegin(), picked.cend(), [&](const QString& uid) {
               return m_objects.isParametric(uid) && drawsALook(uid) && !m_objects.carriers().contains(uid);
           });
    if (m_convertMenu) m_convertMenu->menuAction()->setEnabled(authoredOnly);

    // A balloon's, like Fit to text: absent for a picture, greyed for a shape with no handles yet.
    if (m_actEditShape) {
        m_actEditShape->setVisible(allParametric || allCensors);   // a censor's outline is edited as a balloon's
        m_actEditShape->setEnabled(m_objects.shapeEdit().canEdit());
        m_actEditShape->setChecked(m_objects.shapeEdit().isOn());
    }
    // A Curve's node, picked: absent with none, since there is nothing it would be about.
    if (m_nodeTypeMenu) {
        const std::optional<ShapeNode::Type> type = m_objects.shapeEdit().pickedNodeType();
        m_nodeTypeMenu->menuAction()->setVisible(type.has_value());
        for (QAction* a : m_nodeTypeMenu->actions())
            a->setChecked(type && a->data().toInt() == static_cast<int>(*type));
    }
    // ...and its missing handles: absent on a node that lacks none on a straight side.
    if (m_actAddHandles)
        m_actAddHandles->setVisible(m_objects.shapeEdit().canGrowPickedHandles());
    if (m_actToCurve) {
        m_actToCurve->setVisible(allParametric);
        m_actToCurve->setEnabled(m_objects.shapeEdit().canConvertToCurve());
    }
    // A balloon's, greyed for one whose style deals nothing at random (a clean line, no texture).
    if (m_actReroll) {
        m_actReroll->setVisible(allParametric);
        m_actReroll->setEnabled(m_objects.canReroll());
    }
    // Delete says what it will take: the picked node, in shape editing; a group picked whole, with its objects.
    if (m_actDelete) {
        const bool onlyEmpty = picked.isEmpty();   // nothing goes with them
        m_actDelete->setText(m_objects.shapeEdit().hasPickedNode() ? tr("Delete point")
                             : groups.isEmpty()                     ? tr("Delete")
                             : onlyEmpty                            ? tr("Delete %n group(s)", "", groups.size())
                                                                    : tr("Delete %n group(s) with their objects", "", groups.size()));
    }
}

void ObjectMenu::setColourSource(const ColourPair* pair)
{
    m_colours = pair;
    const bool has = pair != nullptr;
    if (m_actFill)    m_actFill->setVisible(has);
    if (m_actOutline) m_actOutline->setVisible(has);
}

void ObjectMenu::rebuildPresetMenu()
{
    m_presetMenu->clear();
    // The presets of the selection's kind; both, in two sections, for balloons and text together.
    bool bubble = false, text = false;
    m_objects.presetTargetKinds(bubble, text);
    const QList<BubblePreset>& presets = m_presets.presets();
    for (const bool textKind : {false, true}) {
        if (textKind ? !text : !bubble)
            continue;
        if (bubble && text)
            m_presetMenu->addSection(textKind ? tr("Text") : tr("Bubbles"));
        for (int i = 0; i < presets.size(); ++i) {
            if (isTextPreset(presets.at(i)) != textKind)
                continue;
            QAction* a = m_presetMenu->addAction(presets.at(i).name);
            connect(a, &QAction::triggered, this, [this, i] { emit presetApplyRequested(i); });
        }
    }
    if (m_presetMenu->isEmpty())
        m_presetMenu->addAction(tr("No preset of this kind yet"))->setEnabled(false);
}

void ObjectMenu::rebuildReanchorMenu()
{
    m_reanchorMenu->clear();

    const auto it = std::find_if(m_objects.overlays().cbegin(), m_objects.overlays().cend(),
                                 [this](const Platemaker::Models::StripOverlay& o) {
                                     return QString::fromStdString(o.uid) == m_objects.selectedOverlay();
                                 });
    if (it == m_objects.overlays().cend())
        return;

    // Listed, never pre-chosen. The only thing a guess could go on is position, and position is exactly
    // what a deletion shifts: page 5 becomes the fourth page, and a guess puts one page's lettering on
    // another page's art. Named the way the object list names pages, so the two can be read together.
    const int current = m_layout.pageForAnchor(QString::fromStdString(it->anchorInputUid));
    for (int i = 0; i < m_layout.pageCount(); ++i) {
        const Page& page = m_layout.page(i);
        QAction* a = m_reanchorMenu->addAction(tr("p.%1 — %2")
                                                   .arg(i + 1, 2, 10, QLatin1Char('0'))
                                                   .arg(QFileInfo(page.sourcePath).fileName()));
        a->setCheckable(true);
        a->setChecked(i == current);
        a->setEnabled(i != current);
        connect(a, &QAction::triggered, this, [this, uid = page.inputUid] { m_objects.reanchorSelection(uid); });
    }
}

void ObjectMenu::saveSelectionAsPreset()
{
    const Object* bubble = m_objects.object(m_objects.selectedOverlay());
    if (!bubble || bubble->composition().picture.has_value())
        return;   // imported artwork has no look to save

    bool          ok   = false;
    const QString name = QInputDialog::getText(m_dialogParent, tr("Save preset"), tr("Preset name:"),
                                               QLineEdit::Normal, TextProperties::from(bubble->composition()).body.left(24),
                                               &ok)
                             .trimmed();
    if (!ok || name.isEmpty())
        return;

    // The store decides what a preset carries — the look, never the lettering — so this hands over the
    // whole composition and lets the one function that knows the answer do the cutting.
    int existing = -1;
    int at       = m_presets.save(name, bubble->composition(), /*replaceExisting=*/false, &existing);
    if (at < 0) {
        if (QMessageBox::question(m_dialogParent, tr("Save preset"),
                                  tr("A preset named “%1” already exists. Replace it?").arg(name))
            != QMessageBox::Yes)
            return;
        at = m_presets.save(name, bubble->composition(), /*replaceExisting=*/true);
    }
    // The object a preset is saved from is made from it, from now on.
    const BubblePreset& saved = m_presets.presets().at(at);
    m_objects.setSelectionOrigin({saved.uid, saved.name});
}

void ObjectMenu::importPicture()
{
    if (m_layout.isEmpty()) {
        QMessageBox::information(m_dialogParent, tr("Import artwork"),
                                 tr("Add input pages to the project first — artwork is anchored to a "
                                    "page, so there has to be one to put it on."));
        return;
    }

    const QString file = QFileDialog::getOpenFileName(
        m_dialogParent, tr("Import artwork"), QString(),
        tr("Artwork (*.svg *.png *.webp);;All files (*)"));
    if (file.isEmpty())
        return;

    m_objects.importPictureFile(file);
}

std::optional<std::array<QAction*, CanvasMenu::SlotCount>> ObjectMenu::canvasButtons() const
{
    const QStringList& picked = m_objects.selectedOverlays();
    if (picked.isEmpty())
        return std::nullopt;   // nothing, or a tail alone: the plain menu
    // North-west, north-east, south-west, south-east: what this kind of object is most often asked for.
    std::array<QAction*, 4> by;
    if (picked.size() > 1)
        by = {m_actGroup, m_actJoin, m_actFill, m_actToFront};
    else if (m_objects.selectionIsPicture())
        by = {m_actNaturalSize, m_actFitToStrip, m_actAddMask, m_actToFront};
    else if (m_objects.selectionHued().has_value())   // a mask object: it has no look and no shape to edit
        by = {m_actHued, m_reanchorMenu->menuAction(), m_actGroup, m_actToFront};
    else if (!m_objects.compositionOf(picked.first()).balloon)
        by = {m_convertMenu->menuAction(), m_presetMenu->menuAction(), m_actFitToText, m_actToFront};
    else
        by = {m_actEditShape, m_presetMenu->menuAction(), m_actFitToText, m_actToFront};
    // The other three never move: Duplicate up, Delete right, Send to back left.
    return std::array<QAction*, CanvasMenu::SlotCount>{m_actDuplicate, by[1], m_actDelete, by[3], by[2], m_actToBack, by[0]};
}

bool ObjectMenu::openCanvasMenu(QPoint at, bool flicking)
{
    if (m_canvasMenu)
        m_canvasMenu->close();
    const CanvasMenuSettings settings = CanvasMenuSettings::load();
    const auto               buttons  = canvasButtons();
    if (settings.form == CanvasMenuSettings::Form::List || !buttons) {
        if (flicking)
            return false;   // the plain menu opens on the release, as every menu does
        auto* menu = new QMenu(m_view);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->addActions(m_view->actions());
        menu->popup(m_view->viewport()->mapToGlobal(at));
        return true;
    }
    m_canvasMenu = CanvasMenu::open(m_view->viewport(), at, *buttons, m_view->actions(), settings, flicking);
    return true;
}

bool ObjectMenu::eventFilter(QObject* watched, QEvent* e)
{
    if (watched == m_view->viewport()) {
        // Watched, never taken: the press still selects what it lands on, and the release reaches the view.
        const auto* me = dynamic_cast<QMouseEvent*>(e);
        if (!me)
            return false;
        const QPoint at = me->position().toPoint();
        if (e->type() == QEvent::MouseButtonPress && me->button() == Qt::RightButton) {
            m_flickOpened = false;
            const CanvasMenuSettings settings = CanvasMenuSettings::load();
            if (settings.form == CanvasMenuSettings::Form::Buttons && settings.flick)
                // After the press has done its work: the object under it is the selection by then.
                QTimer::singleShot(0, this, [this, at] { m_flickOpened = openCanvasMenu(at, true); });
        } else if (m_canvasMenu && e->type() == QEvent::MouseMove && (me->buttons() & Qt::RightButton)) {
            m_canvasMenu->flickTo(at);
        } else if (m_canvasMenu && e->type() == QEvent::MouseButtonRelease && me->button() == Qt::RightButton) {
            m_canvasMenu->flickRelease(at);
        }
        return false;
    }
    if (watched != m_view || (e->type() != QEvent::ShortcutOverride && e->type() != QEvent::KeyPress))
        return QObject::eventFilter(watched, e);
    if (static_cast<QKeyEvent*>(e)->key() != Qt::Key_Escape)
        return false;
    const bool join      = m_objects.joinHeld();
    const bool shapeEdit = m_objects.shapeEdit().isOn();
    const bool element   = m_objects.canLeaveElement();
    if (!join && !shapeEdit && !element)
        return false;   // nothing to step out of: the key is the window's
    if (e->type() == QEvent::ShortcutOverride) {
        // The canvas takes Esc before any shortcut does. Consumed, not passed on: the view hands the override to
        // its scene, which would take the acceptance back, and the key would go to the shortcuts after all.
        e->accept();
        return true;
    }
    if (join)
        m_objects.cancelJoin();   // a tail held over a bubble first: it does not join
    else if (shapeEdit)
        m_objects.shapeEdit().setOn(false);
    else
        m_objects.leaveElement();
    return true;
}

}  // namespace StripEdit
