#pragma once

#include "scrollsync.hpp"

#include <QPointer>
#include <QWidget>

#include <functional>

class QLabel;
class QScrollArea;
class QSplitter;

/**
 * \brief The diff view: a side shown alone, or two sides next to each other, each under its title, scrolled
 *        together page by page, under a bar that says what to do and ends the diff (*Apply*, *Cancel*).
 *
 * It knows nothing of what the sides show: each says where its pages stand (the pairs it is given), and what
 * *Apply* and *Cancel* do is the owner's. The left side is always there; the right one only while a diff is open.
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

    //! What a diff says: what each side is, and on the bar, what to do.
    struct Titles
    {
        QString left, right, hint;
    };

    /**
     * \brief Opens a diff: @p right (owned from now on) beside the left side. The two scroll areas move together
     *        through the page pairs @p pairs gives, asked each time, so they follow every change of either side's
     *        layout.
     */
    void open(QWidget* right, const Titles& titles, QScrollArea* leftScroll, QScrollArea* rightScroll,
              std::function<QList<PagePair>()> pairs);
    //! Ends the diff: the right side goes, the left one is shown alone.
    void close();

signals:
    void applyRequested();
    void cancelRequested();

private:
    void follow(bool fromLeft);
    //! @p side under @p title, in one column of the splitter.
    static QWidget* column(QLabel* title, QWidget* side);

    QWidget*                         m_left   = nullptr;
    QWidget*                         m_right       = nullptr;
    QWidget*                         m_rightColumn = nullptr;   //!< The right side under its title.
    QWidget*                         m_bar         = nullptr;
    QLabel*                          m_hint        = nullptr;
    QLabel*                          m_leftTitle   = nullptr;
    QSplitter*                       m_sides  = nullptr;
    QPointer<QScrollArea>            m_leftScroll;
    QPointer<QScrollArea>            m_rightScroll;
    std::function<QList<PagePair>()> m_pairs;
    bool                             m_following = false;   //!< One side is being moved to follow the other.
};

}  // namespace Diff
