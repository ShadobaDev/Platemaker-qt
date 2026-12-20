#pragma once

#include "scrollsync.hpp"

#include <QPointer>
#include <QWidget>

#include <functional>

class QToolButton;
class QLabel;
class QAbstractScrollArea;
class QVBoxLayout;
class QShortcut;
class QSplitter;

/**
 * \brief The diff view: a side shown alone, or two sides next to each other, scrolled together page by page and
 *        joined by a gutter of connectors, under a bar of joined controls at its right end: how the sides are shown,
 *        the differences walked (which one of how many), everything taken across, and a session's end (*Apply*,
 *        *Cancel*).
 *
 * It knows nothing of what the sides show: each says where its pages and its differences stand (the functions it is
 * given), and what *All ←*, *Differences only*, *Apply* and *Cancel* do is the owner's. The left side is always
 * there; the right one only while a diff is open.
 */
namespace Diff {

class View : public QWidget
{
    Q_OBJECT
public:
    //! @p left: the side shown alone, and on the left of a diff; owned.
    explicit View(QWidget* left, QWidget* parent = nullptr);

    [[nodiscard]] QWidget* left() const { return m_left; }
    [[nodiscard]] QWidget* right() const { return m_right; }
    [[nodiscard]] bool     isOpen() const { return m_right != nullptr; }
    //! Whether *Differences only* is checked: the sides should hide what is in step.
    [[nodiscard]] bool differencesOnly() const;
    //! Whether *Scroll together* is checked: the sides should stand level, page by page. Unchecked, each is laid out
    //! as its own content makes it, and scrolls alone.
    [[nodiscard]] bool scrollsTogether() const;

    //! What a diff's bar says: *All ←*'s text (taking the right side's into the left), *All →*'s, and what to do, as
    //! the bar's tooltip.
    struct Labels
    {
        QString allIn, allOut, hint;
    };

    /**
     * \brief A text joined across the gutter: its span on each side, in the heights of each side's content. A text
     *        one side has alone has, on the other, a point (height 0) where it would stand.
     */
    struct Link
    {
        enum class State
        {
            Same,      //!< In step.
            Differs,   //!< Its text differs.
            Moved,     //!< It stands on another page.
            Alone,     //!< One side only has it.
            Offered,   //!< Only the side taken from has it: what it would bring (an import's file).
        };
        PagePair spans;
        State    state = State::Same;

        //! Its colour in the gutter, and of the words that differ in a text-box: as Meld colours them, translucent.
        [[nodiscard]] static QColor colourOf(State state);
    };

    //! The right side, and how the two stand against each other: asked each time, so they follow every change.
    struct Sides
    {
        QWidget*                         right = nullptr;   //!< Held from the diff's opening; close() gives it back.
        //! Each side's scrolled area: a height on a side is in its content, the top of what it scrolls being 0.
        QAbstractScrollArea*             leftScroll  = nullptr;
        QAbstractScrollArea*             rightScroll = nullptr;
        std::function<QList<PagePair>()> pairs;         //!< The pages that stand level, joined in the gutter.
        std::function<QList<Stop>()>     differences;   //!< Where *Next* and *Previous* stop.
        std::function<QList<Link>()>     links;         //!< The texts joined in the gutter.
        //! Whether the diff is a session that ends with *Apply* or *Cancel*.
        bool ends = true;
        //! Whether everything can go both ways (*All →* beside *All ←*), or only into the left side.
        bool bothWays = false;
        //! Where the left side's content ends, across its viewport: the gutter reaches from there over the empty
        //! room beside it. Unset, or past the viewport: from the viewport's edge.
        std::function<int()> leftEnd;
    };

    //! Opens a diff, none being open: @p sides' right side beside the left one, scrolled together through their pages
    //! (unless *Scroll together* is unchecked).
    void open(const Sides& sides, const Labels& labels);
    //! Ends the diff, the left side shown alone. @return The right side, hidden and with no parent: the owner's.
    QWidget* close();
    //! The left side back in its column, after its owner lent it to another view's diff.
    void takeBackLeft();
    //! What the sides say has changed: the gutter is drawn again.
    void refresh();
    //! Sizes the bar's buttons at the saved tile size (tilesize.hpp), as the tool rail's tiles.
    void applyTileSize();

protected:
    //! The left side's viewport resized: the gutter's reach over it follows.
    bool eventFilter(QObject* watched, QEvent* event) override;

signals:
    void applyRequested();
    void cancelRequested();
    //! *All ←*: everything the right side says, into the left; or, *All →* (@p right), the left's into the right.
    void allRequested(bool right);
    //! *Differences only* or *Scroll together* turned: the owner shows its sides again (differencesOnly(),
    //! scrollsTogether()).
    void sidesChanged();

private:
    class Gutter;
    class Map;
    class Reach;
    class Splitter;

    //! The other side level with the one scrolled (@p fromLeft: the left), if they scroll together or @p always.
    void follow(bool fromLeft, bool always = false);
    //! Draws the gutter on @p target: a band from each page pair's and text's span on the left to its span on the
    //! right, as Meld's middle strip, its ends at @p from and @p to in @p target's x. The gutter and its reach each
    //! draw their part of the same bands.
    void paintGutter(QWidget& target, qreal from, qreal to) const;
    //! How wide the empty room is between the left side's content and the gutter.
    [[nodiscard]] int reachWidth() const;
    //! Scrolls to the next difference below (@p forward) or above where the left side stands.
    void goToDifference(bool forward);
    //! @p side in one column of the splitter.
    static QWidget* column(QWidget* side);
    //! Which difference is current, of how many: "3 / 12", or "– / 12" before one is gone to.
    void updateCount();

    QWidget*              m_left        = nullptr;
    QWidget*              m_right       = nullptr;
    QWidget*              m_rightColumn = nullptr;   //!< The right side's column.
    QWidget*              m_bar         = nullptr;
    QToolButton*          m_only        = nullptr;
    QToolButton*          m_together    = nullptr;   //!< *Scroll together*.
    QVBoxLayout*          m_leftColumn  = nullptr;   //!< The left side's column.
    QWidget*              m_ends        = nullptr;   //!< *Apply*, *Cancel*: a session's.
    QToolButton*          m_all         = nullptr;   //!< *All ←*.
    QToolButton*          m_allRight    = nullptr;   //!< *All →*: a diff that goes both ways.
    QLabel*               m_count       = nullptr;   //!< updateCount().
    QSplitter*            m_sides       = nullptr;
    QWidget*              m_reach       = nullptr;   //!< The gutter drawn on, over the left side's empty room.
    QWidget*              m_map         = nullptr;   //!< The difference map, at the right edge: while a diff is open.
    QPointer<QAbstractScrollArea> m_leftScroll;
    QPointer<QAbstractScrollArea> m_rightScroll;
    std::function<QList<PagePair>()> m_pairs;
    std::function<QList<Stop>()>     m_differences;
    std::function<QList<Link>()>     m_links;
    std::function<int()>             m_leftEnd;
    //! The difference *Next* or *Previous* last went to: what Alt+← and Alt+→ take across. Once only: taken, it is
    //! gone, and the next is gone to first.
    Stop                            m_current;
    int                             m_currentAt = -1;   //!< Where it stands on the left; -1: none gone to yet.
    QList<QShortcut*>               m_keys;   //!< The Alt+arrow keys: on while a diff is open.
    bool                            m_following = false;   //!< One side is being moved to follow the other.
    bool                            m_lastFromLeft = true;   //!< The side scrolled last is the left one.
};

}  // namespace Diff
