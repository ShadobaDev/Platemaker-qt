#include "toolrail/toolrail.hpp"

#include "flowlayout.hpp"
#include "toolrail/colourpair.hpp"

#include <QAbstractButton>
#include <QButtonGroup>
#include <QEvent>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QToolButton>
#include <QVBoxLayout>

namespace StripEdit {

namespace {

constexpr int k_tilePx      = 40;   //!< A tile, square.
constexpr int k_iconPx      = 26;   //!< Its glyph.
constexpr int k_flowMargin  = 6;    //!< Round the tiles.
constexpr int k_flowSpacing = 4;    //!< Between two tiles, across and down.

//! A flow of tiles in @p parent: it wraps to fit.
QWidget* tileFlow(QWidget* parent)
{
    auto* tiles = new QWidget(parent);
    new FlowLayout(tiles, k_flowMargin, k_flowSpacing, k_flowSpacing);
    return tiles;
}

}  // namespace

ToolRail::ToolRail(QWidget* host, QWidget* specialized)
    : QObject(host)
{
    auto* railRows = new QVBoxLayout(host);
    railRows->setContentsMargins(0, 0, 0, 0);
    railRows->setSpacing(0);
    m_tiles = tileFlow(host);
    railRows->addWidget(m_tiles);
    m_tiles->installEventFilter(this);   // see eventFilter: the tiles keep their own minimum

    auto* specialRows = new QVBoxLayout(specialized);
    specialRows->setContentsMargins(0, 0, 0, 0);
    specialRows->setSpacing(0);
    m_special = tileFlow(specialized);
    specialRows->addWidget(m_special);
    m_special->installEventFilter(this);
    m_hint = new QLabel(tr("Select a mask to paint it."), specialized);
    m_hint->setWordWrap(true);
    m_hint->setMinimumHeight(k_tilePx);   // as tall as the row of tiles it stands for: nothing under it moves
    m_hint->setContentsMargins(6, 0, 6, 0);
    m_hint->setEnabled(false);            // a remark, greyed
    specialRows->addWidget(m_hint);
    specialRows->addStretch(1);

    m_group = new QButtonGroup(this);
    m_group->setExclusive(true);

    // A button per row, in the table's order, its id that row's index; on the rail of its set.
    for (int i = 0; i < tools().size(); ++i) {
        const Tool& t     = tools().at(i);
        QWidget*    tiles = t.set == ToolSet::Common ? m_tiles : m_special;
        auto*       b     = new QToolButton(tiles);
        if (!t.icon.isEmpty())
            b->setIcon(QIcon(t.icon));
        b->setIconSize(QSize(k_iconPx, k_iconPx));
        b->setToolTip(toolTooltip(t));   // the name, and the same sentence TOOL OPTIONS shows
        b->setCheckable(true);
        b->setAutoRaise(true);
        b->setToolButtonStyle(Qt::ToolButtonIconOnly);
        b->setFixedSize(k_tilePx, k_tilePx);   // square tile
        tiles->layout()->addWidget(b);
        m_group->addButton(b, i);
    }
    connect(m_group, &QButtonGroup::idClicked, this, [this](int id) { emit toolPicked(tools().at(id).id); });
    showSet(std::nullopt);

    // The colour pair is **furniture**, not a tool: it sits under the tiles and stays there whichever
    // tool is active, because the tools that use it — the eyedropper fills it, an applicator spends
    // it — hold a reference to it rather than a colour of their own.
    m_colours       = new ColourPair(host);
    auto* colourRow = new QHBoxLayout;
    colourRow->setContentsMargins(6, 2, 6, 6);
    colourRow->addWidget(m_colours);
    colourRow->addStretch(1);       // left, where the tiles start
    railRows->addLayout(colourRow);
    railRows->addStretch(1);        // both rows hug the top; the rest of the rail is empty space
}

int ToolRail::heightOfRows(qreal rows)
{
    return k_flowMargin + qRound(rows * (k_tilePx + k_flowSpacing));
}

void ToolRail::setCurrent(const QString& id)
{
    if (QAbstractButton* b = m_group->button(toolIndex(id)))
        b->setChecked(true);
}

void ToolRail::showSet(std::optional<ToolSet> set)
{
    bool any = false;
    for (int i = 0; i < tools().size(); ++i) {
        const ToolSet s = tools().at(i).set;
        if (s == ToolSet::Common)
            continue;
        const bool shown = set && s == *set;
        m_group->button(i)->setVisible(shown);
        any = any || shown;
    }
    m_special->setVisible(any);
    m_hint->setVisible(!any);
}

bool ToolRail::eventFilter(QObject* watched, QEvent* event)
{
    // **The tools are always all visible.** A flow layout's minimum is one tile, so a splitter was free
    // to shorten the rail until the last row of tools was simply not drawn — and a tool you cannot see
    // is a tool you do not know you have. A rail's minimum height is therefore whatever its own
    // wrapping needs at its current width, recomputed whenever that width changes.
    auto* tiles = qobject_cast<QWidget*>(watched);
    if ((watched == m_tiles || watched == m_special) && event->type() == QEvent::Resize) {
        if (QLayout* flow = tiles->layout()) {
            const int needed = flow->heightForWidth(tiles->width());
            if (needed > 0 && needed != tiles->minimumHeight())
                tiles->setMinimumHeight(needed);
        }
    }
    return QObject::eventFilter(watched, event);
}

}  // namespace StripEdit
