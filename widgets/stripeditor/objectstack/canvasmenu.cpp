#include "objectstack/canvasmenu.hpp"

#include <QAbstractButton>
#include <QAction>
#include <QFrame>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QLabel>
#include <QMenu>
#include <QPainter>
#include <QSettings>
#include <QStyle>
#include <QToolButton>
#include <QVBoxLayout>
#include <QtMath>

#include <algorithm>
#include <cmath>

namespace StripEdit {

namespace {

const QString k_keyForm     = QStringLiteral("canvasMenu/form");
const QString k_keyFlick    = QStringLiteral("canvasMenu/flick");
const QString k_keyListSize = QStringLiteral("canvasMenu/listSize");
const QString k_keyDim      = QStringLiteral("canvasMenu/dimPercent");

constexpr int    k_flickDeadZone = 24;     //!< Pixels the held pointer must travel before it points at anything.
constexpr int    k_edgeMargin    = 4;      //!< Gap kept between the menu and the canvas's edge.
constexpr int    k_listBelow     = 44;     //!< From the pointer down to the list's top: under the two lowest buttons.
constexpr int    k_buttonPadY    = 4;      //!< A button's top and bottom padding at Normal size.
constexpr int    k_buttonPadX    = 10;     //!< Its left and right padding at Normal size.
constexpr int    k_centreRadius  = 7;      //!< The see-through mark at the pointer.
constexpr int    k_centreFill    = 64;     //!< Its alpha, of 255: the strip shows through it.
constexpr int    k_centreRing    = 140;    //!< Its outline's alpha.
constexpr double k_centrePen     = 1.5;    //!< Its outline's width.
constexpr double k_flickPen      = 2.0;    //!< The line from the centre to the held pointer.
constexpr double k_slotDegrees   = 45.0;   //!< Eight directions around the pointer.
constexpr int    k_directions    = 8;
constexpr int    k_south         = 4;      //!< The direction the list lies in, which has no button.
constexpr int    k_percent       = 100;
constexpr int    k_opaque        = 255;

//! Where each slot's button sits from the pointer at Normal size (scaled with the type at the others), and which of its edges is put there (−1 right, 0 middle, 1 left):
//! the left column grows leftwards, the right one rightwards, so long names never cover the pointer.
struct SlotPlace
{
    QPoint at;
    int    anchor;
};
constexpr std::array<SlotPlace, CanvasMenu::SlotCount> k_slotPlaces{{
    {{0, -105}, 0},    // North
    {{42, -68}, 1},    // NorthEast
    {{62, -28}, 1},    // East
    {{42, 12}, 1},     // SouthEast
    {{-42, 12}, -1},   // SouthWest
    {{-62, -28}, -1},  // West
    {{-42, -68}, -1},  // NorthWest
}};

//! The menu's look at each size: the type scaled (the buttons and their ring too), the rows' padding, the icon.
struct RowLook
{
    double fontScale;
    int    padding;
    int    icon;
};
RowLook rowLook(CanvasMenuSettings::ListSize size)
{
    switch (size) {
    case CanvasMenuSettings::ListSize::Normal:  return {1.0, 5, 16};
    case CanvasMenuSettings::ListSize::Compact: return {0.92, 2, 14};
    case CanvasMenuSettings::ListSize::Small:   break;
    }
    return {0.85, 1, 12};
}

constexpr int k_rowSide = 12;   //!< A row's left and right padding, and a group title's.
constexpr int k_rowGap  = 8;    //!< Between a row's icon, name and shortcut.
constexpr int k_keyGap  = 20;   //!< At least this much between the name and the shortcut.
constexpr double k_titleSmallerPt = 1.0;   //!< A group title's type, in points below the rows'.

//! One row of the list: the action's icon, its name, its shortcut on the right.
class Row : public QAbstractButton
{
public:
    Row(QAction* action, const RowLook& look, QWidget* parent)
        : QAbstractButton(parent)
        , m_action(action)
        , m_look(look)
    {
        setEnabled(action->isEnabled());
        setText(action->menu() ? action->text() + QStringLiteral("  ▸") : action->text());
        setAttribute(Qt::WA_Hover);
    }

    QAction* action() const { return m_action; }
    void     setHot(bool hot) { m_hot = hot; update(); }

    QSize sizeHint() const override
    {
        const QFontMetrics fm(font());
        const QString      keys = shortcut();
        const int          w    = k_rowSide + m_look.icon + k_rowGap + fm.horizontalAdvance(text())
                      + (keys.isEmpty() ? 0 : k_keyGap + fm.horizontalAdvance(keys)) + k_rowSide;
        return {w, std::max(fm.height(), m_look.icon) + 2 * m_look.padding};
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        QPainter   p(this);
        const bool lit = isEnabled() && (m_hot || underMouse());
        if (lit)
            p.fillRect(rect(), palette().highlight());
        const QPalette::ColorGroup group = isEnabled() ? QPalette::Active : QPalette::Disabled;
        const QColor ink = lit ? palette().color(QPalette::HighlightedText) : palette().color(group, QPalette::Text);
        const QRect  iconBox(k_rowSide, (height() - m_look.icon) / 2, m_look.icon, m_look.icon);
        QRect text = rect().adjusted(iconBox.right() + 1 + k_rowGap, 0, -k_rowSide, 0);
        p.setPen(ink);
        if (m_action->isChecked())
            p.drawText(iconBox, Qt::AlignCenter, QStringLiteral("✓"));
        else
            m_action->icon().paint(&p, iconBox, Qt::AlignCenter, isEnabled() ? QIcon::Normal : QIcon::Disabled);
        p.drawText(text, Qt::AlignVCenter | Qt::AlignLeft, this->text());
        p.setPen(lit ? ink : palette().color(group, QPalette::PlaceholderText));
        p.drawText(text, Qt::AlignVCenter | Qt::AlignRight, shortcut());
    }

private:
    QString shortcut() const { return m_action->shortcut().toString(QKeySequence::NativeText); }

    QAction* m_action;
    RowLook  m_look;
    bool     m_hot = false;
};

QString formName(CanvasMenuSettings::Form f) { return f == CanvasMenuSettings::Form::List ? QStringLiteral("list") : QStringLiteral("buttons"); }
QString sizeName(CanvasMenuSettings::ListSize s)
{
    switch (s) {
    case CanvasMenuSettings::ListSize::Normal:  return QStringLiteral("normal");
    case CanvasMenuSettings::ListSize::Compact: return QStringLiteral("compact");
    case CanvasMenuSettings::ListSize::Small:   break;
    }
    return QStringLiteral("small");
}

}  // namespace

CanvasMenuSettings CanvasMenuSettings::load()
{
    const QSettings    s;
    CanvasMenuSettings c;
    c.form  = s.value(k_keyForm).toString() == formName(Form::List) ? Form::List : Form::Buttons;
    c.flick = s.value(k_keyFlick, false).toBool();
    const QString size = s.value(k_keyListSize).toString();
    c.listSize   = size == sizeName(ListSize::Normal)  ? ListSize::Normal
                 : size == sizeName(ListSize::Compact) ? ListSize::Compact
                                                       : ListSize::Small;
    c.dimPercent = std::clamp(s.value(k_keyDim, k_defaultDim).toInt(), 0, k_maxDim);
    return c;
}

void CanvasMenuSettings::save() const
{
    QSettings s;
    s.setValue(k_keyForm, formName(form));
    s.setValue(k_keyFlick, flick);
    s.setValue(k_keyListSize, sizeName(listSize));
    s.setValue(k_keyDim, dimPercent);
}

CanvasMenu::CanvasMenu(QWidget* viewport, const CanvasMenuSettings& settings)
    : QWidget(viewport)
    , m_settings(settings)
{
    setAttribute(Qt::WA_DeleteOnClose);
    setFocusPolicy(Qt::StrongFocus);
    // A plain pointer while the menu is open, not the tool's or the object's under it. Overridden for the whole
    // application rather than set on this widget: during a flick the canvas still holds the mouse, and its
    // cursor would show.
    QGuiApplication::setOverrideCursor(Qt::ArrowCursor);
    // Buttons and the list as one floating piece, on whatever the strip shows under them.
    const double scale = rowLook(settings.listSize).fontScale;
    setStyleSheet(QStringLiteral(
        "QToolButton { background: palette(window); border: 1px solid palette(mid); border-radius: 3px;"
        "  padding: %1px %2px; }"
        "QToolButton:hover:enabled, QToolButton[hot=\"true\"] { background: palette(accent);"
        "  color: palette(highlighted-text); }"
        "#canvasMenuList { background: palette(window); border: 1px solid palette(mid); border-radius: 4px; }"
        "#canvasMenuTitle { color: palette(placeholder-text); padding: 3px %3px 0px %3px; }")
                      .arg(qRound(k_buttonPadY * scale))
                      .arg(qRound(k_buttonPadX * scale))
                      .arg(k_rowSide));
}

CanvasMenu::~CanvasMenu()
{
    QGuiApplication::restoreOverrideCursor();
}

CanvasMenu* CanvasMenu::open(QWidget* viewport, QPoint at, const std::array<QAction*, SlotCount>& buttons,
                             const QList<QAction*>& list, const CanvasMenuSettings& settings, bool flicking)
{
    auto* m       = new CanvasMenu(viewport, settings);
    m->m_centre   = at;
    m->m_pointer  = at;
    m->m_flicking = flicking;
    m->setGeometry(viewport->rect());
    m->build(buttons, list);
    m->keepInside();
    m->show();
    m->raise();
    m->setFocus(Qt::PopupFocusReason);
    return m;
}

void CanvasMenu::build(const std::array<QAction*, SlotCount>& buttons, const QList<QAction*>& list)
{
    m_actions          = buttons;
    const RowLook look = rowLook(m_settings.listSize);
    QFont         font = this->font();
    font.setPointSizeF(font.pointSizeF() * look.fontScale);
    for (int i = 0; i < SlotCount; ++i) {
        QAction* a = buttons[i];
        auto*    b = new QToolButton(this);
        b->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
        b->setFont(font);
        b->setIconSize({look.icon, look.icon});
        b->setIcon(a->icon());
        b->setText(a->menu() ? a->text() + QStringLiteral("  ▸") : a->text());
        b->setToolTip(a->toolTip() != a->text() ? a->toolTip() : QString());
        // Greyed, not absent, when it does not apply: the slot keeps its place for this kind of object.
        b->setEnabled(a->isVisible() && a->isEnabled());
        b->setCheckable(a->isCheckable());
        b->setChecked(a->isChecked());
        connect(b, &QToolButton::clicked, this, [this, a, b] { choose(a, b); });
        b->adjustSize();
        m_buttons[i] = b;
    }

    m_list = new QFrame(this);
    m_list->setObjectName(QStringLiteral("canvasMenuList"));
    m_list->setFont(font);
    auto* column = new QVBoxLayout(m_list);
    column->setContentsMargins(0, look.padding + 2, 0, look.padding + 2);
    column->setSpacing(0);
    // Separators are the groups: one is drawn only between two rows, and its text is the title of the rows after it.
    const QAction* pendingGroup = nullptr;
    for (QAction* a : list) {
        if (!a->isVisible() || std::find(buttons.cbegin(), buttons.cend(), a) != buttons.cend())
            continue;
        if (a->isSeparator()) {
            pendingGroup = a;
            continue;
        }
        if (pendingGroup) {
            if (!m_rows.isEmpty()) {
                auto* line = new QFrame(m_list);
                line->setFrameShape(QFrame::HLine);
                line->setFrameShadow(QFrame::Plain);
                line->setStyleSheet(QStringLiteral("color: palette(mid);"));
                column->addWidget(line);
            }
            if (!pendingGroup->text().isEmpty()) {
                // The application's group-title face (small capitals, from its style sheet), a size below the rows.
                auto* title = new QLabel(pendingGroup->text(), m_list);
                title->setObjectName(QStringLiteral("canvasMenuTitle"));
                title->setProperty("heading", true);
                QFont titleFont = font;
                titleFont.setPointSizeF(font.pointSizeF() - k_titleSmallerPt);
                title->setFont(titleFont);
                column->addWidget(title);
            }
            pendingGroup = nullptr;
        }
        auto* row = new Row(a, look, m_list);
        row->setFont(font);   // under a style sheet a parent's font does not reach its children
        connect(row, &QAbstractButton::clicked, this, [this, a, row] { choose(a, row); });
        column->addWidget(row);
        m_rows.append(row);
    }
    m_list->setVisible(!m_rows.isEmpty());
    m_list->adjustSize();
    place();
}

void CanvasMenu::place()
{
    const double scale = rowLook(m_settings.listSize).fontScale;
    for (int i = 0; i < SlotCount; ++i) {
        QToolButton*     b = m_buttons[i];
        const SlotPlace& p = k_slotPlaces[i];
        const int        x = p.anchor < 0 ? -b->width() : p.anchor == 0 ? -b->width() / 2 : 0;
        b->move(m_centre + p.at * scale + QPoint(x, -b->height() / 2));
    }
    m_list->move(m_centre + QPoint(-m_list->width() / 2, qRound(k_listBelow * scale)));
}

void CanvasMenu::keepInside()
{
    QRect all;
    for (QWidget* w : findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
        if (!w->isHidden())
            all |= w->geometry();
    const QRect room = rect().adjusted(k_edgeMargin, k_edgeMargin, -k_edgeMargin, -k_edgeMargin);
    // ponytail: a list taller than the canvas is cut at the bottom; a scrolling list if a selection ever offers that many.
    const int dx = all.left() < room.left() ? room.left() - all.left() : std::min(0, room.right() - all.right());
    const int dy = all.top() < room.top() ? room.top() - all.top() : std::min(0, room.bottom() - all.bottom());
    if (dx == 0 && dy == 0)
        return;
    m_centre += QPoint(dx, dy);
    place();
}

void CanvasMenu::choose(QAction* action, QWidget* from)
{
    if (QMenu* sub = action->menu()) {
        // The submenu chooses; the menu closes with it. Dismissed, the menu stays.
        connect(sub, &QMenu::triggered, this, &QWidget::close, Qt::SingleShotConnection);
        sub->popup(from->mapToGlobal(QPoint(from->width(), 0)));
        return;
    }
    // Closed first: what the action does may open a dialog, which must not sit under a dimmed canvas.
    close();
    action->trigger();
}

int CanvasMenu::slotAt(QPoint at) const
{
    const QPoint d = at - m_centre;
    if (std::hypot(d.x(), d.y()) < k_flickDeadZone)
        return -1;
    double degrees = qRadiansToDegrees(std::atan2(d.x(), -d.y()));   // 0 up, clockwise
    if (degrees < 0)
        degrees += 360.0;
    const int direction = static_cast<int>(std::lround(degrees / k_slotDegrees)) % k_directions;
    if (direction == k_south)
        return -1;
    return direction < k_south ? direction : direction - 1;
}

QWidget* CanvasMenu::rowAt(QPoint at) const
{
    if (!m_list->isVisible() || !m_list->geometry().contains(at))
        return nullptr;
    QWidget* w = m_list->childAt(m_list->mapFrom(this, at));
    return m_rows.contains(w) && w->isEnabled() ? w : nullptr;
}

void CanvasMenu::setHot(QWidget* hot)
{
    if (hot == m_hot)
        return;
    for (QWidget* w : {m_hot.data(), hot}) {
        if (!w)
            continue;
        const bool on = w == hot;
        if (auto* row = dynamic_cast<Row*>(w)) {
            row->setHot(on);
        } else {
            w->setProperty("hot", on);
            w->style()->unpolish(w);
            w->style()->polish(w);
        }
    }
    m_hot = hot;
}

void CanvasMenu::flickTo(QPoint at)
{
    if (!m_flicking)
        return;
    m_pointer = at;
    QWidget* hot = rowAt(at);
    if (!hot) {
        const int slot = slotAt(at);
        if (slot >= 0 && m_buttons[slot]->isEnabled())
            hot = m_buttons[slot];
    }
    setHot(hot);
    update();
}

void CanvasMenu::flickRelease(QPoint at)
{
    if (!m_flicking)
        return;
    flickTo(at);
    m_flicking = false;
    QWidget* hot = m_hot;
    setHot(nullptr);
    update();
    if (auto* row = dynamic_cast<Row*>(hot)) {
        choose(row->action(), row);
        return;
    }
    for (int i = 0; i < SlotCount; ++i)
        if (hot && hot == m_buttons[i]) {
            choose(m_actions[i], hot);
            return;
        }
    // Released at the centre, or pointing at nothing: the menu stays open for a click.
}

bool CanvasMenu::event(QEvent* e)
{
    // Esc is the menu's while it is open, not the window's *Stop*.
    if (e->type() == QEvent::ShortcutOverride && static_cast<QKeyEvent*>(e)->key() == Qt::Key_Escape) {
        e->accept();
        return true;
    }
    return QWidget::event(e);
}

void CanvasMenu::paintEvent(QPaintEvent*)
{
    QPainter p(this);
    QColor dim(Qt::black);
    dim.setAlpha(m_settings.dimPercent * k_opaque / k_percent);
    p.fillRect(rect(), dim);
    p.setRenderHint(QPainter::Antialiasing);
    if (m_flicking) {
        p.setBrush(Qt::NoBrush);
        p.setPen(QPen(palette().color(QPalette::Mid), 1, Qt::DashLine));
        p.drawEllipse(QPointF(m_centre), k_flickDeadZone, k_flickDeadZone);
        p.setPen(QPen(palette().color(QPalette::Highlight), k_flickPen));
        p.drawLine(m_centre, m_pointer);
    }
    QColor ring(Qt::white);
    ring.setAlpha(k_centreRing);
    QColor fill(Qt::black);
    fill.setAlpha(k_centreFill);
    p.setPen(QPen(ring, k_centrePen));
    p.setBrush(fill);
    p.drawEllipse(QPointF(m_centre), k_centreRadius, k_centreRadius);
}

void CanvasMenu::mousePressEvent(QMouseEvent* e)
{
    e->accept();   // a press beside the menu closes it, and does nothing else
    close();
}

void CanvasMenu::keyPressEvent(QKeyEvent* e)
{
    if (e->key() == Qt::Key_Escape) {
        close();
        return;
    }
    QWidget::keyPressEvent(e);
}

void CanvasMenu::wheelEvent(QWheelEvent* e)
{
    e->accept();   // the strip would scroll away from under the menu
    close();
}

}  // namespace StripEdit
