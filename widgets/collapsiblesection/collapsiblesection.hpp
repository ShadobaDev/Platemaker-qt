#ifndef COLLAPSIBLESECTION_HPP
#define COLLAPSIBLESECTION_HPP

#include <QString>
#include <QWidget>

class QToolButton;
class QVBoxLayout;

/**
 * \brief A titled row that folds one widget away.
 *
 * Qt has no such thing: a checkable `QGroupBox` puts a checkbox in the title that means *enabled*, not
 * *expanded*, and reads as "turn this off" to anyone who has met one before. This is the other idiom —
 * a disclosure arrow — built out of a flat `QToolButton` and a content widget, so it wears the palette
 * like everything else and carries no colours of its own.
 *
 * Expansion is the artist's business: nothing here opens or closes a section on its own. Whoever owns
 * the sections decides what starts open and is free to remember it between sessions. A section alone on its
 * page can be pinned open (setPinnedOpen()): it looks expanded and ignores clicks, its remembered expansion left
 * as it was.
 */
class CollapsibleSection : public QWidget
{
    Q_OBJECT

public:
    //! How far the content is indented, in pixels: a collapsed stack of headers reads as a list and an
    //! expanded one as a tree.
    static constexpr int k_contentIndent = 12;

    explicit CollapsibleSection(const QString& title, QWidget* parent = nullptr);

    /**
     * \brief Puts \p content inside, taking it into this widget's layout.
     *
     * One content widget per section. Calling it again replaces the previous one, which is not the
     * expected use — a section is built once and then bound to different subjects.
     */
    void setContent(QWidget* content);

    void setTitle(const QString& title);

    [[nodiscard]] bool isExpanded() const;
    void setExpanded(bool expanded);

    /**
     * \brief Shows the section expanded and deaf to clicks while @p pinned, whatever the artist chose.
     *
     * For a section with nothing beside it to fold away for. isExpanded() and expandedChanged() keep meaning
     * the artist's choice, which comes back when the pin goes.
     */
    void setPinnedOpen(bool pinned);

signals:
    void expandedChanged(bool expanded);

private:
    QToolButton* m_header  = nullptr;
    QVBoxLayout* m_lay     = nullptr;
    QWidget*     m_content = nullptr;
    bool         m_pinned  = false;
    bool         m_chosen  = false;   //!< The artist's expansion while pinned; the header holds it otherwise.

    //! Shows the content and the arrow for the header's state.
    void showState();
};

#endif // COLLAPSIBLESECTION_HPP
