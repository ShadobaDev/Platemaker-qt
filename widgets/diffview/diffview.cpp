#include "diffview.hpp"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSplitter>
#include <QVBoxLayout>

namespace Diff {

namespace {

//! How far below the top of a side a difference stands once *Next* or *Previous* has gone to it.
constexpr int k_differenceMargin = 8;

}  // namespace

View::View(QWidget* left, QWidget* parent) : QWidget(parent), m_left(left)
{
    m_bar     = new QWidget;
    auto* bar = new QHBoxLayout(m_bar);
    m_hint    = new QLabel;
    m_hint->setWordWrap(true);
    m_only = new QCheckBox(tr("Differences only"));
    m_only->setToolTip(tr("Hides what both sides already say alike."));
    auto* previous = new QPushButton(tr("Previous"));
    previous->setToolTip(tr("Goes to the difference above."));
    auto* next = new QPushButton(tr("Next"));
    next->setToolTip(tr("Goes to the difference below."));
    auto* all = new QPushButton(tr("All ←"));
    all->setToolTip(tr("Takes everything the right side says, as far as its order allows, as one step."));
    auto* apply = new QPushButton(tr("Apply"));
    apply->setToolTip(tr("Keeps what was taken, as one step that Undo takes back whole."));
    auto* cancel = new QPushButton(tr("Cancel"));
    cancel->setToolTip(tr("Puts the script back as it was before the diff opened."));
    bar->addWidget(m_hint, 1);
    for (QWidget* w : {static_cast<QWidget*>(m_only), static_cast<QWidget*>(previous), static_cast<QWidget*>(next),
                       static_cast<QWidget*>(all), static_cast<QWidget*>(apply), static_cast<QWidget*>(cancel)})
        bar->addWidget(w);
    connect(m_only, &QCheckBox::toggled, this, &View::differencesOnlyChanged);
    connect(previous, &QPushButton::clicked, this, [this] { goToDifference(false); });
    connect(next, &QPushButton::clicked, this, [this] { goToDifference(true); });
    connect(all, &QPushButton::clicked, this, &View::allTakenRequested);
    connect(apply, &QPushButton::clicked, this, &View::applyRequested);
    connect(cancel, &QPushButton::clicked, this, &View::cancelRequested);
    m_bar->hide();

    m_leftTitle = new QLabel;
    m_leftTitle->hide();
    m_sides = new QSplitter(Qt::Horizontal);
    m_sides->setChildrenCollapsible(false);
    m_sides->addWidget(column(m_leftTitle, m_left));

    auto* layout = new QVBoxLayout(this);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(m_bar);
    layout->addWidget(m_sides, 1);   // the sides take the height; the bar, one line
}

bool View::differencesOnly() const
{
    return isOpen() && m_only->isChecked();
}

QWidget* View::column(QLabel* title, QWidget* side)
{
    QFont bold = title->font();
    bold.setBold(true);
    title->setFont(bold);
    auto* column = new QWidget;
    auto* layout = new QVBoxLayout(column);
    layout->setContentsMargins(0, 0, 0, 0);
    layout->addWidget(title);
    layout->addWidget(side, 1);
    return column;
}

void View::open(const Sides& sides, const Titles& titles)
{
    close();
    m_right       = sides.right;
    m_leftScroll  = sides.leftScroll;
    m_rightScroll = sides.rightScroll;
    m_pairs       = sides.pairs;
    m_differences = sides.differences;
    m_hint->setText(titles.hint);
    m_leftTitle->setText(titles.left);
    m_leftTitle->show();
    m_rightColumn = column(new QLabel(titles.right), m_right);
    m_sides->addWidget(m_rightColumn);
    m_sides->setSizes({1, 1});   // half and half
    m_bar->show();
    connect(m_leftScroll->verticalScrollBar(), &QScrollBar::valueChanged, m_right, [this] { follow(true); });
    connect(m_rightScroll->verticalScrollBar(), &QScrollBar::valueChanged, m_right, [this] { follow(false); });
}

void View::close()
{
    if (!m_right)
        return;
    // Its connections go with it: each was made in its context.
    m_rightColumn->hide();
    m_rightColumn->deleteLater();
    m_rightColumn = nullptr;
    m_right       = nullptr;
    m_pairs       = {};
    m_differences = {};
    m_leftTitle->hide();
    m_bar->hide();
    const QSignalBlocker quiet(m_only);   // the next diff starts with everything shown; nobody to tell now
    m_only->setChecked(false);
}

void View::follow(bool fromLeft)
{
    if (m_following || !m_right || !m_leftScroll || !m_rightScroll || !m_pairs)
        return;
    m_following                = true;
    QScrollBar* const    from  = (fromLeft ? m_leftScroll : m_rightScroll)->verticalScrollBar();
    QScrollBar* const    other = (fromLeft ? m_rightScroll : m_leftScroll)->verticalScrollBar();
    other->setValue(levelWith(anchorsOf(m_pairs()), from->value(), fromLeft));
    m_following = false;
}

void View::goToDifference(bool forward)
{
    if (!m_right || !m_leftScroll || !m_pairs || !m_differences)
        return;
    QScrollBar* const bar  = m_leftScroll->verticalScrollBar();
    const int         stop = nextStop(stopsOnLeft(anchorsOf(m_pairs()), m_differences()),
                                      bar->value() + k_differenceMargin, forward);
    if (stop >= 0)
        bar->setValue(stop - k_differenceMargin);   // the right side follows
}

}  // namespace Diff
