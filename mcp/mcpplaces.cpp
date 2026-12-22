#include "mcpplaces.hpp"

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
#include <QScrollBar>
#include <QTabBar>
#include <QTabWidget>
#include <QTextEdit>

#include <algorithm>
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

QJsonArray entriesOf(const QList<QAction*>& actions)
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
        if (sub)
            j.insert("in", entriesOf(sub->actions()));   // empty for a menu filled only as it opens
        out.append(j);
    }
    return out;
}

QJsonArray tabsOf(const QTabBar& bar, const QTabWidget* pages)
{
    QJsonArray out;
    for (int t = 0; t < bar.count(); ++t) {
        QJsonObject j = place("tab", pages ? nameOf(*pages->widget(t)) : QString(), bar.tabText(t));
        if (t == bar.currentIndex())
            j.insert("front", true);
        out.append(j);
    }
    return out;
}

QJsonArray rowsOf(const QAbstractItemView& view)
{
    QJsonArray out;
    if (const QAbstractItemModel* model = view.model())
        for (int r = 0; r < std::min(model->rowCount(view.rootIndex()), k_rowsTold); ++r)
            out.append(seen(model->index(r, 0, view.rootIndex()).data().toString()));
    return out;
}

/**
 * The place @p w is; none when it is only a box that others stand in. @p closed is set when what is inside it is its
 * own (a spin box's field, a list's scroll bars) and not to be told.
 */
std::optional<QJsonObject> placeOf(const QWidget& w, bool& closed)
{
    const QString name = nameOf(w);
    closed             = true;
    if (const auto* bar = qobject_cast<const QMenuBar*>(&w)) {
        QJsonObject j = place("menubar", name, {});
        j.insert("in", entriesOf(bar->actions()));
        closed = false;   // its corner may hold more
        return j;
    }
    if (const auto* b = qobject_cast<const QAbstractButton*>(&w)) {
        const bool  box = qobject_cast<const QCheckBox*>(b) || qobject_cast<const QRadioButton*>(b);
        QJsonObject j   = place(box ? "checkbox" : "button", name, b->text().isEmpty() ? hintOf(w) : b->text());
        if (b->isCheckable())
            j.insert("checked", b->isChecked());
        for (const QMenu* menu : b->findChildren<QMenu*>(Qt::FindDirectChildrenOnly))
            j.insert("in", entriesOf(menu->actions()));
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
        QJsonObject j = place("tabs", name, {});
        j.insert("tabs", tabsOf(*tabs->tabBar(), tabs));
        return j;
    }
    if (const auto* bar = qobject_cast<const QTabBar*>(&w)) {
        closed = true;   // its own arrows and crosses
        if (qobject_cast<const QTabWidget*>(w.parentWidget()) || bar->count() == 0)
            return std::nullopt;   // told with its widget
        QJsonObject j = place("tabs", name, {});
        j.insert("tabs", tabsOf(*bar, nullptr));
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

void collect(const QWidget& parent, bool hidden, QJsonArray& out)
{
    for (QObject* child : parent.children()) {
        const auto* w = qobject_cast<const QWidget*>(child);
        if (!w || w->isWindow() || w->property(k_notAPlace).toBool() || (!hidden && !w->isVisible()))
            continue;
        bool                       closed = false;
        std::optional<QJsonObject> here   = placeOf(*w, closed);
        if (!here) {
            if (!closed)
                collect(*w, hidden, out);
            continue;
        }
        if (!w->isEnabled())
            here->insert("enabled", false);
        if (!w->isVisible())
            here->insert("hidden", true);
        if (!closed) {
            QJsonArray in = here->value("in").toArray();
            collect(*w, hidden, in);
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

QWidget* windowNamed(const QString& asked)
{
    const QList<QWidget*> windows = windowsOnScreen();
    for (QWidget* w : windows)
        if (w->objectName() == asked)
            return w;
    for (QWidget* w : windows)
        if (w->windowTitle() == asked)
            return w;
    return nullptr;
}

QJsonObject windowLine(const QWidget& window)
{
    QJsonObject j = place("window", window.objectName(), window.windowTitle());
    j.insert("width", window.width());
    j.insert("height", window.height());
    if (window.isMaximized())
        j.insert("maximized", true);
    if (window.isModal())
        j.insert("waits", true);
    return j;
}

QJsonObject map(const QWidget& window, bool hidden)
{
    QJsonObject j = windowLine(window);
    QJsonArray  in;
    collect(window, hidden, in);
    j.insert("in", in);
    return j;
}

} // namespace McpPlaces
