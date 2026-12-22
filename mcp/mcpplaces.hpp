#ifndef MCPPLACES_HPP
#define MCPPLACES_HPP

#include <QJsonObject>
#include <QList>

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

//! The window on screen named @p asked: by its unique name, else by the title the author sees; null when none is.
[[nodiscard]] QWidget* windowNamed(const QString& asked);

//! @p window in a line: its name, title, size, and whether it is a dialog waiting for an answer.
[[nodiscard]] QJsonObject windowLine(const QWidget& window);

//! @p window's places, nested as the author sees them; @p hidden: those not shown now too, each marked.
[[nodiscard]] QJsonObject map(const QWidget& window, bool hidden);

} // namespace McpPlaces

#endif // MCPPLACES_HPP
