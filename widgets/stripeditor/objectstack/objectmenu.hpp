#ifndef STRIPEDIT_OBJECTMENU_HPP
#define STRIPEDIT_OBJECTMENU_HPP

#include "objectstack/canvasmenu.hpp"

#include <QObject>
#include <QPointer>

#include <array>
#include <optional>

class QAction;
class QGraphicsView;
class QMenu;
class QWidget;

namespace StripEdit {

class ColourPair;
class ObjectController;
class PresetStore;
class StripLayout;

/**
 * \brief The object menu — one right-click menu, on the OBJECT STACK and on the canvas alike.
 *
 * The menu is the two widgets' own action list, so they cannot drift apart and
 * every entry keeps its shortcut. Sections are separators in that same list: what the object *looks
 * like*, then where it sits in the stack, then what happens to it as a whole.
 *
 * This holds the entries, decides which apply to the selection, and asks what only a person can answer
 * (a preset's name, a file to import). **What an entry does is the ObjectController's**: delete, blend,
 * convert, re-anchor and the rest are operations on the objects, which OBJECT STATE and the canvas call
 * too, so they live with the objects and the menu only names them.
 *
 * **A menu entry that cannot apply is not greyed, it is absent**; one that cannot apply *now* is greyed.
 * See updateEntries().
 *
 * On the canvas the same entries open as a CanvasMenu — a few as buttons around the pointer, the rest as a
 * list — or as the plain menu, as the person's preferences say (CanvasMenuSettings).
 */
class ObjectMenu : public QObject
{
    Q_OBJECT

signals:
    //! *Apply preset ▸* picked preset @p index; the editor confirms and applies it.
    void presetApplyRequested(int index);
    //! *Reset to default* picked; the editor confirms and resets.
    void resetLookRequested();

public:
    /**
     * \param objects       What the entries act on, and whose selection decides which apply.
     * \param layout        The strip's pages, for *Re-anchor to ▸* and *Fit to strip width*.
     * \param presets       For *Apply preset ▸* and *Save as preset…*.
     * \param tree          The OBJECT STACK's tree, which gets the menu.
     * \param view          The canvas, which gets it too.
     * \param dialogParent  Parent of the submenus and the dialogs.
     */
    ObjectMenu(ObjectController& objects, const StripLayout& layout, PresetStore& presets,
               QWidget* tree, QGraphicsView* view, QWidget* dialogParent, QObject* parent);

    //! The canvas's Esc: out of shape editing, then from words or a bubble back to their object.
    bool eventFilter(QObject* watched, QEvent* e) override;

    /**
     * \brief Where the menu's colour entries read from — the tool column's pair. Never written to.
     *
     * The pair is furniture, not a tool: the tools that spend it hold a reference rather than a colour of
     * their own, and so does this menu. Without one, the two colour entries stay hidden.
     * 
     * \param pair  The source of the menu's colour entries.
     */
    void setColourSource(const ColourPair* pair);

private:
    /**
     * \brief Which entries the selection can take: enabled, greyed or absent.
     *
     * An entry that acts on one object stays disabled while several things are selected rather than
     * quietly acting on the primary, and every selected object has to be able to take an entry, not
     * merely one of them — a menu that acts on part of what is selected is a menu that lied about its
     * subject.
     */
    void updateEntries();
    /**
     * \brief Rebuilds *Apply preset ▸* from the store, so a preset saved a moment ago is already there.
     */
    void rebuildPresetMenu();
    /**
     * \brief Rebuilds *Re-anchor to ▸* from the layout: one entry per page, the current one checked.
     */
    void rebuildReanchorMenu();
    /**
     * \brief Saves the selected object's look as a named preset — everything a preset carries, and no lettering.
     */
    void saveSelectionAsPreset();
    //! Asks for a picture and hands it to the objects to place; says why not when there is no page yet.
    void importPicture();
    /**
     * \brief The canvas menu's buttons for the selection, by CanvasMenu::Slot; none when no object is selected.
     *
     * Duplicate, Delete and Send to back keep their slots; the four diagonals are what the kind of object is
     * most often asked for — a balloon, lettering, artwork, a mask object, or several objects.
     */
    std::optional<std::array<QAction*, CanvasMenu::SlotCount>> canvasButtons() const;
    /**
     * \brief Opens the canvas's menu at @p at, in the viewport's coordinates, in the form the preferences ask for.
     *
     * \param flicking  Opened by the right button's press, still held.
     * \return Whether a menu opened.
     */
    bool openCanvasMenu(QPoint at, bool flicking);

    ObjectController&  m_objects;
    const StripLayout& m_layout;
    PresetStore&       m_presets;
    QWidget*           m_tree         = nullptr;
    QGraphicsView*     m_view         = nullptr;
    QWidget*           m_dialogParent = nullptr;

    /**
     * \brief *Apply preset ▸* on the selection. Restyling something that exists is a different act from
     *        choosing what the next object will be, so it lives with the object rather than with the tool.
     */
    QMenu*            m_presetMenu = nullptr;
    /**
     * \brief *Re-anchor to ▸* on the selection — the explicit way back for an object whose page is gone, and
     *         the only way to move one that is not on the strip, where there is nothing to drag.
     */
    QMenu*            m_reanchorMenu = nullptr;
    // Duplicate / Delete, shared by the object stack's context menu and its keyboard shortcuts, and
    // reachable from the canvas too — the two places a bubble is ever selected.
    QAction*           m_actDuplicate    = nullptr;
    QAction*           m_actDelete       = nullptr;
    QAction*           m_actForward      = nullptr;   //!< Bring forward — one place up the stack.
    QAction*           m_actBackward     = nullptr;   //!< Send back.
    QAction*           m_actToFront      = nullptr;   //!< Bring to front — the top of the stack.
    QAction*           m_actToBack       = nullptr;   //!< Send to back.
    QAction*           m_actGroup        = nullptr;   //!< The selected objects made a group.
    QMenu*             m_addToGroupMenu  = nullptr;   //!< *Add to group ▸*: one entry per group.
    QAction*           m_actUngroupFrom  = nullptr;   //!< *Remove from group*: the selected objects out of theirs.
    QAction*           m_actUngroup      = nullptr;   //!< The whole groups selected made no groups.
    QAction*           m_actRenameGroup  = nullptr;   //!< The one whole group selected renamed, in the stack.
    QMenu*             m_blendMenu       = nullptr;   //!< The six blend modes, checkable, on the selection.
    QMenu*             m_convertMenu     = nullptr;   //!< The two kinds the selection can be made into.
    QAction*           m_actToText       = nullptr;   //!< Convert to ▸ Text: no silhouette at all.
    QAction*           m_actToBalloon    = nullptr;   //!< Convert to ▸ Balloon: the tiles' silhouette.
    QAction*           m_actNaturalSize  = nullptr;   //!< Artwork at 100% — the size it was drawn at.
    QAction*           m_actFitToStrip   = nullptr;   //!< Artwork as wide as the strip, and no wider.
    QAction*           m_actFitToText    = nullptr;   //!< The box sized to the lettering — OBJECT STATE's *Fit*.
    QAction*           m_actAddWords     = nullptr;   //!< More words on a balloon or a picture — OBJECT STATE's too.
    QAction*           m_actAddBubble    = nullptr;   //!< One more bubble at the end of a balloon's chain.
    QAction*           m_actAddTail      = nullptr;   //!< One more tail on a balloon.
    QAction*           m_actAddMask      = nullptr;   //!< A mask of the object's own, when it has none.
    QAction*           m_actHued         = nullptr;   //!< A mask object's Hued, toggled (Mask::hued).
    QAction*           m_actJoin         = nullptr;   //!< Two balloons made one, bridged where they are nearest.
    QAction*           m_actEditShape    = nullptr;   //!< Shape editing of one balloon, on and off.
    QAction*           m_actResetLook    = nullptr;   //!< *Reset to default*: the default look, no origin.
    QMenu*             m_nodeTypeMenu    = nullptr;   //!< *Point type ▸*: the picked Curve node's type.
    QAction*           m_actAddHandles   = nullptr;   //!< The picked Curve node's missing handles, made real.
    QAction*           m_actToCurve      = nullptr;   //!< One balloon's outline made a Curve.
    QAction*           m_actReroll       = nullptr;   //!< A new style seed for the selected balloons.
    QAction*           m_actFill         = nullptr;   //!< Fill with the primary colour.
    QAction*           m_actOutline      = nullptr;   //!< Outline with the secondary colour.
    QAction*           m_actSavePreset   = nullptr;   //!< Saves the selected bubble's look as a named preset.
    const ColourPair*  m_colours         = nullptr;   //!< The pair the two colour entries spend.
    QAction*           m_actImport       = nullptr;   //!< Bring in artwork drawn outside Platemaker.
    QPointer<CanvasMenu> m_canvasMenu;                //!< The canvas menu while it is open.
    bool               m_flickOpened     = false;     //!< The press opened the menu; the release's request is spent.
};

}  // namespace StripEdit

#endif // STRIPEDIT_OBJECTMENU_HPP
