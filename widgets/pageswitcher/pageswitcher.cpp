#include "pageswitcher.hpp"
#include "placename.hpp"

#include <QButtonGroup>
#include <QHBoxLayout>
#include <QLabel>
#include <QTabWidget>
#include <QToolButton>

PageSwitcher::PageSwitcher(QWidget* parent)
    : QWidget(parent)
    , m_row(new QHBoxLayout(this))
    , m_caption(new QLabel(this))
    , m_segments(new QHBoxLayout)
    , m_group(new QButtonGroup(this))
{
    m_row->setContentsMargins(0, 0, 0, 0);
    m_row->addWidget(m_caption);
    m_segments->setContentsMargins(0, 0, 0, 0);
    m_segments->setSpacing(0);   // one control: the segments touch, their shared borders drawn once (style.qss)
    m_row->addLayout(m_segments);
    connect(m_group, &QButtonGroup::idClicked, this, [this](int at) {
        if (at >= 0 && at < m_list.size() && m_list[at].show)
            m_list[at].show();
        checkFront();   // a page that would not open leaves the one in front checked
    });
    hide();
}

void PageSwitcher::setEndMargin(int px)
{
    m_row->setContentsMargins(0, 0, px, 0);
}

void PageSwitcher::bind(QTabWidget* tabs, const QString& caption, const QList<Page>& list)
{
    // Hidden while it changes and shown after: the menu bar lays out its corner widget when that is shown or hidden,
    // not when it grows.
    hide();
    disconnect(m_follow);
    for (QAbstractButton* b : m_group->buttons()) {
        m_group->removeButton(b);
        delete b;
    }
    m_tabs = tabs;
    m_list = list;
    if (!tabs)
        return;
    m_caption->setText(caption);
    m_follow = connect(tabs, &QTabWidget::currentChanged, this, &PageSwitcher::checkFront);
    for (qsizetype at = 0; at < m_list.size(); ++at) {
        auto* b = new QToolButton(this);
        b->setObjectName(QStringLiteral("page%1").arg(at));
        goesSomewhere(b);
        b->setText(m_list[at].title);
        b->setCheckable(true);
        // Where it sits in the control, for the rounded ends (style.qss).
        b->setProperty("segment", m_list.size() == 1         ? "only"
                                  : at == 0                  ? "first"
                                  : at == m_list.size() - 1  ? "last"
                                                             : "middle");
        m_group->addButton(b, int(at));
        m_segments->addWidget(b);
    }
    checkFront();
    show();
}

void PageSwitcher::checkFront()
{
    const QWidget* front = m_tabs ? m_tabs->currentWidget() : nullptr;
    m_group->setExclusive(false);   // so that none may be checked
    for (qsizetype at = 0; at < m_list.size(); ++at)
        if (QAbstractButton* b = m_group->button(int(at)))
            b->setChecked(front && m_list[at].widget == front);
    m_group->setExclusive(true);
}
