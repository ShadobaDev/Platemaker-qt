#ifndef STRIPEDIT_CANVASMENU_HPP
#define STRIPEDIT_CANVASMENU_HPP

#include <QList>
#include <QPoint>
#include <QPointer>
#include <QWidget>

#include <array>

class QAction;
class QFrame;
class QToolButton;

namespace StripEdit {

/**
 * \brief How the strip canvas's right-click menu looks and is driven — the application's preferences.
 *
 * Kept in the application's settings (`QSettings`), not in a workspace: it is how this person likes to work,
 * not something a comic carries. Read each time the menu opens, so a change in *Preferences* applies at once.
 */
struct CanvasMenuSettings
{
    enum class Form { Buttons, List };              //!< Buttons around the pointer with a list below, or today's plain menu.
    enum class ListSize { Normal, Compact, Small };  //!< The list's type and row height; Small drops the group titles.

    static constexpr int k_defaultDim = 20;   //!< Percent of black laid over the canvas while the menu is open.
    static constexpr int k_maxDim     = 70;   //!< Past this the strip under the menu can no longer be read.

    Form     form       = Form::Buttons;
    bool     flick      = false;   //!< Also press, move towards an action and release; off, a click chooses.
    ListSize listSize   = ListSize::Compact;
    int      dimPercent = k_defaultDim;

    //! The saved preferences; the defaults for any that were never saved.
    static CanvasMenuSettings load();
    //! Writes all four to the application's settings.
    void save() const;
};

/**
 * \brief The strip canvas's right-click menu: buttons around the pointer, the rest as a list below.
 *
 * A child of the canvas's viewport laid over all of it: it dims the strip, takes the click that closes it,
 * and moves itself in rather than being cut by an edge. It holds no actions of its own — it shows the
 * QActions it is given, so what an entry does, whether it applies and its shortcut stay the object menu's.
 *
 * Driven by a click, or by a flick: the right button held, moved towards a button and released.
 * A release within k_flickDeadZone of the press leaves the menu open, so a slip never acts.
 */
class CanvasMenu : public QWidget
{
    Q_OBJECT

public:
    //! The button slots, clockwise from the top. South is the list's.
    enum Slot { North, NorthEast, East, SouthEast, SouthWest, West, NorthWest, SlotCount };

    /**
     * \brief Opens the menu over @p viewport; it deletes itself when closed.
     *
     * \param viewport  The canvas's viewport, which the menu covers.
     * \param at        The pointer, in @p viewport's coordinates: the centre of the buttons.
     * \param buttons   One action per slot. A hidden action — one that does not apply — is shown greyed,
     *                  never left out, so a slot always holds the same entry for the same kind of object.
     * \param list      The entries below, separators included; hidden ones are skipped. A separator's text
     *                  is its group's title.
     * \param settings  The list's size and the dim.
     * \param flicking  The right button is still down: a release over a button chooses it.
     */
    static CanvasMenu* open(QWidget* viewport, QPoint at, const std::array<QAction*, SlotCount>& buttons,
                            const QList<QAction*>& list, const CanvasMenuSettings& settings, bool flicking);

    //! The held pointer moved to @p at (viewport coordinates): the button or row it points at lights up.
    void flickTo(QPoint at);
    //! The right button was released at @p at: chooses what it points at, or leaves the menu open.
    void flickRelease(QPoint at);

    ~CanvasMenu() override;

protected:
    bool event(QEvent* e) override;
    void paintEvent(QPaintEvent* e) override;
    void mousePressEvent(QMouseEvent* e) override;
    void keyPressEvent(QKeyEvent* e) override;
    void wheelEvent(QWheelEvent* e) override;

private:
    CanvasMenu(QWidget* viewport, const CanvasMenuSettings& settings);

    void build(const std::array<QAction*, SlotCount>& buttons, const QList<QAction*>& list);
    //! Lays the buttons and the list out around m_centre.
    void place();
    //! Moves m_centre so that every part is inside the viewport, then lays them out again.
    void keepInside();
    //! Closes the menu, then does what @p action does — or opens its submenu beside @p from.
    void choose(QAction* action, QWidget* from);
    //! The slot the pointer at @p at points to, or -1: within k_flickDeadZone, or downwards.
    int slotAt(QPoint at) const;
    //! The list's row under @p at, or nullptr.
    QWidget* rowAt(QPoint at) const;
    void setHot(QWidget* hot);

    CanvasMenuSettings                     m_settings;
    QPoint                                 m_centre;
    QPoint                                 m_pointer;          //!< Where the held pointer is, for the flick's line.
    bool                                   m_flicking = false;
    std::array<QToolButton*, SlotCount>    m_buttons{};
    std::array<QAction*, SlotCount>        m_actions{};
    QFrame*                                m_list = nullptr;
    QList<QWidget*>                        m_rows;
    QPointer<QWidget>                      m_hot;              //!< What the flick points at, drawn as pressed.
};

}  // namespace StripEdit

#endif // STRIPEDIT_CANVASMENU_HPP
