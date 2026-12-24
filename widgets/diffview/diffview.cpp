#include "diffview.hpp"
#include "barbutton.hpp"
#include "tilesize.hpp"

#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QIcon>
#include <QPushButton>
#include <QAbstractScrollArea>
#include <QStyle>
#include <QTimer>
#include <QScrollBar>
#include <QShortcut>
#include <QToolButton>
#include <QSplitter>
#include <QSplitterHandle>
#include <QVBoxLayout>

#include <algorithm>
#include <limits>
#include <utility>

namespace Diff {

namespace {

//! How far inside the view a difference's top must stand to be in view: one at its very edge is scrolled to.
constexpr int k_differenceMargin = 8;
//! The view's bottom part, as a fraction of its height, where a difference's top counts as out of view: what it
//! says would be below the edge.
constexpr double k_lowFraction = 0.25;
//! The width of the gutter of connectors between the columns.
constexpr int k_gutterWidth = 48;
//! How opaque a connector's fill is, out of 255: the columns' own colours show through.
constexpr int k_fillAlpha = 90;
//! The difference map's lanes, one per side: their width, and the room around and between them.
constexpr int k_mapLane = 16;
constexpr int k_mapGap  = 4;
//! A difference's least height on the map, so a short one in a long script still shows.
constexpr int k_mapMark = 2;
//! The part of a side in view on the map: a warm grey under the differences, and its frame a lighter one.
constexpr QColor k_mapInView(96, 82, 68);
constexpr QColor k_mapFrame(176, 150, 120);


}  // namespace

//! The splitter's handle between the columns, drawn as the gutter; it still moves the columns' border.
class View::Gutter : public QSplitterHandle
{
public:
    Gutter(const View* view, QSplitter* parent) : QSplitterHandle(Qt::Horizontal, parent), m_view(view) {}

protected:
    void paintEvent(QPaintEvent*) override { m_view->paintGutter(*this, -m_view->reachWidth(), width()); }

private:
    const View* m_view;
};

//! The gutter over the left side's empty room, beside content narrower than its viewport: the bands start where the
//! content ends. Clicks, wheels and drops go through it to the side.
class View::Reach : public QWidget
{
public:
    Reach(const View* view, QWidget* parent) : QWidget(parent), m_view(view)
    {
        setAttribute(Qt::WA_TransparentForMouseEvents);
    }

protected:
    void paintEvent(QPaintEvent*) override { m_view->paintGutter(*this, 0, width() + k_gutterWidth); }

private:
    const View* m_view;
};

/**
 * \brief The difference map, as Meld's and WinMerge's: both sides whole, a lane each, at one scale, with where they
 *        differ in the gutter's colours and the part of each in view framed. A press or a drag on a lane brings that
 *        side there; scrolled together, the other follows.
 */
class View::Map : public QWidget
{
public:
    explicit Map(View* view) : QWidget(view), m_view(view)
    {
        setFixedWidth(2 * k_mapLane + 3 * k_mapGap);
        setToolTip(View::tr("Where the sides differ, each side whole in a lane of its own, the part in view framed. "
                            "Click or drag on a lane to bring that side there."));
    }

protected:
    void paintEvent(QPaintEvent*) override
    {
        const View& v = *m_view;
        if (!v.m_right || !v.m_leftScroll || !v.m_rightScroll)
            return;
        QPainter   painter(this);
        const int  length  = height();
        const int  tallest = std::max(contentOf(v.m_leftScroll), contentOf(v.m_rightScroll));
        const auto lane    = [&](bool left, int top, int h) {
            const int y0 = toMap(top, tallest, length);
            return QRect(laneX(left), y0, k_mapLane, std::max(k_mapMark, toMap(top + h, tallest, length) - y0));
        };
        const auto inView = [&](bool left) {
            const QAbstractScrollArea* scroll = scrollOf(left);
            return lane(left, scroll->verticalScrollBar()->value(), scroll->viewport()->height());
        };
        // Scrolled together, one part in view across both lanes; else one in each.
        const QList<QRect> views = v.scrollsTogether() ? QList{inView(true).united(inView(false))}
                                                       : QList{inView(true), inView(false)};
        for (const bool left : {true, false})
            painter.fillRect(lane(left, 0, contentOf(scrollOf(left))), palette().base());
        for (const QRect& view : views)
            painter.fillRect(view, k_mapInView);
        if (v.m_links)
            for (const Link& link : v.m_links()) {
                if (link.state == Link::State::Same)
                    continue;
                QColor colour = Link::colourOf(link.state);
                colour.setAlpha(255);   // nothing under it to show through
                // A point on one side is where the text would go, not a difference there.
                if (link.spans.leftHeight > 0)
                    painter.fillRect(lane(true, link.spans.leftTop, link.spans.leftHeight), colour);
                if (link.spans.rightHeight > 0)
                    painter.fillRect(lane(false, link.spans.rightTop, link.spans.rightHeight), colour);
            }
        // Cosmetic: one device pixel, however the screen is scaled, drawn half a device pixel inside the fill's edge
        // so it lies on the fill's outermost pixels, not a pixel above and to the left of them.
        painter.setPen(QPen(k_mapFrame, 0));
        painter.setRenderHint(QPainter::Antialiasing);
        const qreal half = 0.5 / devicePixelRatioF();
        for (const QRect& view : views)
            painter.drawRect(QRectF(view).adjusted(half, half, -half, -half));
    }
    // As a scroll bar's: the part in view, pressed, is held where it was pressed and follows the pointer; pressed
    // elsewhere, it is centred there first.
    void mousePressEvent(QMouseEvent* event) override
    {
        m_left                            = event->position().x() < width() / 2;
        const QAbstractScrollArea* scroll = scrollOf(m_left);
        if (!m_view->m_right || !scroll)
            return;
        const int at  = heightAt(event->position().y());
        const int top = scroll->verticalScrollBar()->value();
        const int seen = scroll->viewport()->height();
        m_held         = at >= top && at < top + seen ? at - top : seen / 2;
        go(event->position().y());
    }
    void mouseMoveEvent(QMouseEvent* event) override
    {
        if (event->buttons() & Qt::LeftButton)
            go(event->position().y());
    }

private:
    [[nodiscard]] QAbstractScrollArea* scrollOf(bool left) const
    {
        return left ? m_view->m_leftScroll : m_view->m_rightScroll;
    }
    [[nodiscard]] static int contentOf(const QAbstractScrollArea* scroll)
    {
        return scroll->verticalScrollBar()->maximum() + scroll->viewport()->height();
    }
    [[nodiscard]] static int laneX(bool left) { return left ? k_mapGap : 2 * k_mapGap + k_mapLane; }

    //! The height on the sides at the map's @p y.
    [[nodiscard]] int heightAt(qreal y) const
    {
        const int tallest = std::max(contentOf(m_view->m_leftScroll), contentOf(m_view->m_rightScroll));
        return fromMap(int(y), tallest, height());
    }

    //! The pressed lane's side scrolled so the height held stands at the map's @p y.
    void go(qreal y)
    {
        QAbstractScrollArea* const scroll = scrollOf(m_left);
        if (!m_view->m_right || !scroll)
            return;
        scroll->verticalScrollBar()->setValue(heightAt(y) - m_held);
    }

    View* m_view;
    bool  m_left = true;   //!< The lane pressed: the left side's.
    int   m_held = 0;      //!< Where in the part in view it was pressed, as a height below its top.
};

class View::Splitter : public QSplitter
{
public:
    explicit Splitter(const View* view) : QSplitter(Qt::Horizontal), m_view(view) {}

    /**
     * Half and half, once the two sides stand in a splitter that has its width: at the next layout, when they open
     * in a dock not laid out yet. Never after: a gutter the author dragged stays where it was put.
     */
    void halve()
    {
        m_halve = true;
        halveNow();
        QTimer::singleShot(0, this, [this] { halveNow(); });
    }

protected:
    QSplitterHandle* createHandle() override { return new Gutter(m_view, this); }
    void             resizeEvent(QResizeEvent* event) override
    {
        QSplitter::resizeEvent(event);
        halveNow();
    }

private:
    void halveNow()
    {
        if (!m_halve || !isVisible() || width() <= 0 || count() != 2 || !widget(1)->isVisible())
            return;
        m_halve = false;
        setSizes({width(), width()});   // in proportion: equal
    }

    const View* m_view;
    bool        m_halve = false;
};

View::View(QWidget* left, QWidget* parent) : QWidget(parent), m_left(left)
{
    m_bar     = new QWidget;
    auto* bar = new QHBoxLayout(m_bar);
    // A toolbar's buttons: flat until the mouse is on one, an icon from :/icons/diff/, its text beside it or none.
    const auto tool = [](const QString& icon, const QString& text, Qt::ToolButtonStyle style) {
        auto* button = new QToolButton;
        button->setObjectName(QStringLiteral("diff-") + icon);
        button->setIcon(QIcon(QStringLiteral(":/icons/diff/%1.svg").arg(icon)));
        button->setText(text);
        button->setToolButtonStyle(style);
        fitBarButton(button);
        return button;
    };
    m_only = tool(QStringLiteral("only"), tr("Differences only"), Qt::ToolButtonTextBesideIcon);
    m_only->setCheckable(true);
    m_only->setToolTip(tr("Hides what both sides already say alike."));
    m_together = tool(QStringLiteral("together"), tr("Scroll together"), Qt::ToolButtonTextBesideIcon);
    m_together->setCheckable(true);
    m_together->setChecked(true);
    m_together->setToolTip(tr("The sides stand level, page by page, and scrolling one scrolls the other. Off, each side "
                              "stands as its texts make it and scrolls alone, so any page can be brought beside any "
                              "other; on again, the other side comes level with the one scrolled last."));
    // As Meld's: Alt+↑ and Alt+↓, wherever the focus is in the diff.
    const QKeySequence above(Qt::ALT | Qt::Key_Up), below(Qt::ALT | Qt::Key_Down);
    const QKeySequence back(Qt::ALT | Qt::Key_Left), across(Qt::ALT | Qt::Key_Right);
    const auto         keys = [](const QKeySequence& k) { return k.toString(QKeySequence::NativeText); };
    const QString      take = tr("%1 and %2 then press its ← and →.").arg(keys(back), keys(across));
    QToolButton* previous = tool(QStringLiteral("previous"), tr("Previous"), Qt::ToolButtonIconOnly);
    previous->setToolTip(tr("Goes to the difference above (%1). %2").arg(keys(above), take));
    QToolButton* next = tool(QStringLiteral("next"), tr("Next"), Qt::ToolButtonIconOnly);
    next->setToolTip(tr("Goes to the difference below (%1). %2").arg(keys(below), take));
    // Wherever the focus is, as Meld's: on only while a diff is open. ponytail: two diffs open at once (the strip's and
    // an import's) share the keys, and Qt runs neither; give the keys to the one last used if that gets in the way.
    const auto shortcut = [this](const QKeySequence& k, auto does) {
        auto* s = new QShortcut(k, this);
        s->setContext(Qt::ApplicationShortcut);
        s->setEnabled(false);
        connect(s, &QShortcut::activated, this, does);
        m_keys << s;
    };
    shortcut(above, [this] { goToDifference(false); });
    shortcut(below, [this] { goToDifference(true); });
    for (const bool right : {false, true})
        shortcut(right ? across : back, [this, right] {
            const Stop current = std::exchange(m_current, {});
            if (current.take)
                current.take(right);
        });
    // Their texts are the diff's (open()), saying which way everything goes.
    QToolButton* all = tool(QStringLiteral("all-left"), QString(), Qt::ToolButtonTextBesideIcon);
    m_all            = all;
    all->setToolTip(tr("Everything the right side says, into the left, as far as it can go, as one step."));
    QToolButton* allRight = tool(QStringLiteral("all-right"), QString(), Qt::ToolButtonTextBesideIcon);
    m_allRight            = allRight;
    allRight->setLayoutDirection(Qt::RightToLeft);   // its arrow after its text, pointing where everything goes
    allRight->setToolTip(tr("Everything the left side says, into the right, as far as it can go, as one step."));
    auto* apply = new QPushButton(tr("Apply"));
    apply->setObjectName(QStringLiteral("apply"));
    apply->setToolTip(tr("Keeps what was taken, as one step that Undo takes back whole."));
    auto* cancel = new QPushButton(tr("Cancel"));
    cancel->setObjectName(QStringLiteral("cancel"));
    cancel->setToolTip(tr("Puts the script back as it was before the diff opened."));
    // Three joined controls at the right end — how the sides are shown, where to go, what to take — a rule between.
    const auto rule = [] {
        auto* line = new QFrame;
        line->setFrameShape(QFrame::VLine);
        return line;
    };
    m_count = new QLabel;
    m_count->setEnabled(false);   // a remark, greyed
    bar->addStretch(1);
    bar->addWidget(joinButtons({m_together, m_only}, "row"));
    bar->addWidget(rule());
    bar->addWidget(joinButtons({previous, next}, "row"));
    bar->addWidget(m_count);
    bar->addWidget(rule());
    bar->addWidget(joinButtons({all, allRight}, "row"));
    m_ends     = new QWidget;
    auto* ends = new QHBoxLayout(m_ends);
    ends->setContentsMargins(0, 0, 0, 0);
    ends->addWidget(rule());
    ends->addWidget(apply);
    ends->addWidget(cancel);
    bar->addWidget(m_ends);
    connect(m_only, &QToolButton::toggled, this, &View::sidesChanged);
    // Laid out again by the owner: level, or each as it is. Level again, the other side comes to the one scrolled
    // last once the new heights are laid out (the scroll ranges' change, in open()).
    connect(m_together, &QToolButton::toggled, this, [this](bool on) {
        emit sidesChanged();
        if (on)   // the heights may stay as they were: no range changes
            follow(m_lastFromLeft);
    });
    connect(previous, &QToolButton::clicked, this, [this] { goToDifference(false); });
    connect(next, &QToolButton::clicked, this, [this] { goToDifference(true); });
    connect(all, &QToolButton::clicked, this, [this] { emit allRequested(false); });
    connect(allRight, &QToolButton::clicked, this, [this] { emit allRequested(true); });
    connect(apply, &QPushButton::clicked, this, &View::applyRequested);
    connect(cancel, &QPushButton::clicked, this, &View::cancelRequested);
    applyTileSize();
    m_bar->hide();

    m_sides = new Splitter(this);
    m_sides->setChildrenCollapsible(false);
    m_sides->setHandleWidth(k_gutterWidth);
    QWidget* leftColumn = column(m_left);
    m_leftColumn        = qobject_cast<QVBoxLayout*>(leftColumn->layout());
    m_sides->addWidget(leftColumn);

    m_map = new Map(this);
    m_map->hide();
    auto* body = new QHBoxLayout;
    body->addWidget(m_sides, 1);
    body->addWidget(m_map);

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_bar);
    layout->addLayout(body, 1);   // the sides take the height; the bar, one line
}

bool View::differencesOnly() const
{
    return isOpen() && m_only->isChecked();
}

bool View::scrollsTogether() const
{
    return m_together->isChecked();
}

QWidget* View::column(QWidget* side)
{
    auto* column = new QWidget;
    auto* layout = new QVBoxLayout(column);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(side, 1);
    return column;
}

void View::open(const Sides& sides, const Labels& labels)
{
    Q_ASSERT(!isOpen());
    m_right       = sides.right;
    m_leftScroll  = sides.leftScroll;
    m_rightScroll = sides.rightScroll;
    m_pairs       = sides.pairs;
    m_differences = sides.differences;
    m_links       = sides.links;
    m_leftEnd     = sides.leftEnd;
    m_reach       = new Reach(this, m_leftScroll);   // the scroll area's, not the viewport's: a scroll moves no child
    m_bar->setToolTip(labels.hint);
    m_all->setText(labels.allIn);
    m_allRight->setText(labels.allOut);
    m_rightColumn = column(m_right);
    m_sides->addWidget(m_rightColumn);
    // Half and half, once laid out, and as the view grows.
    m_sides->setStretchFactor(0, 1);
    m_sides->setStretchFactor(1, 1);
    static_cast<Splitter*>(m_sides)->halve();
    // The left side scrolls by a bar on its left, so the gutter meets both sides' content. What it shows still reads
    // left to right: only the frame is turned.
    m_leftScroll->setLayoutDirection(Qt::RightToLeft);
    m_leftScroll->viewport()->setLayoutDirection(Qt::LeftToRight);
    m_ends->setVisible(sides.ends);
    m_allRight->setVisible(sides.bothWays);
    m_all->setProperty("segment", sides.bothWays ? "first" : "only");   // alone, rounded at both ends
    m_all->style()->unpolish(m_all);
    m_all->style()->polish(m_all);
    m_bar->show();
    m_map->show();
    for (QShortcut* key : std::as_const(m_keys))
        key->setEnabled(true);
    connect(m_leftScroll->verticalScrollBar(), &QScrollBar::valueChanged, m_rightColumn, [this] { follow(true); });
    connect(m_rightScroll->verticalScrollBar(), &QScrollBar::valueChanged, m_rightColumn, [this] { follow(false); });
    // A side that scrolls or grows moves what the gutter joins.
    // Grown (levelled again, a text typed), the sides stay level from the one scrolled last.
    for (QAbstractScrollArea* scroll : {m_leftScroll.data(), m_rightScroll.data()}) {
        connect(scroll->verticalScrollBar(), &QScrollBar::valueChanged, m_rightColumn, [this] { refresh(); });
        connect(scroll->verticalScrollBar(), &QScrollBar::rangeChanged, m_rightColumn, [this] {
            follow(m_lastFromLeft);
            refresh();
        });
    }
    // Scrolled across, the left side's content ends elsewhere.
    connect(m_leftScroll->horizontalScrollBar(), &QScrollBar::valueChanged, m_rightColumn, [this] { refresh(); });
    // Only now: a resize while the diff was being laid out would have drawn a gutter not there yet.
    m_leftScroll->viewport()->installEventFilter(this);
    refresh();
}

void View::refresh()
{
    if (!m_right)
        return;
    m_sides->handle(1)->update();
    m_map->update();
    updateCount();
    if (!m_reach || !m_leftScroll)
        return;
    const QRect viewport = m_leftScroll->viewport()->geometry();
    const int   reach    = reachWidth();
    m_reach->setGeometry(viewport.right() + 1 - reach, viewport.top(), reach, viewport.height());
    m_reach->setVisible(reach > 0);
    m_reach->raise();
    m_reach->update();
}

void View::applyTileSize()
{
    const int icon = StripEdit::tilePx(k_buttonIcon);
    for (QToolButton* b : m_bar->findChildren<QToolButton*>()) {
        b->setIconSize(QSize(icon, icon));
        b->setFixedHeight(StripEdit::tilePx(k_buttonHeight));
    }
}

int View::reachWidth() const
{
    if (!m_right || !m_leftScroll || !m_leftEnd)
        return 0;
    return std::clamp(m_leftScroll->viewport()->width() - m_leftEnd(), 0, m_leftScroll->viewport()->width());
}

bool View::eventFilter(QObject* watched, QEvent* event)
{
    if (m_leftScroll && watched == m_leftScroll->viewport() && event->type() == QEvent::Resize)
        refresh();
    return QWidget::eventFilter(watched, event);
}

void View::takeBackLeft()
{
    m_leftColumn->addWidget(m_left, 1);
    m_left->show();
}

QWidget* View::close()
{
    if (!m_right)
        return nullptr;
    // The connections go with its column, their context; the side itself is the owner's, and outlives it.
    QWidget* const right = m_right;
    right->hide();
    right->setParent(nullptr);
    m_rightColumn->hide();
    m_rightColumn->deleteLater();
    m_rightColumn = nullptr;
    m_right       = nullptr;
    m_pairs       = {};
    m_differences = {};
    m_links       = {};
    m_leftEnd     = {};
    m_current     = {};
    m_currentAt   = -1;
    for (QShortcut* key : std::as_const(m_keys))
        key->setEnabled(false);
    delete m_reach;
    m_reach = nullptr;
    if (m_leftScroll)
        m_leftScroll->viewport()->removeEventFilter(this);
    if (m_leftScroll) {
        m_leftScroll->unsetLayoutDirection();
        m_leftScroll->viewport()->unsetLayoutDirection();
    }
    m_bar->hide();
    m_map->hide();
    const QSignalBlocker quiet(m_only);   // the next diff starts with everything shown; nobody to tell now
    m_only->setChecked(false);
    const QSignalBlocker still(m_together);   // and scrolled together
    m_together->setChecked(true);
    return right;
}

void View::follow(bool fromLeft, bool always)
{
    if (m_following || !m_right || !m_leftScroll || !m_rightScroll || !m_pairs)
        return;
    m_lastFromLeft = fromLeft;   // a side the author scrolled, not one that followed
    if (!always && !m_together->isChecked())
        return;
    m_following                = true;
    QScrollBar* const    from  = (fromLeft ? m_leftScroll : m_rightScroll)->verticalScrollBar();
    QScrollBar* const    other = (fromLeft ? m_rightScroll : m_leftScroll)->verticalScrollBar();
    other->setValue(levelWith(anchorsOf(m_pairs()), from->value(), fromLeft));
    m_following = false;
}

void View::paintGutter(QWidget& target, qreal from, qreal to) const
{
    if (!m_right || !m_leftScroll || !m_rightScroll || !m_pairs)
        return;
    QPainter painter(&target);
    painter.setRenderHint(QPainter::Antialiasing);
    // Each side's heights are of its content, which scrolls; drawn only where both sides are seen.
    const auto topOf = [&target](const QWidget* w) { return target.mapFromGlobal(w->mapToGlobal(QPoint())).y(); };
    const int  leftAt  = topOf(m_leftScroll->viewport()) - m_leftScroll->verticalScrollBar()->value();
    const int  rightAt = topOf(m_rightScroll->viewport()) - m_rightScroll->verticalScrollBar()->value();
    const int  top     = std::max(topOf(m_leftScroll->viewport()), topOf(m_rightScroll->viewport()));
    const int  bottom  = std::min(topOf(m_leftScroll->viewport()) + m_leftScroll->viewport()->height(),
                                  topOf(m_rightScroll->viewport()) + m_rightScroll->viewport()->height());
    painter.setClipRect(0, top, target.width(), bottom - top);

    const auto join = [&](const PagePair& p, const QColor& fill) {
        const qreal l0 = leftAt + p.leftTop, l1 = l0 + p.leftHeight;
        const qreal r0 = rightAt + p.rightTop, r1 = r0 + p.rightHeight;
        const qreal mid = (from + to) / 2;   // where each curve turns, as Meld's
        QPainterPath path(QPointF(from, l0));
        path.cubicTo(mid, l0, mid, r0, to, r0);
        path.lineTo(to, r1);
        path.cubicTo(mid, r1, mid, l1, from, l1);
        path.closeSubpath();
        painter.setPen(fill.darker());
        painter.setBrush(fill);
        painter.drawPath(path);
    };
    for (const PagePair& p : m_pairs())
        join(p, Link::colourOf(Link::State::Same).lighter());
    if (m_links)
        for (const Link& link : m_links())
            join(link.spans, Link::colourOf(link.state));
}

void View::goToDifference(bool forward)
{
    if (!m_right || !m_leftScroll || !m_pairs || !m_differences)
        return;
    QScrollBar* const   bar         = m_leftScroll->verticalScrollBar();
    const QList<Stop>   differences = m_differences();
    const QList<Anchor> anchors     = anchorsOf(m_pairs());
    const int           height      = m_leftScroll->viewport()->height();
    const int           top         = bar->value();
    const auto          seen        = [&](int y) { return inView(y, top, height, k_differenceMargin, k_lowFraction); };
    // From the difference gone to, as Meld goes from its cursor; none yet: the first, or (going up) the last.
    const int from = m_currentAt >= 0 ? m_currentAt
                     : forward        ? std::numeric_limits<int>::min()
                                      : std::numeric_limits<int>::max();
    const int stop = nextStop(stopsOnLeft(anchors, differences), from, forward);
    if (stop < 0)
        return;
    m_currentAt = stop;
    if (!seen(stop)) {   // one in view is only picked: the sides stay still
        bar->setValue(stop - height / 2);
        follow(true, true);   // the right side comes to it too, scrolled together or not
    }
    const Stop* reached = stopAt(anchors, differences, stop);
    m_current           = reached ? *reached : Stop{};
    if (m_current.reached)
        m_current.reached();
    updateCount();
}

void View::updateCount()
{
    if (!m_right || !m_pairs || !m_differences)
        return;
    const QList<int> stops = stopsOnLeft(anchorsOf(m_pairs()), m_differences());
    const int        at    = stops.indexOf(m_currentAt);
    m_count->setText(tr("%1 / %2").arg(at >= 0 ? QString::number(at + 1) : QStringLiteral("–")).arg(stops.size()));
}

QColor View::Link::colourOf(State state)
{
    // Page pairs grey, texts in step grey too, the rest as Meld colours them.
    switch (state) {
    case State::Same: return QColor(128, 128, 128, k_fillAlpha);
    case State::Differs: return QColor(70, 130, 220, k_fillAlpha);
    case State::Moved: return QColor(230, 150, 40, k_fillAlpha);
    case State::Alone: return QColor(80, 180, 80, k_fillAlpha);
    case State::Offered: return QColor(210, 70, 70, k_fillAlpha);
    }
    return {};
}

}  // namespace Diff
