#pragma once

#include "scrollsync.hpp"

#include <QPointer>
#include <QWidget>

#include <functional>

class QCheckBox;
class QLabel;
class QScrollArea;
class QSplitter;

/**
 * \brief The diff view: a side shown alone, or two sides next to each other, each under its title, scrolled
 *        together page by page and joined by a gutter of connectors, under a bar that says what to do, moves between differences, takes them all and
 *        ends the diff (*Apply*, *Cancel*).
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

    //! What a diff says: what each side is, and on the bar, what to do.
    struct Titles
    {
        QString left, right, hint;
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
        };
        PagePair spans;
        State    state = State::Same;
    };

    //! The right side, and how the two stand against each other: asked each time, so they follow every change.
    struct Sides
    {
        QWidget*                         right = nullptr;   //!< Owned from the diff's opening.
        QScrollArea*                     leftScroll  = nullptr;
        QScrollArea*                     rightScroll = nullptr;
        std::function<QList<PagePair>()> pairs;         //!< The pages that stand level, joined in the gutter.
        std::function<QList<Stop>()>     differences;   //!< Where *Next* and *Previous* stop.
        std::function<QList<Link>()>     links;         //!< The texts joined in the gutter.
    };

    //! Opens a diff: @p sides' right side beside the left one, scrolled together through their page pairs.
    void open(const Sides& sides, const Titles& titles);
    //! Ends the diff: the right side goes, the left one is shown alone.
    void close();
    //! What the sides say has changed: the gutter is drawn again.
    void refresh();

signals:
    void applyRequested();
    void cancelRequested();
    //! *All ←*: everything the right side says, taken into the left.
    void allTakenRequested();
    void differencesOnlyChanged(bool only);

private:
    class Gutter;
    class Splitter;

    void follow(bool fromLeft);
    //! Draws the gutter between the columns: a band from each page pair's and text's span on the left to its span
    //! on the right, as Meld's middle strip.
    void paintGutter(QWidget& gutter) const;
    //! Scrolls to the next difference below (@p forward) or above where the left side stands.
    void goToDifference(bool forward);
    //! @p side under @p title, in one column of the splitter.
    static QWidget* column(QLabel* title, QWidget* side);

    QWidget*              m_left        = nullptr;
    QWidget*              m_right       = nullptr;
    QWidget*              m_rightColumn = nullptr;   //!< The right side under its title.
    QWidget*              m_bar         = nullptr;
    QLabel*               m_hint        = nullptr;
    QCheckBox*            m_only        = nullptr;
    QLabel*               m_leftTitle   = nullptr;
    QSplitter*            m_sides       = nullptr;
    QPointer<QScrollArea> m_leftScroll;
    QPointer<QScrollArea> m_rightScroll;
    std::function<QList<PagePair>()> m_pairs;
    std::function<QList<Stop>()>     m_differences;
    std::function<QList<Link>()>     m_links;
    bool                            m_following = false;   //!< One side is being moved to follow the other.
};

}  // namespace Diff
