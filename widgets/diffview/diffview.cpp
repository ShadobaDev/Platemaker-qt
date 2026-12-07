#include "diffview.hpp"

#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QSplitter>
#include <QVBoxLayout>

namespace Diff {

View::View(QWidget* left, QWidget* parent) : QWidget(parent), m_left(left)
{
    m_bar       = new QWidget;
    auto* bar   = new QHBoxLayout(m_bar);
    m_hint      = new QLabel;
    auto* apply = new QPushButton(tr("Apply"));
    apply->setToolTip(tr("Keeps what was taken, as one step that Undo takes back whole."));
    auto* cancel = new QPushButton(tr("Cancel"));
    cancel->setToolTip(tr("Puts the script back as it was before the diff opened."));
    bar->addWidget(m_hint);
    bar->addStretch();
    bar->addWidget(apply);
    bar->addWidget(cancel);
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

void View::open(QWidget* right, const Titles& titles, QScrollArea* leftScroll, QScrollArea* rightScroll,
                std::function<QList<PagePair>()> pairs)
{
    close();
    m_right       = right;
    m_leftScroll  = leftScroll;
    m_rightScroll = rightScroll;
    m_pairs       = std::move(pairs);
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
    m_leftTitle->hide();
    m_bar->hide();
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

}  // namespace Diff
