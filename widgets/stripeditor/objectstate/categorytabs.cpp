#include "objectstate/categorytabs.hpp"

#include "collapsiblesection.hpp"

#include <QEvent>
#include <QSettings>
#include <QSignalBlocker>
#include <QStringList>
#include <QTabBar>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

namespace StripEdit {

namespace {
//! Fewer present categories than this show no tab row: one tab is a title, not a choice.
constexpr int k_minTabs = 2;
}  // namespace

CategoryTabs::CategoryTabs(QString settingsKey, QWidget* parent)
    : QWidget(parent)
    , m_settingsKey(std::move(settingsKey))
{
    m_lay = new QVBoxLayout(this);
    m_lay->setContentsMargins(0, 0, 0, 0);
    m_bar = new QTabBar(this);
    m_bar->setObjectName(QStringLiteral("categoryTabs"));   // dressed as the window's tabs (style.qss)
    m_bar->setExpanding(false);
    m_bar->hide();
    m_lay->addWidget(m_bar);

    // Only a pick is remembered: refresh() changes the current tab under a signal blocker.
    connect(m_bar, &QTabBar::currentChanged, this, [this](int category) {
        QSettings().setValue(memoryKey(), category);
        refresh();
    });
}

int CategoryTabs::addCategory(const QString& title)
{
    auto* page = new QWidget(this);
    auto* lay  = new QVBoxLayout(page);
    lay->setContentsMargins(0, 0, 0, 0);
    m_lay->addWidget(page);
    m_pages.append(page);
    m_parts.append(QList<QWidget*>());
    return m_bar->addTab(title);
}

void CategoryTabs::addPart(int category, QWidget* part)
{
    m_pages[category]->layout()->addWidget(part);
    m_parts[category].append(part);
    part->installEventFilter(this);
    refresh();
}

bool CategoryTabs::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::ShowToParent || event->type() == QEvent::HideToParent)
        refresh();
    return QWidget::eventFilter(watched, event);
}

QString CategoryTabs::memoryKey() const
{
    QStringList set;
    for (int category : m_present)
        set << QString::number(category);
    return m_settingsKey + set.join(QLatin1Char('-'));
}

void CategoryTabs::refresh()
{
    m_present.clear();
    for (int c = 0; c < m_parts.size(); ++c)
        if (std::any_of(m_parts[c].cbegin(), m_parts[c].cend(), [](const QWidget* p) { return !p->isHidden(); }))
            m_present.append(c);

    const bool tabs = m_present.size() >= k_minTabs;
    int        open = -1;
    if (tabs) {
        const int remembered = QSettings().value(memoryKey(), -1).toInt();
        open = m_present.contains(remembered)   ? remembered
             : m_present.contains(m_preferred)  ? m_preferred
                                                : m_present.first();
        const QSignalBlocker block(m_bar);
        // Only a tab that changes is told: told what it already is, Qt drops the new layout the tab before it
        // asked for (QTabBar::setTabVisible() of 6.12), and that tab stays without a width.
        for (int c = 0; c < m_pages.size(); ++c)
            if (m_bar->isTabVisible(c) != m_present.contains(c))
                m_bar->setTabVisible(c, m_present.contains(c));
        m_bar->setCurrentIndex(open);
    }
    m_bar->setVisible(tabs);
    for (int c = 0; c < m_pages.size(); ++c)
        m_pages[c]->setVisible(tabs ? c == open : m_present.contains(c));

    // A section alone on the page shown is pinned open: there is nothing beside it to fold it away for.
    QList<QWidget*> shown;
    for (int c = 0; c < m_pages.size(); ++c)
        if (!m_pages[c]->isHidden())
            for (QWidget* p : std::as_const(m_parts[c]))
                if (!p->isHidden())
                    shown.append(p);
    for (const QList<QWidget*>& parts : std::as_const(m_parts))
        for (QWidget* p : parts)
            if (auto* section = qobject_cast<CollapsibleSection*>(p))
                section->setPinnedOpen(shown.size() == 1 && shown.first() == p);
}

}  // namespace StripEdit
