#ifndef MCPPLACES_HPP
#define MCPPLACES_HPP

#include <QJsonObject>
#include <QList>
#include <QPointer>
#include <QString>
#include <QStringList>

class QAbstractItemView;
class QModelIndex;
class QWidget;

/**
 * \brief The map of the application an AI assistant finds its way by: every place the author can see or press, read
 *        from the live widgets, so it is always what the application is.
 *
 * A place is told by its unique name (its object name) and by the text the author sees on it, so "Manage profiles…"
 * finds the entry the author means. Only what the author would call a place is on it: a button, a field, a tab, a
 * menu's entry; a layout's own boxes are left out, their contents told one level up. A part that stands several times
 * in a window (a tile, a card, a section) is a place of its own when it has an accessible name, and holds its buttons:
 * a name is unique inside the place it stands in, not in the whole window.
 */
namespace McpPlaces {

//! Marks a window or a widget that is the assistant's own (its frame, its bar) and no place of the application's.
inline constexpr char k_notAPlace[] = "platemakerAssistantBar";

//! A widget's name on the map where it can have no object name of its own (a dock restoreState() must not find), and a
//! dock's name for such a page: a dynamic property.
inline constexpr char k_placeName[] = "platemakerPlaceName";

//! The application's windows on screen: a window, a dialog, a floating dock; not a menu, a tooltip or a k_notAPlace.
[[nodiscard]] QList<QWidget*> windowsOnScreen();

//! The menus open now, the one opened last at the end: a menu bar's, a right-click's.
[[nodiscard]] QList<QWidget*> menusOpen();

//! The window or the open menu named @p asked: by its unique name, else by the title the author sees; null when none is.
[[nodiscard]] QWidget* windowNamed(const QString& asked);

//! @p window in a line: its name, title, size, and whether it is a dialog waiting for an answer.
[[nodiscard]] QJsonObject windowLine(const QWidget& window);

/**
 * \brief One place as it can be reached: the widget or the action behind it.
 */
struct Place
{
    QStringList       path;    //!< The names from the window down to it.
    QString           kind;    //!< As the map tells it: "button", "entry", "tab"…
    QString           text;    //!< What the author reads on it.
    QPointer<QObject> object;  //!< The widget; an entry's or a submenu's QAction; a tab's QTabBar.
    int               tab   = -1;
    bool              shown = true;

    //! Its path; a place told by its text alone ends in that.
    [[nodiscard]] QString told() const
    {
        return path.last().isEmpty() ? (path.first(path.size() - 1) << text).join(QLatin1Char('/')) : path.join(QLatin1Char('/'));
    }
};

//! The places of @p window that @p asked may mean: the end of a path of names ("dockWidgetAction/closeDock"), else the
//! text the author reads; those shown now, else the hidden ones. Several when it is not clear which.
[[nodiscard]] QList<Place> find(const QWidget& window, const QString& asked);

//! Brings @p place into view: its window's tab, dock, page and scroll position. A menu opens; a tab comes to the front.
void reveal(const Place& place);

//! What the author reads on row @p at of @p view: its text, or the accessible name of the tile shown in its stead.
[[nodiscard]] QString rowText(const QAbstractItemView& view, const QModelIndex& at);

//! Whether @p asked names the row or option @p text: as it is, or as the map tells it (spaces run together, cut short).
[[nodiscard]] bool names(const QString& asked, const QString& text);

//! Whether using @p place only goes somewhere (k_goesSomewhere).
[[nodiscard]] bool goes(const Place& place);

//! @p window's places, nested as the author sees them; @p hidden: those not shown now too, each marked.
[[nodiscard]] QJsonObject map(const QWidget& window, bool hidden);

} // namespace McpPlaces

#endif // MCPPLACES_HPP
