#ifndef STRIPEDIT_CATEGORYTABS_HPP
#define STRIPEDIT_CATEGORYTABS_HPP

#include <QList>
#include <QString>
#include <QWidget>

class QTabBar;
class QVBoxLayout;

namespace StripEdit {

/**
 * \brief A panel's parts sorted into categories, with a thin tab per category while two or more have a part shown.
 *
 * It knows nothing of what is selected. Which parts are shown is decided where it always was (each part is shown
 * or hidden by its owner); this widget only reads the result, through the parts' show and hide events. A category
 * is present while any of its parts is shown; with two or more present, the tab row shows and one category's page
 * at a time; with fewer, the row hides and the one present page shows.
 *
 * The tab picked is remembered across sessions per set of present categories, so a selection with the same
 * categories opens where the last one was left. A set never picked opens on the preferred category if present,
 * else the first. A CollapsibleSection alone on the page shown is pinned open.
 */
class CategoryTabs : public QWidget
{
public:
    //! @p settingsKey prefixes where the picked tab is remembered.
    CategoryTabs(QString settingsKey, QWidget* parent);

    //! Adds a category named @p title, after the others; its index is how parts are given to it.
    int addCategory(const QString& title);

    //! Puts @p part on category @p category's page, after the parts already there.
    void addPart(int category, QWidget* part);

    //! The category a set of present categories opens on when none was picked for it yet.
    void setPreferred(int category) { m_preferred = category; }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    //! Shows the tab row and the pages for the parts shown now.
    void refresh();
    //! Where the tab picked for the present categories is remembered.
    QString memoryKey() const;

    QString             m_settingsKey;
    QTabBar*            m_bar   = nullptr;
    QVBoxLayout*        m_lay   = nullptr;
    QList<QWidget*>     m_pages;      //!< One per category, in the order added.
    QList<QList<QWidget*>> m_parts;   //!< Each category's parts.
    QList<int>          m_present;    //!< The categories with a part shown, as of the last refresh().
    int                 m_preferred = -1;
};

}  // namespace StripEdit

#endif  // STRIPEDIT_CATEGORYTABS_HPP
