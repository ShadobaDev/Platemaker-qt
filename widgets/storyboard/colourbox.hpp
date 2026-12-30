/**
 * \file widgets/storyboard/colourbox.hpp
 * \brief A colour as a row of a form: its swatch, and a tick when there may be none.
 */
#pragma once

#include "properties/propertygroupeditor.hpp"   // paintColourSwatch()

#include <QCheckBox>
#include <QColor>
#include <QColorDialog>
#include <QHBoxLayout>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QString>
#include <QWidget>

#include <functional>

/**
 * \brief Shows a colour and says the one the author picks instead.
 *
 * Its button is named @p name, its tick `<name>On`.
 */
class ColourBox : public QWidget
{
public:
    /**
     * \param what    What it is the colour of: the title of the dialog it is picked in.
     * \param tick    What the tick says; empty: there is always a colour.
     * \param first   The colour a tick begins with.
     * \param changed Told the colour picked, or none once unticked.
     */
    ColourBox(const QString& name, const QString& what, const QString& tip, const QString& tick, const QColor& first,
              std::function<void(const QColor&)> changed)
        : m_colour(first), m_swatch(new QPushButton), m_changed(std::move(changed))
    {
        auto* row = new QHBoxLayout(this);
        row->setContentsMargins(0, 0, 0, 0);
        if (!tick.isEmpty()) {
            m_tick = new QCheckBox(tick);
            m_tick->setObjectName(name + QStringLiteral("On"));
            m_tick->setToolTip(tip);
            row->addWidget(m_tick);
            connect(m_tick, &QCheckBox::toggled, this, [this](bool on) {
                m_swatch->setEnabled(on);
                m_changed(on ? m_colour : QColor());
            });
        }
        m_swatch->setObjectName(name);
        m_tip = tip;
        row->addWidget(m_swatch, 1);
        connect(m_swatch, &QPushButton::clicked, this, [this, what] {
            const QPointer<ColourBox> here(this);   // the form may be made anew while the dialog is open
            const QColor              picked = QColorDialog::getColor(m_colour, window(), what);
            if (here && picked.isValid() && picked != m_colour)
                m_changed(picked);
        });
        setColour(first);
    }

    void setColour(const QColor& colour)   //!< Shows it; says nothing.
    {
        if (colour.isValid())
            m_colour = colour;   // unticked, it keeps the one it had
        if (m_tick) {
            const QSignalBlocker quiet(m_tick);
            m_tick->setChecked(colour.isValid());
            m_swatch->setEnabled(colour.isValid());
        }
        StripEdit::paintColourSwatch(m_swatch, m_colour);
        m_swatch->setToolTip(m_tip + u'\n' + m_colour.name());
    }

private:
    QColor                             m_colour;
    QString                            m_tip;
    QCheckBox*                         m_tick = nullptr;
    QPushButton*                       m_swatch;
    std::function<void(const QColor&)> m_changed;
};
