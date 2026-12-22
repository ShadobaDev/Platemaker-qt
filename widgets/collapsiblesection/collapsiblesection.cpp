#include "collapsiblesection.hpp"
#include "placename.hpp"

#include <QSignalBlocker>
#include <QToolButton>
#include <QVBoxLayout>

CollapsibleSection::CollapsibleSection(const QString& title, QWidget* parent)
    : QWidget(parent)
{
    m_lay = new QVBoxLayout(this);
    m_lay->setContentsMargins(0, 0, 0, 0);
    m_lay->setSpacing(2);

    m_header = new QToolButton(this);
    m_header->setObjectName(QStringLiteral("header"));
    m_header->setText(title);
    setAccessibleName(title);
    goesSomewhere(m_header);
    m_header->setCheckable(true);
    m_header->setChecked(false);
    m_header->setAutoRaise(true);                       // a header, not a button to press
    m_header->setArrowType(Qt::RightArrow);
    m_header->setToolButtonStyle(Qt::ToolButtonTextBesideIcon);
    m_header->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    m_lay->addWidget(m_header);

    connect(m_header, &QToolButton::toggled, this, [this](bool on) {
        showState();
        emit expandedChanged(on);
    });
}

void CollapsibleSection::setContent(QWidget* content)
{
    if (m_content) {
        m_lay->removeWidget(m_content);
        m_content->setParent(nullptr);
    }
    m_content = content;
    if (!m_content)
        return;

    m_content->setParent(this);
    auto* row = new QHBoxLayout;
    row->setContentsMargins(k_contentIndent, 0, 0, 0);
    row->addWidget(m_content);
    m_lay->addLayout(row);
    showState();
}

void CollapsibleSection::showState()
{
    const bool open = m_header->isChecked();
    m_header->setArrowType(open ? Qt::DownArrow : Qt::RightArrow);
    if (m_content)
        m_content->setVisible(open);
}

void CollapsibleSection::setPinnedOpen(bool pinned)
{
    if (pinned == m_pinned)
        return;
    m_pinned = pinned;
    if (pinned)
        m_chosen = m_header->isChecked();
    {
        // Shown as expanded, not chosen: nothing hears it, so nothing remembers it.
        const QSignalBlocker block(m_header);
        m_header->setChecked(pinned || m_chosen);
    }
    m_header->setAttribute(Qt::WA_TransparentForMouseEvents, pinned);
    showState();
}

void CollapsibleSection::setTitle(const QString& title)
{
    m_header->setText(title);
}

bool CollapsibleSection::isExpanded() const
{
    return m_pinned ? m_chosen : m_header->isChecked();
}

void CollapsibleSection::setExpanded(bool expanded)
{
    if (m_pinned) {
        m_chosen = expanded;   // shown when the pin goes
        return;
    }
    m_header->setChecked(expanded);   // the toggled() handler does the rest
}
