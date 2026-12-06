#ifndef STRIPEDIT_OBJECTSTACK_HPP
#define STRIPEDIT_OBJECTSTACK_HPP

#include <QHash>
#include <QIcon>
#include <QObject>
#include <QPair>
#include <QSet>
#include <QString>

#include "objects/selection.hpp"   // Subject: what an element row stands for

class BadgeItemDelegate;
class QTimer;
class QTreeWidget;
class QTreeWidgetItem;
class QWidget;

namespace StripEdit {

class ObjectController;
class PresetStore;
class StripLayout;

/**
 * \brief OBJECT STACK: every object in composite order, with the strip and its pages pinned under them.
 *
 * A **stack**: row 0 is the front-most object, and a row covers every row below it wherever they
 * overlap. A group is a folder row with its members under it, where they stand in the stack; members a file
 * keeps apart make a row of the group for each run of them, so the rows stay the render's order. A group no
 * object is in yet stands at the top. A bubble's words and tails are rows of their own, nested under it (a lettered picture's words
 * too); the strip's pages nest under the
 * strip. Each row wears its object drawn small, names it, and carries chips for what is true of it and
 * written nowhere else on the row (unanchored, the preset it was made from, a blend mode).
 *
 * The tree is a view of the ObjectController and nothing more. It reads what the controller holds, and
 * hands back what the artist did to it: a selection, a mute, a new order. The controller knows nothing
 * of this class — it announces that the rows, the selection or the subject changed, and this follows.
 *
 * Its right-click menu is the object menu, which the ObjectController still attaches.
 */
class ObjectStack : public QObject
{
    Q_OBJECT

public:
    /**
     * \param tree     The form's object stack.
     * \param objects  What the rows show, and what they report to.
     * \param layout   The strip's pages, for the strip's own rows.
     * \param presets  For the chip naming the preset an object was made from.
     * \param palette  Whose palette greys an unanchored row — the editor's.
     */
    ObjectStack(QTreeWidget* tree, ObjectController& objects, const StripLayout& layout,
                PresetStore& presets, const QWidget* palette, QObject* parent);

    //! The pages the grade skips, so their rows can say so. Touches the rows only when the set changed.
    void setExcludedPages(const QSet<QString>& inputUids);

    /**
     * \brief Brings every row in line with the controller — **updated in place, never cleared and refilled**.
     *
     * The tree is where an object is picked out precisely, and every edit comes back as a feed, so a tree
     * rebuilt on each feed would lose what the artist had opened, selected or scrolled to at exactly the
     * moment they were using it. Rows are matched by id: an overlay's uid, the strip's fixed id, a page's
     * input uid.
     */
    void refresh();

private:
    //! One element's row: what it is, its id, its name and glyph, and the rows under it (a bubble's words and tails).
    struct ElementRow
    {
        Subject           subject;
        ElementId         id;
        QString           name;
        QIcon             glyph;
        QList<ElementRow> children;
    };
    //! @p parent's element rows made @p elements, reusing the rows there by position, the way down.
    void setElementRows(QTreeWidgetItem* parent, const QString& uid, const QList<ElementRow>& elements);
    //! Whether the element @p row stands for is picked: a tail, words or a body.
    [[nodiscard]] bool elementPicked(const QTreeWidgetItem* row) const;
    //! Selects the picked element rows under @p parent, opening what holds one; whether any was.
    bool showPickedElements(QTreeWidgetItem* parent);
    void showSelectedRows();    //!< Highlights the selected objects, words and tails (not their carrier).
    void showSubjectRow();      //!< Highlights the selected strip or page.
    //! Scrolls the first highlighted row into view, if it is not, opening its group for as long as it is picked.
    void revealSelectedRow();
    void commitOrder();         //!< Hands the rows' order, read bottom-up, and their groups, to the controller.
    void showHighlight();       //!< Tints the rows of the objects the controller highlights.

protected:
    //! A press on a clickable chip (a mask object's `hides N`) is the chip's; any other press clears the highlight.
    //! A hovered row marks its object on the strip (ObjectController::setHover()).
    bool eventFilter(QObject* watched, QEvent* event) override;

private:

    //! The tree row of the selected strip or page, or nullptr.
    [[nodiscard]] QTreeWidgetItem* subjectRow() const;
    [[nodiscard]] static bool isGroupRow(const QTreeWidgetItem* row);
    //! A group row's key: its group's uid and which run of the group it shows.
    [[nodiscard]] static QString groupKey(const QTreeWidgetItem* row);
    //! Every object's row, at the top level or under a group row, top first.
    [[nodiscard]] QList<QTreeWidgetItem*> overlayRows() const;
    //! The group row at @p pos in the viewport — the row itself, or the one an object row under it is in.
    [[nodiscard]] QTreeWidgetItem* groupRowAt(const QPoint& pos) const;
    //! Folds back the group rows a drag opened, but @p keep's.
    void foldSpringOpened(const QString& keep = {});
    //! The glyph a row wears — the object drawn small, cached until the look it is made of changes.
    [[nodiscard]] QIcon rowGlyph(const QString& uid);

    QTreeWidget*        m_tree    = nullptr;
    BadgeItemDelegate*  m_delegate = nullptr;   //!< The rows' painter, asked which chip a press landed on; the tree's.
    ObjectController&   m_objects;
    const StripLayout&  m_layout;
    PresetStore&        m_presets;
    const QWidget*      m_palette = nullptr;

    QSet<QString>       m_excludedPages;   //!< Pages the grade skips — said on their rows.

    QHash<QString, QPair<QString, QIcon>> m_glyphs;   //!< uid → (what the glyph is made of, the glyph).
    QIcon                                 m_tailGlyph;  //!< One drawing; every tail row wears it.
    QIcon                                 m_bridgeGlyph; //!< …and for a bridge between two bubbles.
    QIcon                                 m_wordsGlyph; //!< Likewise for words…
    QIcon                                 m_pageGlyph;  //!< Likewise for a page…
    QIcon                                 m_stripGlyph; //!< …and for the strip itself.

    bool    m_syncing = false;   //!< Set while this class moves the rows, so the tree's signals are its own echo.
    bool    m_dragging = false;  //!< A drag is over the rows: a group opening now is the drag's, not kept.
    QSet<QString> m_springOpened;   //!< Group rows (groupKey()) a drag held over opened; folded again if it moves on.
    //! Groups (uid) opened to show a row picked on the strip; not the artist's, folded again when the pick leaves them.
    QSet<QString> m_pickOpened;
    QSet<QString> m_pickedGroups;   //!< Group rows picked: shown selected, not their members, while all of them are.
    bool    m_picking = false;   //!< Set while a pick in the tree is handed to the controller: no scroll to its rows.
    /**
     * \brief Coalesces a drag in the tree into one commit. A tree moves a row by taking it out and inserting it
     *        again, so one gesture can arrive as more than one model signal; they all restart this, and it
     *        fires once, after the drop has finished.
     */
    QTimer* m_orderCommit = nullptr;
    /**
     * \brief Set from the moment a drag starts taking a row out until the commit above has run. Taking a row
     *        out drops its selection, and without this the tree would report a deselection nobody asked for.
     */
    bool    m_rowsMoving = false;

    //! Which kind of thing a tree row stands for, beside its id in Qt::UserRole.
    static constexpr int k_kindRole = Qt::UserRole + 1;
    //! A words or tail row's element id (its value), beside its object's uid in Qt::UserRole; a group row's run.
    static constexpr int k_elementRole = Qt::UserRole + 2;
    //! A group row's kind in k_kindRole: no Subject, since a group is picked as its members.
    static constexpr int k_groupKind = -1;
    //! How long a dragged row is held over a folded group before it opens (QTreeView::autoExpandDelay).
    static constexpr int k_springOpenMs = 1000;
    //! The strip row's id. Overlay uids are minted as "ovl-…" and page ids are input uids, so it is free.
    static inline const QString k_stripId = QStringLiteral("strip");
    //! The action of a mask object's `hides N` chip: highlight what it cuts.
    static inline const QString k_hidesAction = QStringLiteral("hides");
};

}  // namespace StripEdit

#endif // STRIPEDIT_OBJECTSTACK_HPP
