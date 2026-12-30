#include "mcpplaces.hpp"
#include "placename.hpp"

#include <QAbstractItemView>
#include <QAbstractSlider>
#include <QAbstractSpinBox>
#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QDockWidget>
#include <QFormLayout>
#include <QGraphicsView>
#include <QGroupBox>
#include <QHeaderView>
#include <QJsonArray>
#include <QLabel>
#include <QLineEdit>
#include <QMainWindow>
#include <QMenu>
#include <QMenuBar>
#include <QMetaEnum>
#include <QPlainTextEdit>
#include <QRadioButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTabBar>
#include <QTabWidget>
#include <QTextEdit>

#include <algorithm>
#include <iterator>
#include <optional>

namespace McpPlaces {
namespace {

//! How much of a field's text, and how many of a list's rows, the map tells.
constexpr int k_valueLength = 80;
constexpr int k_rowsTold    = 30;

//! @p text as the author reads it: no mnemonic's ampersand, on one line, cut short.
QString seen(QString text)
{
    text.replace(QLatin1String("&&"), QLatin1String("\x01")).remove(QLatin1Char('&')).replace(QLatin1Char('\x01'), QLatin1Char('&'));
    text = text.simplified();
    return text.size() > k_valueLength ? text.left(k_valueLength) + QChar(0x2026) : text;
}

//! The caption beside @p field: its form row's label, or the label whose buddy it is.
QString captionOf(const QWidget& field)
{
    const QWidget* parent = field.parentWidget();
    if (!parent)
        return {};
    for (const QFormLayout* form : parent->findChildren<QFormLayout*>())
        if (const auto* label = qobject_cast<const QLabel*>(form->labelForField(const_cast<QWidget*>(&field))))
            return label->text();
    for (const QLabel* label : parent->findChildren<QLabel*>(Qt::FindDirectChildrenOnly))
        if (label->buddy() == &field)
            return label->text();
    return {};
}

//! What @p w is, where it shows no text of its own: its accessible name, else its tooltip.
QString hintOf(const QWidget& w)
{
    return w.accessibleName().isEmpty() ? w.toolTip() : w.accessibleName();
}

//! @p w's unique name: its object name; what Qt makes itself, by what it is: a dialog's standard
//! button by its role ("Ok", "Cancel").
QString nameOf(const QWidget& w)
{
    if (const QString given = w.property(k_placeName).toString(); !given.isEmpty())
        return given;
    if (!w.objectName().isEmpty())
        return w.objectName();
    if (w.windowType() == Qt::Popup)
        return QStringLiteral("contextMenu");
    if (qobject_cast<const QTabBar*>(&w) && qobject_cast<const QMainWindow*>(w.parentWidget()))
        return QStringLiteral("dockTabs");   // Qt's own, over docks that share a place
    if (const auto* box = qobject_cast<const QDialogButtonBox*>(w.parentWidget()))
        if (auto* button = qobject_cast<QAbstractButton*>(const_cast<QWidget*>(&w)))
            if (const auto standard = box->standardButton(button); standard != QDialogButtonBox::NoButton)
                return QString::fromLatin1(QMetaEnum::fromType<QDialogButtonBox::StandardButtons>().valueToKey(standard));
    return {};
}

QJsonObject place(const char* kind, const QString& name, const QString& text)
{
    QJsonObject j{{"kind", kind}};
    if (!name.isEmpty())
        j.insert("name", name);
    if (!text.isEmpty())
        j.insert("text", seen(text));
    return j;
}

//! What a walk over a window notes besides the map it tells: each place with what is behind it.
struct Walk
{
    bool          hidden = false;
    QStringList   path  = {};
    QList<Place>  found = {};

    void note(const QJsonObject& told, QObject* object, bool shown, int tab = -1)
    {
        found.append({path + QStringList(told.value("name").toString()), told.value("kind").toString(),
                      told.value("text").toString(), object, tab, shown});
    }
};

//! Goes into a place named @p name for as long as it lives.
class Inside
{
public:
    Inside(Walk& walk, const QJsonObject& told) : m_walk(walk) { m_walk.path << told.value("name").toString(); }
    ~Inside() { m_walk.path.removeLast(); }

private:
    Walk& m_walk;
};

QJsonArray entriesOf(const QList<QAction*>& actions, Walk& walk)
{
    QJsonArray out;
    for (const QAction* a : actions) {
        if (a->isSeparator() || !a->isVisible())
            continue;
        const QMenu* sub = a->menu();
        QJsonObject  j   = place(sub ? "menu" : "entry", sub ? sub->objectName() : a->objectName(), a->text());
        if (!a->isEnabled())
            j.insert("enabled", false);
        if (a->isCheckable())
            j.insert("checked", a->isChecked());
        if (!a->shortcut().isEmpty())
            j.insert("shortcut", a->shortcut().toString(QKeySequence::NativeText));
        if (a->property(k_goesSomewhere).toBool())
            j.insert("goes", true);
        walk.note(j, const_cast<QAction*>(a), true);
        if (sub) {
            const Inside inside(walk, j);
            j.insert("in", entriesOf(sub->actions(), walk));   // empty for a menu filled only as it opens
        }
        out.append(j);
    }
    return out;
}

QJsonArray tabsOf(const QTabBar& bar, const QTabWidget* pages, Walk& walk)
{
    QJsonArray out;
    for (int t = 0; t < bar.count(); ++t) {
        QJsonObject j = place("tab", pages ? nameOf(*pages->widget(t)) : QString(), bar.tabText(t));
        if (t == bar.currentIndex())
            j.insert("front", true);
        walk.note(j, const_cast<QTabBar*>(&bar), bar.isVisible(), t);
        out.append(j);
    }
    return out;
}

QJsonArray rowsOf(const QAbstractItemView& view)
{
    QJsonArray out;
    if (const QAbstractItemModel* model = view.model())
        for (int r = 0; r < std::min(model->rowCount(view.rootIndex()), k_rowsTold); ++r)
            out.append(seen(rowText(view, model->index(r, 0, view.rootIndex()))));
    return out;
}

/**
 * The place @p w is; none when it is only a box that others stand in. @p closed is set when what is inside it is its
 * own (a spin box's field, a list's scroll bars) and not to be told.
 */
std::optional<QJsonObject> placeOf(const QWidget& w, bool& closed, Walk& walk)
{
    const QString name = nameOf(w);
    closed             = true;
    if (const auto* bar = qobject_cast<const QMenuBar*>(&w)) {
        QJsonObject j = place("menubar", name, {});
        const Inside inside(walk, j);
        j.insert("in", entriesOf(bar->actions(), walk));
        closed = false;   // its corner may hold more
        return j;
    }
    if (w.inherits("QTableCornerButton"))
        return std::nullopt;   // Qt's own, at a table's headers
    if (const auto* b = qobject_cast<const QAbstractButton*>(&w)) {
        const bool  box = qobject_cast<const QCheckBox*>(b) || qobject_cast<const QRadioButton*>(b);
        QJsonObject j   = place(box ? "checkbox" : "button", name, b->text().isEmpty() ? hintOf(w) : b->text());
        if (b->isCheckable())
            j.insert("checked", b->isChecked());
        if (b->property(k_goesSomewhere).toBool())
            j.insert("goes", true);
        const Inside inside(walk, j);
        for (const QMenu* menu : b->findChildren<QMenu*>(Qt::FindDirectChildrenOnly))
            j.insert("in", entriesOf(menu->actions(), walk));
        return j;
    }
    const auto field = [&](const char* kind, const QString& value) {
        const QString caption = captionOf(w);
        QJsonObject   j       = place(kind, name, caption.isEmpty() ? hintOf(w) : caption);
        j.insert("value", seen(value));
        return j;
    };
    if (const auto* c = qobject_cast<const QComboBox*>(&w)) {
        QJsonObject j = field("choice", c->currentText());
        QJsonArray  options;
        for (int i = 0; i < std::min(c->count(), k_rowsTold); ++i)
            options.append(seen(c->itemText(i)));
        j.insert("options", options);
        return j;
    }
    if (const auto* s = qobject_cast<const QAbstractSpinBox*>(&w))
        return field("number", s->text());
    if (const auto* e = qobject_cast<const QLineEdit*>(&w))
        return field("field", e->text());
    if (const auto* e = qobject_cast<const QPlainTextEdit*>(&w))
        return field("field", e->toPlainText());
    if (const auto* e = qobject_cast<const QTextEdit*>(&w))
        return field("field", e->toPlainText());
    if (qobject_cast<const QScrollBar*>(&w))
        return std::nullopt;
    if (const auto* s = qobject_cast<const QAbstractSlider*>(&w); s && !w.inherits("QAbstractScrollArea"))
        return field("slider", QString::number(s->value()));
    if (qobject_cast<const QHeaderView*>(&w))
        return std::nullopt;
    if (const auto* v = qobject_cast<const QAbstractItemView*>(&w)) {
        closed = false;   // a row may hold a tile
        QJsonObject j = place("list", name, hintOf(w));
        j.insert("rows", rowsOf(*v));
        return j;
    }
    if (qobject_cast<const QGraphicsView*>(&w))
        return place("canvas", name, hintOf(w));

    closed = false;   // the rest hold others
    if (const auto* tabs = qobject_cast<const QTabWidget*>(&w)) {
        QJsonObject  j = place("tabs", name, {});
        const Inside inside(walk, j);
        j.insert("tabs", tabsOf(*tabs->tabBar(), tabs, walk));
        return j;
    }
    if (const auto* bar = qobject_cast<const QTabBar*>(&w)) {
        closed = true;   // its own arrows and crosses
        if (qobject_cast<const QTabWidget*>(w.parentWidget()) || bar->count() == 0)
            return std::nullopt;   // told with its widget
        QJsonObject  j = place("tabs", name, {});
        const Inside inside(walk, j);
        j.insert("tabs", tabsOf(*bar, nullptr, walk));
        return j;
    }
    if (const auto* dock = qobject_cast<const QDockWidget*>(&w))
        return place("dock", name, dock->windowTitle());
    if (const auto* group = qobject_cast<const QGroupBox*>(&w)) {
        QJsonObject j = place("group", name, group->title());
        if (group->isCheckable())
            j.insert("checked", group->isChecked());
        return j;
    }
    if (w.contextMenuPolicy() == Qt::CustomContextMenu)   // a surface with a menu of its own
        return place("area", name, hintOf(w));
    if (!w.accessibleName().isEmpty())
        return place("part", name, w.accessibleName());
    return std::nullopt;
}

void collect(const QWidget& parent, Walk& walk, QJsonArray& out)
{
    for (QObject* child : parent.children()) {
        const auto* w = qobject_cast<const QWidget*>(child);
        if (!w || w->isWindow() || w->property(k_notAPlace).toBool() || (!walk.hidden && !w->isVisible()))
            continue;
        bool                       closed = false;
        std::optional<QJsonObject> here   = placeOf(*w, closed, walk);
        if (!here) {
            if (!closed)
                collect(*w, walk, out);
            continue;
        }
        if (!w->isEnabled())
            here->insert("enabled", false);
        if (!w->isVisible())
            here->insert("hidden", true);
        walk.note(*here, const_cast<QWidget*>(w), w->isVisible());
        if (!closed) {
            const Inside inside(walk, *here);
            QJsonArray in = here->value("in").toArray();
            collect(*w, walk, in);
            if (!in.isEmpty())
                here->insert("in", in);
        }
        out.append(*here);
    }
}

} // namespace

QList<QWidget*> windowsOnScreen()
{
    // By type: Qt::Popup's flag holds Qt::Window's bit, so a mask test would turn every window away.
    QList<QWidget*> windows;
    for (QWidget* w : QApplication::topLevelWidgets()) {
        const Qt::WindowType type = w->windowType();
        if (w->isVisible() && !w->property(k_notAPlace).toBool()
            && (type == Qt::Window || type == Qt::Dialog || type == Qt::Tool))
            windows << w;
    }
    return windows;
}

QList<QWidget*> menusOpen()
{
    QList<QWidget*> menus;
    for (QWidget* w : QApplication::topLevelWidgets())
        if (w->isVisible() && w->windowType() == Qt::Popup)
            menus << w;
    // The one that has the input was opened last.
    if (QWidget* last = QApplication::activePopupWidget(); last && menus.removeOne(last))
        menus << last;
    return menus;
}

QWidget* windowNamed(const QString& asked)
{
    QList<QWidget*> windows = windowsOnScreen();
    if (QWidget* waiting = QApplication::activeModalWidget(); waiting && windows.removeOne(waiting))
        windows.prepend(waiting);   // of two of one title, the one in front
    const QList<QWidget*> menus = menusOpen();
    for (auto menu = menus.crbegin(); menu != menus.crend(); ++menu)
        windows << *menu;
    for (QWidget* w : std::as_const(windows))
        if (nameOf(*w) == asked)
            return w;
    for (QWidget* w : std::as_const(windows))
        if (w->windowTitle() == asked)
            return w;
    return nullptr;
}

QJsonObject windowLine(const QWidget& window)
{
    QJsonObject j = place(window.windowType() == Qt::Popup ? "menu" : "window", nameOf(window), window.windowTitle());
    j.insert("width", window.width());
    j.insert("height", window.height());
    if (window.isMaximized())
        j.insert("maximized", true);
    if (window.isModal())
        j.insert("waits", true);
    return j;
}

namespace {

QJsonArray walked(const QWidget& window, Walk& walk)
{
    if (const auto* menu = qobject_cast<const QMenu*>(&window))
        return entriesOf(menu->actions(), walk);
    QJsonArray in;
    collect(window, walk, in);
    return in;
}

//! Opens the menu @p entry opens, its parents' first, where it hangs from them.
void openMenu(QAction* entry)
{
    QMenu* const menu = entry->menu();
    if (!menu || menu->isVisible())
        return;
    for (QObject* holder : entry->associatedObjects()) {
        if (auto* bar = qobject_cast<QMenuBar*>(holder)) {
            menu->popup(bar->mapToGlobal(bar->actionGeometry(entry).bottomLeft()));
            return;
        }
        if (auto* parent = qobject_cast<QMenu*>(holder)) {
            if (!parent->isVisible())
                openMenu(parent->menuAction());
            parent->setActiveAction(entry);
            if (!menu->isVisible())
                menu->popup(parent->mapToGlobal(parent->actionGeometry(entry).topRight()));
            return;
        }
        if (auto* button = qobject_cast<QWidget*>(holder)) {
            menu->popup(button->mapToGlobal(QPoint(0, button->height())));
            return;
        }
    }
}

} // namespace

QJsonObject map(const QWidget& window, bool hidden)
{
    QJsonObject j = windowLine(window);
    Walk        walk{hidden};
    j.insert("in", walked(window, walk));
    return j;
}

QList<Place> find(const QWidget& window, const QString& asked)
{
    Walk walk{true};
    walked(window, walk);
    const QStringList names = asked.split(QLatin1Char('/'));
    QList<Place>      byName, byText;
    for (const Place& p : std::as_const(walk.found)) {
        QStringList path = p.path;
        path.removeAll(QString());
        if (!p.path.last().isEmpty() && path.size() >= names.size() && path.last(names.size()) == names)
            byName << p;
        else if (p.text.compare(asked, Qt::CaseInsensitive) == 0)
            byText << p;
    }
    const QList<Place>& found = byName.isEmpty() ? byText : byName;
    QList<Place>        shown;
    std::ranges::copy_if(found, std::back_inserter(shown), &Place::shown);
    return shown.isEmpty() ? found : shown;
}

QString rowText(const QAbstractItemView& view, const QModelIndex& at)
{
    const QString  text = at.data().toString();
    const QWidget* tile = view.indexWidget(at);
    return text.isEmpty() && tile ? tile->accessibleName() : text;
}

bool names(const QString& asked, const QString& text)
{
    return asked.compare(text, Qt::CaseInsensitive) == 0 || asked.compare(seen(text), Qt::CaseInsensitive) == 0;
}

bool goes(const Place& place)
{
    return place.object && place.object->property(k_goesSomewhere).toBool();
}

void reveal(const Place& place)
{
    if (auto* entry = qobject_cast<QAction*>(place.object)) {
        openMenu(entry);
        return;
    }
    auto* widget = qobject_cast<QWidget*>(place.object);
    if (!widget)
        return;
    // Outermost first: a page inside a hidden page has no place on screen to scroll to yet.
    QWidgetList up;
    for (QWidget* w = widget; w && !w->isWindow(); w = w->parentWidget())
        up.prepend(w);
    for (QWidget* w : std::as_const(up)) {
        for (QWidget* above = w->parentWidget(); above; above = above->parentWidget())
            if (auto* tabs = qobject_cast<QTabWidget*>(above)) {
                if (tabs->indexOf(w) >= 0)
                    tabs->setCurrentWidget(w);
                break;
            }
        if (auto* dock = qobject_cast<QDockWidget*>(w); dock && !dock->features().testFlag(QDockWidget::NoDockWidgetFeatures)) {
            dock->show();
            dock->raise();
        }
    }
    if (auto* bar = qobject_cast<QTabBar*>(widget); bar && place.tab >= 0)
        bar->setCurrentIndex(place.tab);
    for (QWidget* w = widget->parentWidget(); w; w = w->parentWidget())
        if (auto* scroll = qobject_cast<QScrollArea*>(w))
            scroll->ensureWidgetVisible(widget);
    widget->window()->raise();
}

} // namespace McpPlaces
