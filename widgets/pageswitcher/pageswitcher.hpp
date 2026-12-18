#ifndef PAGESWITCHER_HPP
#define PAGESWITCHER_HPP

#include <QList>
#include <QPointer>
#include <QString>
#include <QWidget>

#include <functional>

class QButtonGroup;
class QHBoxLayout;
class QLabel;
class QTabWidget;

/**
 * \brief A set of pages as one segmented switch, after a caption: a click shows a page, and the page in front of a
 *        tab widget is the segment checked.
 *
 * It stands in for the tab widget's own tab bar where that bar would cost a row: the main window puts it in its
 * menu bar for the chapter in front, whose own tabs are then hidden. A page need not be in the tab widget yet: its
 * segment is there all the same, and a click asks for it (Page::show), as opening it any other way would.
 */
class PageSwitcher : public QWidget
{
    Q_OBJECT

public:
    struct Page
    {
        QString               title;
        QPointer<QWidget>     widget;   //!< The page in the tab widget; none while it is not opened yet.
        std::function<void()> show;     //!< Brings it to the front, opening it first if need be.
    };

    explicit PageSwitcher(QWidget* parent = nullptr);

    //! Switches @p list, the pages of @p tabs, captioned @p caption; no @p tabs: hidden.
    void bind(QTabWidget* tabs, const QString& caption, const QList<Page>& list);
    //! The room kept after the last segment, at the window's edge.
    void setEndMargin(int px);

private:
    void checkFront();   //!< Checks the segment of the page in front, none when it is none of them.

    QPointer<QTabWidget>    m_tabs;
    QList<Page>             m_list;
    QHBoxLayout*            m_row;
    QLabel*                 m_caption;
    QHBoxLayout*            m_segments;
    QButtonGroup*           m_group;
    QMetaObject::Connection m_follow;   //!< The tab widget's currentChanged.
};

#endif // PAGESWITCHER_HPP
