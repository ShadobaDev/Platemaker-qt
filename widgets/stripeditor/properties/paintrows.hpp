#ifndef STRIPEDIT_PAINTROWS_HPP
#define STRIPEDIT_PAINTROWS_HPP

#include "properties/faderows.hpp"
#include "properties/fieldrows.hpp"
#include "properties/propertygroupeditor.hpp"   // showCombo(), paintColourSwatch(), paintMixedSwatch()
#include "names.hpp"                            // patternTitle()

#include <QCheckBox>
#include <QColorDialog>
#include <QComboBox>
#include <QCoreApplication>
#include <QFormLayout>
#include <QPushButton>
#include <QSignalBlocker>

#include <functional>
#include <optional>

namespace StripEdit {

namespace PaintRowsDetail {

//! The context the rows' strings are translated in.
constexpr char k_trContext[] = "StripEdit::PaintRows";

#define PM_TR(s) QT_TRANSLATE_NOOP("StripEdit::PaintRows", s)
//! A pattern's numbers, in strip pixels and degrees.
inline const Fields::RowSpec k_patternRows[] = {
    {"cellSpacing", PM_TR("Spacing:"), 1,   100, " px", PM_TR("From one dot, or line, to the next."), 1},
    {"cellSize",    PM_TR("Size:"),    0,   100, " px", PM_TR("A dot's width, or a line's. Past the spacing they merge into a solid tone."), 1},
    {"cellAngle",   PM_TR("Angle:"),   -90, 90,  "°",   PM_TR("How far the grid is turned, clockwise.")},
};
#undef PM_TR

}  // namespace PaintRowsDetail

/**
 * \brief The rows that edit one Paint a group holds: its colour, its pattern, the pattern's
 *        colour and its numbers. The same rows in the Fill, the Line and the Effects sections.
 *
 * The panel contract as FieldRows keeps it: *Mixed* while a bound selection disagrees, and *touched*
 * once the artist moves a control, so applyEdited() writes only that. The numbers are a FieldRows over the
 * Paint's own field list (its `cell…` fields). **Which rows a place offers is its group's field list**: a
 * part the group does not list (Paint::fieldsAs() with a null key) is not used there and has no row — a
 * shadow's pattern has no colour of its own. A fill's fade is set by its cross on the strip, in shape
 * editing (Geometry::fadeHandles()); here it has its FadeRows, its shape and the check box that turns it over. Header-only, a
 * template over the group; it holds no QObject and connects through the owning panel, and must not move
 * once built.
 */
template <class Group>
class PaintRows
{
public:
    //! Names the rows' controls as those of @p part of the panel (rowName()).
    void nameRows(const QString& part)
    {
        m_colour->setObjectName(rowName(part, QStringLiteral("colour")));
        m_kind->setObjectName(rowName(part, QStringLiteral("pattern")));
        m_second->setObjectName(rowName(part, QStringLiteral("patternColour")));
        m_rows.nameRows(part);
        if (m_fade)
            m_fade->nameRows(part);
    }

    /**
     * \param paint       Which Paint of the group these rows edit.
     * \param colourTitle The colour row's label, already translated ("Colour", "Shadow colour").
     * \param values      The panel's own copy of the group, written on every edit.
     * \param edited      Called after an edit is in @p values: the panel emits changed() there.
     * \param committed   Called after a discrete choice (a colour picked): the panel emits committed().
     */
    void build(QWidget* owner, QFormLayout* form, Paint Group::* paint, const QString& colourTitle, Group& values,
               const bool& populating, std::function<void()> edited, std::function<void()> committed)
    {
        using namespace PaintRowsDetail;
        m_form     = form;
        m_paint    = paint;
        m_grounded = uses(&Paint::second);
        const bool grounded = m_grounded;
        m_shown = &(values.*paint);
        Paint& p = values.*paint;

        m_colour = new QPushButton(QCoreApplication::translate(k_trContext, "Colour"), owner);
        m_colour->setObjectName(QStringLiteral("colour"));
        m_colour->setToolTip(grounded ? QCoreApplication::translate(k_trContext, "The colour; under a pattern, its ground.")
                                      : QCoreApplication::translate(k_trContext, "The colour, or a pattern's marks."));
        form->addRow(colourTitle, m_colour);
        m_kind = new QComboBox(owner);
        m_kind->setObjectName(QStringLiteral("kind"));
        for (int i = 0; i <= int(Paint::k_lastKind); ++i)
            m_kind->addItem(patternTitle(static_cast<Paint::Kind>(i)), i);
        m_kind->setToolTip(grounded ? QCoreApplication::translate(k_trContext,
                                          "The colour alone, or a halftone of a second colour over it: dots, lines or a grid.")
                                    : QCoreApplication::translate(k_trContext,
                                          "The colour alone, or a halftone of it: dots, lines or a grid, on nothing."));
        form->addRow(QCoreApplication::translate(k_trContext, "Pattern"), m_kind);
        m_second = new QPushButton(QCoreApplication::translate(k_trContext, "Pattern colour"), owner);
        m_second->setObjectName(QStringLiteral("second"));
        m_second->setToolTip(QCoreApplication::translate(k_trContext, "The pattern's own colour, over the ground."));
        form->addRow(QCoreApplication::translate(k_trContext, "Pattern colour"), m_second);
        m_rows.build(owner, form, "cell", k_patternRows, k_trContext, p, populating, edited);
        if (uses(&Paint::fadeRound) && uses(&Paint::fadeReversed)) {
            m_fade.emplace();
            m_fade->build(owner, form, p, populating, edited, committed);
        }

        QObject::connect(m_kind, &QComboBox::currentIndexChanged, owner, [this, &p, &populating, edited](int i) {
            if (populating || i < 0)
                return;
            p.kind        = static_cast<Paint::Kind>(m_kind->currentData().toInt());
            m_kindTouched = true;
            m_mixedKind   = false;
            refresh();
            edited();
        });
        // A colour is picked in a dialog, with its transparency: a shadow's is how dark it is.
        const auto pick = [owner, edited, committed](QColor& target, QPushButton* swatch, bool& touched, bool& mixed) {
            const QColor c = QColorDialog::getColor(target, owner, swatch->text(), QColorDialog::ShowAlphaChannel);
            if (!c.isValid())
                return;
            target  = c;
            touched = true;
            mixed   = false;
            paintColourSwatch(swatch, c);
            edited();
            committed();   // a dialog choice is discrete: commit it without waiting on a timer
        };
        QObject::connect(m_colour, &QPushButton::clicked, owner,
                         [this, &p, pick] { pick(p.colour, m_colour, m_colourTouched, m_mixedColour); });
        QObject::connect(m_second, &QPushButton::clicked, owner,
                         [this, &p, pick] { pick(p.second, m_second, m_secondTouched, m_mixedSecond); });
    }

    //! Starts a bind: nothing mixed, nothing touched.
    void reset()
    {
        m_mixedColour = m_mixedKind = m_mixedSecond = false;
        m_colourTouched = m_kindTouched = m_secondTouched = false;
        if (m_fade)
            m_fade->reset();
        m_rows.reset();
    }

    //! Marks every control on which @p subject disagrees with @p shown as *Mixed*.
    void compare(const Group& subject, const Group& shown)
    {
        const Paint& a = subject.*m_paint;
        const Paint& b = shown.*m_paint;
        m_mixedColour  = m_mixedColour || a.colour != b.colour;
        m_mixedKind    = m_mixedKind || a.kind != b.kind;
        m_mixedSecond  = m_mixedSecond || a.second != b.second;
        if (m_fade)
            m_fade->compare(a, b);
        m_rows.compare(a, b);
    }

    //! Shows @p values' Paint, or *Mixed*. Call it inside the panel's populating guard.
    void show(const Group& values)
    {
        const Paint& p = values.*m_paint;
        if (m_mixedColour)
            paintMixedSwatch(m_colour, m_colour->palette());
        else
            paintColourSwatch(m_colour, p.colour);
        showCombo(m_kind, m_mixedKind, m_kind->findData(int(p.kind)));
        if (m_mixedSecond)
            paintMixedSwatch(m_second, m_second->palette());
        else
            paintColourSwatch(m_second, p.second);
        if (m_fade)
            m_fade->show(p);
        m_rows.show(p);
        refresh();
    }

    //! Shows or hides every row; the pattern's own rows show only for a pattern.
    void setVisible(bool shown)
    {
        m_visible = shown;
        refresh();
    }

    //! Which parts may show at all: the colour row, and the pattern's rows (its kind and the rest).
    void setParts(bool colour, bool pattern)
    {
        m_colourPart  = colour;
        m_patternPart = pattern;
        refresh();
    }

    //! Copies into @p target the controls the artist has touched, from @p values.
    void applyEdited(const Group& values, Group& target) const
    {
        const Paint& v = values.*m_paint;
        Paint&       t = target.*m_paint;
        if (m_colourTouched) t.colour = v.colour;
        if (m_kindTouched)   t.kind   = v.kind;
        if (m_secondTouched) t.second = v.second;
        if (m_fade)
            m_fade->applyEdited(v, t);
        m_rows.applyEdited(v, t);
    }

private:
    //! Whether the group lists @p field of this Paint: a place offers only the parts it uses.
    template <class T>
    [[nodiscard]] bool uses(T Paint::* field) const
    {
        bool used = false;
        Group::fields([&](const char*, auto member) {
            if constexpr (Fields::isNested<decltype(member)>) {
                if constexpr (std::is_same_v<decltype(member.outer), Paint Group::*>
                              && std::is_same_v<decltype(member.inner), T Paint::*>)
                    used = used || (member.outer == m_paint && member.inner == field);
            }
        });
        return used;
    }

    void refresh()
    {
        // A selection that disagrees shows the rows at least one of them has.
        const bool patterned = m_mixedKind || m_shown->kind != Paint::Kind::Solid;
        const bool pattern = m_visible && m_patternPart;
        m_form->setRowVisible(m_colour, m_visible && m_colourPart);
        m_form->setRowVisible(m_kind, pattern);
        m_form->setRowVisible(m_second, pattern && patterned && m_grounded);
        m_rows.setVisible(m_form, pattern && patterned);
        if (m_fade)
            m_fade->setVisible(m_form, pattern && patterned);
    }

    QFormLayout*     m_form   = nullptr;
    Paint Group::*   m_paint  = nullptr;
    const Paint*     m_shown  = nullptr;   //!< The panel's copy, whose kind decides which rows show.
    QPushButton*     m_colour = nullptr;
    QComboBox*       m_kind   = nullptr;
    QPushButton*     m_second = nullptr;
    std::optional<FadeRows> m_fade;   //!< Only where the group lists the fade (the fill).
    FieldRows<Paint> m_rows;               //!< Spacing, size and angle.
    bool m_visible       = true;
    bool m_colourPart    = true;   //!< setParts(): the colour row may show.
    bool m_patternPart   = true;   //!< setParts(): the pattern's rows may show.
    bool m_grounded      = true;   //!< A pattern lies over the colour, in the pattern colour (not a shadow's).
    bool m_mixedColour   = false;
    bool m_mixedKind     = false;
    bool m_mixedSecond   = false;
    bool m_colourTouched = false;
    bool m_kindTouched   = false;
    bool m_secondTouched = false;
};

}  // namespace StripEdit

#endif // STRIPEDIT_PAINTROWS_HPP
