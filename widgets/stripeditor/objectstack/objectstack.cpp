#include "objectstack/objectstack.hpp"

#include "badge.hpp"
#include "badgeitemdelegate.hpp"
#include "objects/pictureobject.hpp"
#include "objects/object.hpp"
#include "objects/objectcontroller.hpp"
#include "objects/striplayout.hpp"
#include "objectstack/rowglyph.hpp"
#include "presetstore.hpp"
#include "properties/blendeditor.hpp"   // blendName(): a row names a blend mode the way the menu does
#include "geometry.hpp"
#include "chain.hpp"

#include <QAbstractItemModel>
#include <QBrush>
#include <QDragMoveEvent>
#include <QDropEvent>
#include <QEvent>
#include <QFileInfo>
#include <QMouseEvent>
#include <QJsonDocument>
#include <QPalette>
#include <QTimer>
#include <QScopedValueRollback>
#include <QStyle>
#include <QTreeWidget>

#include <algorithm>
#include <functional>

namespace StripEdit {

namespace {

//! The element id a row holds (ObjectStack's element role): none for a row of no element.
ElementId elementOf(const QVariant& role)
{
    return ElementId(role.toLongLong());
}

}  // namespace

ObjectStack::ObjectStack(QTreeWidget* tree, ObjectController& objects, const StripLayout& layout,
                         PresetStore& presets, const QWidget* palette, QObject* parent)
    : QObject(parent)
    , m_tree(tree)
    , m_objects(objects)
    , m_layout(layout)
    , m_presets(presets)
    , m_palette(palette)
{
    m_tree->setDragDropMode(QAbstractItemView::InternalMove);
    // A drag scrolls the list once it reaches the last row shown, not only the few pixels at its edge (Qt's 16):
    // the rows are as tall as their glyphs.
    m_tree->setAutoScrollMargin(k_rowGlyphPx);
    // Extended: Ctrl adds, Shift takes a run — the two gestures every list in the application uses.
    m_tree->setSelectionMode(QAbstractItemView::ExtendedSelection);
    m_tree->setHeaderHidden(true);
    m_tree->setColumnCount(1);
    // Branch decoration, because the strip nests its pages. Rows start collapsed; what the artist opens
    // stays open, since the rows are updated in place rather than rebuilt.
    m_tree->setRootIsDecorated(true);
    // A folded group opens under a row held over it, so it can be dropped among the members; foldSpringOpened()
    // folds it again if the drag moves on.
    m_tree->setAutoExpandDelay(k_springOpenMs);
    const auto folded = [this](const QModelIndex& index, bool collapsed) {
        QTreeWidgetItem* row = m_tree->itemFromIndex(index);
        if (m_syncing || !isGroupRow(row))
            return;
        if (m_dragging && !collapsed) {
            m_springOpened.insert(groupKey(row));   // the drag's, until it drops here
            return;
        }
        const QString uid = row->data(0, Qt::UserRole).toString();
        m_pickOpened.remove(uid);   // the artist's arrow: the group is theirs again
        QTimer::singleShot(0, this, [this, uid, collapsed] { m_objects.setGroupCollapsed(uid, collapsed); });
    };
    connect(m_tree, &QTreeWidget::expanded, this, [folded](const QModelIndex& i) { folded(i, false); });
    connect(m_tree, &QTreeWidget::collapsed, this, [folded](const QModelIndex& i) { folded(i, true); });
    // The row grows to fit the glyph: a column of objects, not of labels. Icons are drawn at the screen's
    // own density (see rowglyph.cpp), so this is a size in points and not a reason for anything to be
    // scaled up afterwards.
    m_tree->setIconSize(QSize(k_rowGlyphPx, k_rowGlyphPx));
    // A row names its object; the chips after the name say what is true of it. The delegate hands any
    // row with nothing to report straight back to the style, so tails, pages and the strip are drawn
    // exactly as they were.
    m_delegate = new BadgeItemDelegate(m_tree);
    m_tree->setItemDelegate(m_delegate);
    // A press on a clickable chip is the chip's, before the tree picks the row; any other press clears the highlight.
    m_tree->viewport()->installEventFilter(this);
    m_tree->viewport()->setMouseTracking(true);   // a hovered row marks its object on the strip

    connect(m_tree, &QTreeWidget::itemSelectionChanged, this, [this] {
        // A drag moves a row by taking it out and putting it back, and the taking clears its selection.
        // That is the tree's mechanics, not the artist deselecting, so the selection stands until the
        // move has been committed and re-shown.
        if (m_syncing || m_rowsMoving) return;
        const QScopedValueRollback picking(m_picking, true);   // picked here: its row is already in view
        const auto sel = m_tree->selectedItems();
        if (sel.isEmpty()) {
            m_objects.selectOverlay(QString());
            return;
        }
        // The strip and a page are one of a kind: picking one collapses whatever set was there. Objects
        // and tails gather together — they share a position, which is what a drag acts on.
        QStringList    overlays;
        QList<ElementRef> tails;
        QStringList    emptyGroups;   // a group with no member is picked as itself
        m_pickedGroups.clear();
        for (const QTreeWidgetItem* row : sel) {
            const QString id = row->data(0, Qt::UserRole).toString();
            if (isGroupRow(row)) {   // a group is picked as its members
                m_pickedGroups.insert(groupKey(row));
                if (row->childCount() == 0)
                    emptyGroups << id;
                for (int c = 0; c < row->childCount(); ++c)
                    overlays.append(row->child(c)->data(0, Qt::UserRole).toString());
                continue;
            }
            switch (static_cast<Subject>(row->data(0, k_kindRole).toInt())) {
            case Subject::Strip: m_objects.selectStrip();  return;
            case Subject::Page:  m_objects.selectPage(id); return;
            case Subject::Tail:  tails.append(ElementRef{id, elementOf(row->data(0, k_elementRole))}); break;
            // Words are picked alone, as a page is: the Text section is theirs.
            case Subject::Words: m_objects.selectWords(id, elementOf(row->data(0, k_elementRole))); return;
            case Subject::Body:  m_objects.selectBody(id, elementOf(row->data(0, k_elementRole))); return;
            case Subject::Mask:  m_objects.selectMask(id, elementOf(row->data(0, k_elementRole))); return;
            default:             overlays.append(id); break;
            }
        }
        m_objects.selectSubjects(overlays, tails, emptyGroups);
    });
    // A double click brings the row's subject to the middle of the strip's view; its first click has
    // already selected it. It does not open or close the row as well: folding away what was just asked
    // for would hide it, and the arrow still does that.
    m_tree->setExpandsOnDoubleClick(false);
    connect(m_tree, &QTreeWidget::itemDoubleClicked, this, [this](QTreeWidgetItem* row, int) {
        if (isGroupRow(row))
            return;   // its name opens for editing instead (the tree's edit trigger)
        m_objects.reveal(static_cast<Subject>(row->data(0, k_kindRole).toInt()),
                         row->data(0, Qt::UserRole).toString(), elementOf(row->data(0, k_elementRole)));
    });
    // Both list handlers are deferred to the next event-loop turn on purpose. Persisting an edit
    // round-trips through the owner and comes back as a re-feed that clears and refills this list —
    // which cannot safely happen inside the list's own itemChanged / rowsMoved emission.
    connect(m_tree, &QTreeWidget::itemChanged, this, [this](QTreeWidgetItem* row, int) {
        if (m_syncing || !row) return;
        const QString uid = row->data(0, Qt::UserRole).toString();
        const bool    on  = row->checkState(0) == Qt::Checked;
        if (isGroupRow(row)) {
            // One signal for the box and the name: whichever differs from the group is what changed.
            const QString name = row->text(0);
            QTimer::singleShot(0, this, [this, uid, on, name] {
                // Read the group, then change it: a change re-feeds the document, which replaces the list
                // groups() refers to, so nothing of it may be read after.
                const auto& groups = m_objects.groups();
                const auto  g = std::find_if(groups.cbegin(), groups.cend(),
                                             [&uid](const auto& group) { return QString::fromStdString(group.uid) == uid; });
                if (g == groups.cend())
                    return;
                const bool    enabled = g->enabled;
                const QString current = QString::fromStdString(g->name);
                if (enabled != on)
                    m_objects.setGroupEnabled(uid, on);
                else if (current != name)
                    m_objects.renameGroup(uid, name);
            });
            return;
        }
        QTimer::singleShot(0, this, [this, uid, on] { m_objects.setOverlayEnabled(uid, on); });
    });
    // Dragging a row changes the composite order, which is what the render draws bottom-to-top. Listened
    // for as both a move and an insert: a list reports a drag as a move, a tree as a removal followed by
    // an insertion. Which one arrives is Qt's business, so neither is relied on; either restarts one
    // timer, and the commit it fires compares the rows with the model and does nothing if they agree.
    m_orderCommit = new QTimer(this);
    m_orderCommit->setSingleShot(true);
    m_orderCommit->setInterval(0);
    connect(m_orderCommit, &QTimer::timeout, this, &ObjectStack::commitOrder);
    const auto orderMayHaveChanged = [this] {
        if (!m_syncing)
            m_orderCommit->start();
    };
    connect(m_tree->model(), &QAbstractItemModel::rowsMoved,    this, orderMayHaveChanged);
    connect(m_tree->model(), &QAbstractItemModel::rowsInserted, this, orderMayHaveChanged);
    // Outside a refresh, nothing but a drag removes a row — deleting an object goes through the model
    // and comes back as a refresh.
    connect(m_tree->model(), &QAbstractItemModel::rowsAboutToBeRemoved, this, [this] {
        if (m_syncing)
            return;
        m_rowsMoving = true;
        m_orderCommit->start();   // so the flag is cleared even if no insertion ever follows
    });

    // What the controller changes, the rows follow. It knows nothing of this tree: it says what changed.
    connect(&m_objects, &ObjectController::stackChanged,             this, &ObjectStack::refresh);
    connect(&m_objects, &ObjectController::selectionChanged,         this, &ObjectStack::showSelectedRows);
    connect(&m_objects, &ObjectController::subjectRowChanged,        this, &ObjectStack::showSubjectRow);
    connect(&m_objects, &ObjectController::revealSelectionRequested, this, &ObjectStack::revealSelectedRow);
    connect(&m_objects, &ObjectController::highlightChanged,         this, &ObjectStack::showHighlight);
    connect(&m_objects, &ObjectController::groupRenameRequested, this, [this](const QString& groupUid) {
        for (int r = 0; r < m_tree->topLevelItemCount(); ++r) {
            QTreeWidgetItem* row = m_tree->topLevelItem(r);
            if (!isGroupRow(row) || row->data(0, Qt::UserRole).toString() != groupUid)
                continue;
            m_pickedGroups.insert(groupKey(row));   // the group, picked as a group
            showSelectedRows();
            m_tree->scrollToItem(row);
            m_tree->editItem(row, 0);
            return;
        }
    });
}

bool ObjectStack::eventFilter(QObject* watched, QEvent* event)
{
    const bool press = event->type() == QEvent::MouseButtonPress;
    if (watched == m_tree->viewport() && (press || event->type() == QEvent::MouseButtonDblClick)) {
        const auto*       me     = static_cast<QMouseEvent*>(event);
        const QPoint      pos    = me->position().toPoint();
        const QModelIndex index  = m_tree->indexAt(pos);
        const QString     action = me->button() == Qt::LeftButton ? m_delegate->actionAt(m_tree, index, pos) : QString();
        if (action == k_hidesAction) {
            // A mask object's `hides N`: what it cuts, highlighted. The row is neither picked nor dragged, and a
            // double click does not bring it into view.
            if (press)
                m_objects.setHighlight(m_objects.cutBy(index.data(Qt::UserRole).toString()));
            return true;
        }
        if (press)
            m_objects.setHighlight({});
    }
    if (watched == m_tree->viewport() && event->type() == QEvent::MouseMove) {
        // The row's object, or the element an element row stands for (they carry its uid and the element's id); the
        // strip and a page are not objects.
        // Over its `hides N` chip, a mask object's row marks what it cuts instead of its area.
        const QPoint      pos   = static_cast<QMouseEvent*>(event)->position().toPoint();
        const QModelIndex index = m_tree->indexAt(pos);
        const auto        kind  = static_cast<Subject>(index.data(k_kindRole).toInt());
        const bool group = index.data(k_kindRole).toInt() == k_groupKind;
        m_objects.setHover(index.isValid() && !group && kind != Subject::Strip && kind != Subject::Page
                               ? index.data(Qt::UserRole).toString()
                               : QString(),
                           m_delegate->actionAt(m_tree, index, pos) == k_hidesAction, kind,
                           elementOf(index.data(k_elementRole)));
    }
    if (watched == m_tree->viewport() && event->type() == QEvent::Leave)
        m_objects.setHover({});
    if (watched == m_tree->viewport()) {
        switch (event->type()) {
        case QEvent::DragEnter:
            m_dragging = true;
            break;
        case QEvent::DragMove: {
            const QTreeWidgetItem* over = groupRowAt(static_cast<QDragMoveEvent*>(event)->position().toPoint());
            foldSpringOpened(over ? groupKey(over) : QString());
            break;
        }
        case QEvent::DragLeave:
            foldSpringOpened();
            m_dragging = false;
            break;
        case QEvent::Drop: {
            // Dropped into a group: it stays open, and that is kept; the others the drag opened fold back.
            QTreeWidgetItem* into = groupRowAt(static_cast<QDropEvent*>(event)->position().toPoint());
            foldSpringOpened(into ? groupKey(into) : QString());
            m_springOpened.clear();
            m_dragging = false;
            if (into) {
                m_pickOpened.remove(into->data(0, Qt::UserRole).toString());
                m_objects.setGroupCollapsed(into->data(0, Qt::UserRole).toString(), false);
            }
            break;
        }
        default:
            break;
        }
    }
    return QObject::eventFilter(watched, event);
}

void ObjectStack::showHighlight()
{
    // Tinted, as the chips of the Info tone are, apart from the selection's colour; set on every row, as a row is
    // reused. Under m_syncing: a row's data set here is not the artist ticking its box.
    const QScopedValueRollback syncing(m_syncing, true);
    const QBrush tint(toneBadge(BadgeTone::Info, {}, {}, m_tree->palette()).fill);
    const QStringList& marked = m_objects.highlighted();
    for (QTreeWidgetItem* row : overlayRows())
        row->setBackground(0, marked.contains(row->data(0, Qt::UserRole).toString()) ? tint : QBrush());
}

void ObjectStack::setExcludedPages(const QSet<QString>& inputUids)
{
    if (inputUids == m_excludedPages)
        return;
    m_excludedPages = inputUids;
    refresh();
}

QIcon ObjectStack::rowGlyph(const QString& uid)
{
    // Drawn once per look, not once per feed. The silhouette is cheap but not free — a tail's base is
    // found by casting a ray at the outline — and a feed arrives after every edit, so the key is what the
    // glyph is made of: the composition, less the groups a glyph does not draw. Taken from the persisted form
    // rather than listed field by field, because a field that changes the drawing is persisted anyway —
    // a hand-written list missed the stroke width and a tail's width and bend.
    if (!m_objects.isParametric(uid)) {
        // Imported artwork: no composition, so no silhouette. The art is its own glyph.
        const auto* art = qobject_cast<const PictureObject*>(m_objects.object(uid));
        return art ? assetGlyph(art->pixmap(), k_rowGlyphPx, m_tree->devicePixelRatioF()) : QIcon();
    }
    const Composition a = m_objects.compositionOf(uid);

    Composition drawn = a;
    for (Words& w : drawn.words)
        w.text = {};   // a glyph is the silhouette; lettering is drawn as a fixed "Aa"
    if (drawn.balloon)
        drawn.balloon->style.line = {};   // line styles are SVG filters, applied by the render and never here
    drawn.seed  = 0;
    QString key = QString::fromUtf8(QJsonDocument(toJson(drawn)).toJson(QJsonDocument::Compact));
    key += QStringLiteral("|@%1").arg(m_tree->devicePixelRatioF());   // a window can move to another screen

    auto it = m_glyphs.constFind(uid);
    if (it != m_glyphs.constEnd() && it->first == key)
        return it->second;

    // A mask object is its mask, drawn as a layer mask is.
    const QIcon glyph = isMaskObject(a) ? maskGlyph(a, m_tree->palette(), k_rowGlyphPx, m_tree->devicePixelRatioF())
                                        : objectGlyph(a, m_tree->palette(), k_rowGlyphPx, m_tree->devicePixelRatioF());
    m_glyphs.insert(uid, {key, glyph});
    return glyph;
}

void ObjectStack::refresh()
{
    if (!m_tree)
        return;

    m_syncing = true;

    // **Updated in place, never cleared and refilled.** The tree is where an object is picked out
    // precisely, and every edit comes back to this controller as a feed — so a tree rebuilt on each feed
    // would lose what the artist had opened, selected or scrolled to at exactly the moment they were
    // using it. Rows are matched by id — an overlay's uid, the strip's fixed id, a page's input uid — and
    // only what changed is touched.
    // Object rows (and the strip's) by id, group rows by groupKey(): at the top level, under a group row, or under
    // one a drag nested in another.
    QHash<QString, QTreeWidgetItem*> unused;
    QHash<QString, QTreeWidgetItem*> unusedGroups;
    std::function<void(QTreeWidgetItem*)> collect = [&](QTreeWidgetItem* row) {
        if (isGroupRow(row)) {
            unusedGroups.insert(groupKey(row), row);
            for (int c = 0; c < row->childCount(); ++c)
                collect(row->child(c));
        } else {
            unused.insert(row->data(0, Qt::UserRole).toString(), row);
        }
    };
    for (int r = 0; r < m_tree->topLevelItemCount(); ++r)
        collect(m_tree->topLevelItem(r));

    // Puts @p row at position @p index under @p parent (the top level for none), moving it only if it is not
    // already there. A move is a take and an insert, and the view forgets whether a taken row was expanded — so
    // that is carried across by hand, or every reorder would fold up whatever the artist had opened.
    const auto place = [this](QTreeWidgetItem* row, QTreeWidgetItem* parent, int index) {
        QTreeWidgetItem* from = row->parent();
        const int        at   = from ? from->indexOfChild(row) : m_tree->indexOfTopLevelItem(row);
        if (from == parent && at == index)
            return;
        const bool open = at >= 0 && row->isExpanded();
        if (at >= 0)
            from ? from->takeChild(at) : m_tree->takeTopLevelItem(at);
        if (parent)
            parent->insertChild(index, row);
        else
            m_tree->insertTopLevelItem(index, row);
        row->setExpanded(open);
    };
    // A group's row: the folder, its name, its mute; open as the group was left.
    const auto groupRow = [&](const Platemaker::Models::OverlayGroup& g, int run, int index) {
        const QString    uid = QString::fromStdString(g.uid);
        QTreeWidgetItem* row = unusedGroups.take(uid + QLatin1Char('#') + QString::number(run));
        if (!row) {
            row = new QTreeWidgetItem;
            row->setData(0, Qt::UserRole, uid);
            row->setData(0, k_kindRole, k_groupKind);
            row->setData(0, k_elementRole, run);
            // Objects are dropped into it; its name is edited in place.
            row->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled | Qt::ItemIsUserCheckable | Qt::ItemIsEditable
                          | Qt::ItemIsDragEnabled | Qt::ItemIsDropEnabled);
            row->setIcon(0, m_tree->style()->standardIcon(QStyle::SP_DirIcon));
        }
        place(row, nullptr, index);
        row->setText(0, QString::fromStdString(g.name));
        row->setCheckState(0, g.enabled ? Qt::Checked : Qt::Unchecked);
        row->setToolTip(0, tr("A group: a mask in it hides only its objects. Unticked, none of them is drawn."));
        row->setExpanded(!g.collapsed || m_pickOpened.contains(uid));
        return row;
    };

    // A group no object is in has no place of its own in the file. One whose row the stack shows already (just
    // emptied, or left empty earlier) keeps its place while the stack lives: above the first row that stood below
    // it and is still shown, else last. One the stack has not shown yet (a file just opened) stands at the top.
    const auto rowKey = [](const QTreeWidgetItem* row) {
        return isGroupRow(row) ? groupKey(row) : row->data(0, Qt::UserRole).toString();
    };
    QHash<QString, QStringList> below;   // per empty group shown, the keys of the top-level rows below its row
    QList<const Platemaker::Models::OverlayGroup*> kept;   // empty groups placed where their row stood
    int index = 0;   // the next top-level row
    for (const auto& g : m_objects.groups()) {
        if (std::any_of(m_objects.overlays().cbegin(), m_objects.overlays().cend(),
                        [&](const auto& o) { return o.groupUid == g.uid; }))
            continue;
        const QString uid = QString::fromStdString(g.uid);
        for (int r = 0; r < m_tree->topLevelItemCount(); ++r) {
            const QTreeWidgetItem* row = m_tree->topLevelItem(r);
            if (isGroupRow(row) && row->data(0, Qt::UserRole).toString() == uid) {
                QStringList keys;
                for (int b = r + 1; b < m_tree->topLevelItemCount(); ++b)
                    keys << rowKey(m_tree->topLevelItem(b));
                below.insert(uid, keys);
                break;
            }
        }
        if (below.contains(uid))
            kept << &g;
        else
            groupRow(g, 0, index++);
    }
    // Places, before the top-level row keyed @p key, every kept group that stood above it; all that are left for none.
    const auto settle = [&](const QString& key) {
        for (auto it = kept.begin(); it != kept.end();) {
            if (key.isNull() || below.value(QString::fromStdString((*it)->uid)).contains(key)) {
                groupRow(**it, 0, index++);
                it = kept.erase(it);
            } else {
                ++it;
            }
        }
    };

    // The tree is a **stack**: row 0 is the front-most object, and a row covers every row below it
    // wherever they overlap. The render draws m_objects.overlays() in vector order, so the *last* element is the
    // one on top — which makes the rows that vector reversed. Reversing here rather than in the model
    // keeps the library's "composite order == vector order" rule intact and costs one iterator.
    // Members of a group together make a run under one row of it; a group's members a file keeps apart, one row of
    // it per run.
    QTreeWidgetItem*     run = nullptr;
    int                  member = 0;   // the next row under run
    QHash<QString, int>  runs;         // per group uid, the runs shown so far
    for (auto rit = m_objects.overlays().rbegin(); rit != m_objects.overlays().rend(); ++rit) {
        const auto&   o    = *rit;
        const QString uid  = QString::fromStdString(o.uid);
        const int     page = m_layout.pageForAnchor(QString::fromStdString(o.anchorInputUid));
        const auto*   g    = m_objects.groupOf(o);
        if (!g) {
            run = nullptr;
        } else if (!run || run->data(0, Qt::UserRole).toString() != QString::fromStdString(g->uid)) {
            const QString gid = QString::fromStdString(g->uid);
            settle(gid + QLatin1Char('#') + QString::number(runs.value(gid)));
            run    = groupRow(*g, runs[gid]++, index++);
            member = 0;
        }

        // The object names itself. The fallback covers the one moment there is no object to ask: rows
        // refreshed before the strip has a layout, where syncItems() has nothing to place anything against.
        const Object* item  = m_objects.object(uid);
        const QString label = item ? item->label()
                                   : (m_objects.isParametric(uid) ? objectLabel(m_objects.compositionOf(uid))
                                                        : tr("(imported artwork)"));
        // The page it sits on, when it sits on one. An unanchored object used to carry the word *orphan*
        // where the page number goes; that is what the chip says now, and saying it twice cost the row
        // the width its lettering needs.
        const QString text = (page >= 0)
                                 ? tr("p.%1 · %2").arg(page + 1, 2, 10, QLatin1Char('0')).arg(label)
                                 : label;

        QTreeWidgetItem* row = unused.take(uid);
        if (!row) {
            row = new QTreeWidgetItem;
            row->setData(0, Qt::UserRole, uid);
            row->setData(0, k_kindRole, static_cast<int>(Subject::Overlay));
            // Drops land between rows and never onto one. Nesting is structural — a tail belongs to its
            // balloon — and is not something a drag may create.
            row->setFlags((row->flags() | Qt::ItemIsUserCheckable) & ~Qt::ItemIsDropEnabled);
        }
        if (run) {
            place(row, run, member++);
        } else {
            settle(uid);
            place(row, nullptr, index++);
        }

        row->setText(0, text);
        row->setIcon(0, rowGlyph(uid));
        row->setCheckState(0, o.enabled ? Qt::Checked : Qt::Unchecked);
        // Both set on every pass, not only when unanchored: a row is reused, and one that was greyed must
        // stop being greyed the moment its object is re-anchored. Greyed too while its group is muted; its own box
        // keeps what it says, for when the group is back.
        if (page < 0 || (g && !g->enabled))
            row->setForeground(0, m_palette->palette().brush(QPalette::Disabled, QPalette::WindowText));
        else
            row->setData(0, Qt::ForegroundRole, QVariant());
        row->setToolTip(0, page < 0 ? tr("The page this overlay was anchored to is not in the strip. It is kept, "
                                         "and comes back when its page does — the render skips it meanwhile.")
                                    : QString());
        // What is true of this object and is written nowhere else on the row. Muting is **not** here:
        // the row's own checkbox already answers it, and a chip repeating a control next to it is a
        // second voice saying the same thing.
        QList<Badge> badges;
        const QPalette pal = m_tree->palette();
        if (page < 0)
            badges << toneBadge(BadgeTone::Warning, tr("unanchored"),
                                tr("The page this object was anchored to is not in the strip, so the "
                                   "render skips it. Re-anchor it from the object's menu."), pal);
        // The preset this object was made from, as a hint of where its look came from — **named or
        // nothing**: an object made from no preset has no chip. Muted when the preset is not among the
        // artist's (deleted, or another machine's).
        if (m_objects.isParametric(uid)) {
            const PresetOrigin origin = m_objects.compositionOf(uid).preset;
            if (!origin.isEmpty()) {
                const QString name  = m_presets.originName(origin);
                const bool    known = m_presets.indexOf(origin.uid) >= 0;
                Badge chip = toneBadge(BadgeTone::Neutral, tr("%1-based").arg(name),
                                       known ? tr("Made from the preset “%1”.").arg(name)
                                             : tr("Made from the preset “%1”, which is not among your presets.").arg(name),
                                       pal);
                if (!known)
                    chip.withTextColour(pal.color(QPalette::Disabled, QPalette::WindowText));
                badges << chip;
            }
        }
        // Lower-cased here and Title Case on the menu, deliberately: a menu entry is a command and a
        // chip is a remark, and a column of chips that disagreed about their capitals would read as
        // two kinds of thing.
        if (o.blend != Platemaker::Models::BlendMode::Over)
            badges << toneBadge(BadgeTone::Neutral, blendName(o.blend).toLower(),
                                tr("Composited with the page underneath in this blend mode rather "
                                   "than simply drawn over it."), pal);
        // A mask object draws nothing of its own, so what it does is said here: how many objects it cuts, and
        // a warning when it cuts none (it cannot be found on the strip then). A click highlights what it cuts.
        if (m_objects.isParametric(uid) && isMaskObject(m_objects.compositionOf(uid))) {
            const QStringList cut = m_objects.cutBy(uid);
            if (cut.isEmpty()) {
                badges << toneBadge(BadgeTone::Warning, tr("hides nothing"),
                                    tr("No object below it meets its area, so it hides nothing. Move it over what "
                                       "it should hide, or above that in the stack."), pal);
            } else {
                QStringList names;
                for (const QString& c : cut)
                    if (const Object* obj = m_objects.object(c))
                        names << obj->label();
                badges << toneBadge(BadgeTone::Neutral, tr("hides %n", nullptr, int(cut.size())),
                                    tr("Cuts %1. Click to highlight them.").arg(names.join(QStringLiteral(", "))), pal)
                              .withAction(k_hidesAction);
            }
        }
        // Set on every pass, empty included: a row is reused, and one that stopped being unanchored
        // must stop saying so.
        row->setData(0, BadgeItemDelegate::k_badgesRole, QVariant::fromValue(badges));

        row->setSelected(m_objects.subject() == Subject::Overlay && m_objects.selectedOverlays().contains(uid));

        // An object's elements, one row each, by position: its words (a bubble's, or a lettered picture's; a
        // text object is its one words), then a bubble's tails. A balloon of several bodies lists them in reading
        // order instead, each bubble with its words and tails under it and the bridge to the next between them.
        // A row stands for whichever element is at its place now.
        const Composition rec = m_objects.compositionOf(uid);
        if (m_tailGlyph.isNull())
            m_tailGlyph = tailGlyph(m_tree->palette(), k_rowGlyphPx, m_tree->devicePixelRatioF());
        if (m_wordsGlyph.isNull())
            m_wordsGlyph = wordsGlyph(m_tree->palette(), k_rowGlyphPx, m_tree->devicePixelRatioF());
        if (m_bridgeGlyph.isNull())
            m_bridgeGlyph = bridgeGlyph(m_tree->palette(), k_rowGlyphPx, m_tree->devicePixelRatioF());

        QList<ElementId> tailNumbers;   // a tail's number counts tails only, never bridges
        if (rec.balloon)
            for (const BalloonTail& t : rec.balloon->tails)
                if (!t.isBridge())
                    tailNumbers.append(t.id);
        const auto wordsOn = [&](ElementId seat, bool any) {
            QList<ElementRow> out;
            if (rec.balloon || (rec.picture && lettered(rec)))
                for (qsizetype w = 0; w < rec.words.size(); ++w)
                    if (seated(rec, rec.words[w]) && (any || rec.words[w].seat == seat))
                    {
                        // What they say, so two words rows of one balloon can be told apart.
                        const QString said = wordsLabel(rec.words[w]);
                        out.append({Subject::Words, rec.words[w].id,
                                    said.isEmpty() ? tr("Words %1").arg(w + 1)
                                                   : tr("Words %1 · %2").arg(w + 1).arg(said),
                                    m_wordsGlyph, {}});
                    }
            return out;
        };
        const auto tailsFrom = [&](ElementId root, bool any) {
            QList<ElementRow> out;
            if (rec.balloon)
                for (const BalloonTail& t : rec.balloon->tails)
                    if (!t.isBridge() && (any || t.root == root))
                        out.append({Subject::Tail, t.id, tr("Tail %1").arg(tailNumbers.indexOf(t.id) + 1),
                                    m_tailGlyph, {}});
            return out;
        };

        QList<ElementRow> elements;
        if (rec.balloon && rec.balloon->bodies.size() > 1) {
            const QList<ElementId> order = Chain::order(*rec.balloon);
            for (qsizetype i = 0; i < order.size(); ++i) {
                Composition alone = rec;   // the bubble on its own, for its glyph
                alone.balloon->bodies.removeIf([&](const Body& b) { return b.id != order[i]; });
                alone.balloon->tails.clear();
                alone.words.clear();
                elements.append({Subject::Body, order[i], tr("Bubble %1").arg(i + 1),
                                 objectGlyph(alone, m_tree->palette(), k_rowGlyphPx, m_tree->devicePixelRatioF()),
                                 wordsOn(order[i], false) + tailsFrom(order[i], false)});
                if (i + 1 < order.size())
                    if (const ElementId bridge = Chain::bridgeBetween(*rec.balloon, order[i], order[i + 1]))
                        elements.append({Subject::Tail, bridge, tr("Bridge %1").arg(i + 1), m_bridgeGlyph, {}});
            }
        } else {
            elements = wordsOn({}, true) + tailsFrom({}, true);
        }
        // Its own mask last: it cuts all of them. A mask object is its mask, and has no row under it.
        if (rec.mask && !isMaskObject(rec))
            elements.append({Subject::Mask, rec.mask->id, tr("Mask"),
                             maskGlyph(rec, m_tree->palette(), k_rowGlyphPx, m_tree->devicePixelRatioF()), {}});
        setElementRows(row, uid, elements);
    }

    // The strip, pinned last — under every object, because it is what they all sit on. It is not an
    // overlay: nothing can drag it, nothing can be dropped on it, and it has no mute, because a strip
    // that could be hidden would no longer show what renders. Absent until there is a layout.
    // Rows for overlays that are gone go *before* the strip is placed. Left in until the end they would
    // still occupy positions above it, and the strip would be moved — taken and re-inserted — on every
    // deletion, when all that had changed was a row above it disappearing.
    settle(QString());   // above the strip, the kept groups nothing they stood above is left for
    QTreeWidgetItem* strip = unused.take(k_stripId);
    const auto       drop  =[this](QTreeWidgetItem* row) {
        if (QTreeWidgetItem* parent = row->parent())
            parent->removeChild(row);
        else if (const int at = m_tree->indexOfTopLevelItem(row); at >= 0)
            m_tree->takeTopLevelItem(at);
        delete row;
    };
    for (QTreeWidgetItem* row : std::as_const(unused))
        drop(row);
    for (QTreeWidgetItem* row : std::as_const(unusedGroups))
        drop(row);
    unused.clear();
    if (m_layout.isEmpty()) {
        delete strip;
        strip = nullptr;
    }

    if (!m_layout.isEmpty()) {
        if (!strip) {
            strip = new QTreeWidgetItem;
            strip->setData(0, Qt::UserRole, k_stripId);
            strip->setData(0, k_kindRole, static_cast<int>(Subject::Strip));
            strip->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);
        }
        place(strip, nullptr, index);
        strip->setText(0, tr("Strip · %n page(s)", "", m_layout.pageCount()));
        if (m_stripGlyph.isNull())
            m_stripGlyph = stripGlyph(m_tree->palette(), k_rowGlyphPx, m_tree->devicePixelRatioF());
        strip->setIcon(0, m_stripGlyph);

        // Its pages, in strip order, reconciled the same way — by input uid, in place, so a page the
        // artist had selected is still selected after an edit that did not remove it.
        QHash<QString, QTreeWidgetItem*> oldPages;
        for (int c = 0; c < strip->childCount(); ++c)
            oldPages.insert(strip->child(c)->data(0, Qt::UserRole).toString(), strip->child(c));

        for (int i = 0; i < m_layout.pageCount(); ++i) {
            const Page& page = m_layout.page(i);
            QTreeWidgetItem* row = oldPages.take(page.inputUid);
            if (!row) {
                row = new QTreeWidgetItem;
                row->setData(0, Qt::UserRole, page.inputUid);
                row->setData(0, k_kindRole, static_cast<int>(Subject::Page));
                row->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);   // not draggable, not a drop target
            }
            const int at = strip->indexOfChild(row);
            if (at != i) {
                if (at >= 0)
                    strip->takeChild(at);
                strip->insertChild(i, row);
            }
            const QString name = tr("p.%1 — %2").arg(i + 1, 2, 10, QLatin1Char('0'))
                                                .arg(QFileInfo(page.sourcePath).fileName());
            row->setText(0, m_excludedPages.contains(page.inputUid) ? tr("%1 · excluded").arg(name) : name);
            if (m_pageGlyph.isNull())
                m_pageGlyph = pageGlyph(m_tree->palette(), k_rowGlyphPx, m_tree->devicePixelRatioF());
            row->setIcon(0, m_pageGlyph);
            row->setSelected(m_objects.subject() == Subject::Page && page.inputUid == m_objects.selectedPage());
        }
        qDeleteAll(oldPages);   // pages no longer in the strip
        strip->setSelected(m_objects.subject() == Subject::Strip);
    }

    m_syncing = false;
}

void ObjectStack::setElementRows(QTreeWidgetItem* parent, const QString& uid, const QList<ElementRow>& elements)
{
    while (parent->childCount() > elements.size())
        delete parent->takeChild(parent->childCount() - 1);
    for (qsizetype e = 0; e < elements.size(); ++e) {
        const ElementRow& el   = elements[e];
        QTreeWidgetItem*  item = e < parent->childCount() ? parent->child(int(e)) : nullptr;
        const bool        fresh = !item;
        if (fresh) {
            item = new QTreeWidgetItem(parent);
            item->setFlags(Qt::ItemIsSelectable | Qt::ItemIsEnabled);   // not draggable, not a drop target
        }
        item->setData(0, k_kindRole, static_cast<int>(el.subject));
        item->setData(0, Qt::UserRole, uid);
        item->setData(0, k_elementRole, el.id.value());
        item->setText(0, el.name);
        item->setIcon(0, el.glyph);
        item->setSelected(elementPicked(item));
        setElementRows(item, uid, el.children);
        if (fresh && !el.children.isEmpty())
            item->setExpanded(true);   // a bubble's words and tails are what it is made of: shown
    }
}

bool ObjectStack::elementPicked(const QTreeWidgetItem* row) const
{
    const ElementRef element{row->data(0, Qt::UserRole).toString(), elementOf(row->data(0, k_elementRole))};
    switch (static_cast<Subject>(row->data(0, k_kindRole).toInt())) {
    case Subject::Tail:  return m_objects.selectedTails().contains(element);
    case Subject::Words: return m_objects.selectedWords() == element;
    case Subject::Body:  return m_objects.selectedBody() == element;
    case Subject::Mask:  return m_objects.selectedMask() == element;
    default:             return false;
    }
}

bool ObjectStack::showPickedElements(QTreeWidgetItem* parent)
{
    bool any = false;
    for (int c = 0; c < parent->childCount(); ++c) {
        QTreeWidgetItem* child  = parent->child(c);
        const bool       picked = elementPicked(child);
        child->setSelected(picked);
        if (showPickedElements(child) || picked) {
            parent->setExpanded(true);   // a folded row would hide the only highlight an element has
            any = true;
        }
    }
    return any;
}

void ObjectStack::showSelectedRows()
{
    m_syncing = true;
    m_tree->clearSelection();
    const auto picked = [this](const QTreeWidgetItem* row) {
        const QString uid = row->data(0, Qt::UserRole).toString();
        return m_objects.selectedOverlays().contains(uid) && !m_objects.carriers().contains(uid);
    };
    // A group picked as a group shows on its row while every member is still selected — which is also what lets
    // its row be dragged, members and all.
    for (int r = 0; r < m_tree->topLevelItemCount(); ++r) {
        QTreeWidgetItem* row = m_tree->topLevelItem(r);
        if (!isGroupRow(row) || !m_pickedGroups.contains(groupKey(row)))
            continue;
        bool all = row->childCount() > 0 || m_objects.emptyGroupsPicked().contains(row->data(0, Qt::UserRole).toString());
        for (int c = 0; c < row->childCount() && all; ++c)
            all = picked(row->child(c));
        if (all)
            row->setSelected(true);
        else
            m_pickedGroups.remove(groupKey(row));
    }
    for (QTreeWidgetItem* row : overlayRows()) {
        // A tail's row stands for the tail; its balloon's row is only selected when the balloon itself is.
        const QTreeWidgetItem* group = row->parent();
        row->setSelected(picked(row) && !(group && group->isSelected()));
        showPickedElements(row);
    }
    // A group opened for a pick folds again once nothing in it is picked; the artist's open groups stay as they are.
    const std::function<bool(const QTreeWidgetItem*)> holdsPick = [&](const QTreeWidgetItem* row) {
        for (int c = 0; c < row->childCount(); ++c)
            if (row->child(c)->isSelected() || holdsPick(row->child(c)))
                return true;
        return false;
    };
    for (int r = 0; r < m_tree->topLevelItemCount(); ++r) {
        QTreeWidgetItem* row = m_tree->topLevelItem(r);
        const QString    uid = row->data(0, Qt::UserRole).toString();
        if (isGroupRow(row) && m_pickOpened.contains(uid) && !holdsPick(row)) {
            row->setExpanded(false);
            m_pickOpened.remove(uid);
        }
    }
    m_syncing = false;
    if (!m_picking)
        revealSelectedRow();   // picked on the strip: its row is brought into view
}

void ObjectStack::showSubjectRow()
{
    m_syncing = true;
    if (QTreeWidgetItem* row = subjectRow())
        row->setSelected(true);
    m_syncing = false;
}

void ObjectStack::revealSelectedRow()
{
    const QList<QTreeWidgetItem*> rows = m_tree->selectedItems();
    if (rows.isEmpty())
        return;
    // The view would open a folded group itself to show the row, and that would read as the artist's. Opened here
    // instead, as the pick's: showSelectedRows() folds it again when the pick leaves it.
    {
        const QScopedValueRollback syncing(m_syncing, true);
        for (QTreeWidgetItem* up = rows.first()->parent(); up; up = up->parent())
            if (isGroupRow(up) && !up->isExpanded()) {
                up->setExpanded(true);
                m_pickOpened.insert(up->data(0, Qt::UserRole).toString());
            }
    }
    m_tree->scrollToItem(rows.first());
}

QTreeWidgetItem* ObjectStack::subjectRow() const
{
    for (int r = 0; r < m_tree->topLevelItemCount(); ++r) {
        QTreeWidgetItem* top = m_tree->topLevelItem(r);
        if (top->data(0, k_kindRole).toInt() != static_cast<int>(Subject::Strip))
            continue;
        if (m_objects.subject() == Subject::Strip)
            return top;
        for (int c = 0; c < top->childCount(); ++c)
            if (top->child(c)->data(0, Qt::UserRole).toString() == m_objects.selectedPage())
                return top->child(c);
    }
    return nullptr;
}

void ObjectStack::commitOrder()
{
    // First, before any return: a drag that ends in an early exit must not leave the tree ignoring
    // every selection made after it.
    m_rowsMoving = false;

    // The rows are the composite order reversed (see refresh()): row 0 is the front-most object and the
    // render draws last-on-top, so the controller is handed the rows read bottom-up — a group row's members where
    // it stands, each in that group: a row dragged into a group joins it, one dragged out leaves it.
    QStringList             bottomUp;
    QHash<QString, QString> groups;
    for (int r = m_tree->topLevelItemCount() - 1; r >= 0; --r) {
        const QTreeWidgetItem* row = m_tree->topLevelItem(r);
        if (!isGroupRow(row)) {
            bottomUp.append(row->data(0, Qt::UserRole).toString());
            continue;
        }
        const QString group = row->data(0, Qt::UserRole).toString();
        for (int c = row->childCount() - 1; c >= 0; --c) {
            const QTreeWidgetItem* member = row->child(c);
            if (isGroupRow(member)) {
                // A group dropped into a group: groups do not nest. The rows go back as they were.
                refresh();
                showSelectedRows();
                return;
            }
            bottomUp.append(member->data(0, Qt::UserRole).toString());
            groups.insert(bottomUp.last(), group);
        }
    }
    m_objects.setStackOrder(bottomUp, groups);
}

bool ObjectStack::isGroupRow(const QTreeWidgetItem* row)
{
    return row && row->data(0, k_kindRole).toInt() == k_groupKind;
}

QString ObjectStack::groupKey(const QTreeWidgetItem* row)
{
    return row->data(0, Qt::UserRole).toString() + QLatin1Char('#') + row->data(0, k_elementRole).toString();
}

QList<QTreeWidgetItem*> ObjectStack::overlayRows() const
{
    QList<QTreeWidgetItem*> rows;
    for (int r = 0; r < m_tree->topLevelItemCount(); ++r) {
        QTreeWidgetItem* row = m_tree->topLevelItem(r);
        if (isGroupRow(row)) {
            for (int c = 0; c < row->childCount(); ++c)
                if (!isGroupRow(row->child(c)))
                    rows.append(row->child(c));
        } else if (row->data(0, k_kindRole).toInt() == static_cast<int>(Subject::Overlay)) {
            rows.append(row);
        }
    }
    return rows;
}

QTreeWidgetItem* ObjectStack::groupRowAt(const QPoint& pos) const
{
    for (QTreeWidgetItem* row = m_tree->itemAt(pos); row; row = row->parent())
        if (isGroupRow(row))
            return row;
    return nullptr;
}

void ObjectStack::foldSpringOpened(const QString& keep)
{
    const QScopedValueRollback syncing(m_syncing, true);   // folding back what the drag opened is not the artist's
    for (int r = 0; r < m_tree->topLevelItemCount(); ++r) {
        QTreeWidgetItem* row = m_tree->topLevelItem(r);
        if (isGroupRow(row) && groupKey(row) != keep && m_springOpened.remove(groupKey(row)))
            row->setExpanded(false);
    }
}

}  // namespace StripEdit
