#ifndef PLACENAME_HPP
#define PLACENAME_HPP

#include <QObject>
#include <QString>

/**
 * \file
 * What the code that makes a widget or a menu's entry says of it for the assistant's map (McpPlaces): its name, and
 * whether using it only takes the author somewhere.
 */

//! Set on a button or an entry that only goes somewhere (opens a window or a dialog of Platemaker's own, shows a page)
//! and changes nothing by itself. An assistant may use it on the author's workspace; any other, only on a stage.
inline constexpr char k_goesSomewhere[] = "platemakerGoesSomewhere";

//! @p object named @p name, for a chain: `connect(named(menu.addAction(…), "rename"), …)`.
template <class T>
T* named(T* object, const char* name)
{
    object->setObjectName(QLatin1String(name));
    return object;
}

//! @p object marked k_goesSomewhere.
template <class T>
T* goesSomewhere(T* object)
{
    object->setProperty(k_goesSomewhere, true);
    return object;
}

#endif // PLACENAME_HPP
