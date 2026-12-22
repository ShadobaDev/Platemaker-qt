#ifndef STRIPEDIT_PROPERTYGROUPEDITOR_HPP
#define STRIPEDIT_PROPERTYGROUPEDITOR_HPP

#include <QCheckBox>
#include <QComboBox>
#include <QGuiApplication>
#include <QIcon>
#include <QPainter>
#include <QPalette>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTimer>
#include <QList>
#include <QPixmap>
#include <QPushButton>
#include <QWidget>

#include "properties/propertygroup.hpp"   // PropertyGroup, and which groups a composition carries

namespace StripEdit {

/**
 * \brief How long typing is coalesced before it becomes one history step.
 *
 * Part of the panels' shared contract rather than one panel's number: OBJECT STATE's two object panels both
 * debounce, and two copies of a timing that is supposed to feel the same is how they come to feel
 * different.
 */
inline constexpr int k_commitDebounceMs = 300;

/**
 * \brief At a commit timer's timeout: whether a mouse button is still down, in which case @p timer starts again.
 *
 * A drag along a number box, or a held − or +, is one history step however long the pointer rests on the way.
 */
inline bool commitWaitsForRelease(QTimer* timer)
{
    if (QGuiApplication::mouseButtons() == Qt::NoButton)
        return false;
    timer->start();
    return true;
}


//! The object name of a shared row's control: @p key, told apart by @p part where a panel has several ("outline",
//! "colour" → "outlineColour").
inline QString rowName(const QString& part, const QString& key)
{
    return part.isEmpty() ? key : part + key.left(1).toUpper() + key.mid(1);
}

//! Side of a colour chip, in pixels. Small enough to read as a swatch rather than a picture.
inline constexpr int k_swatchPx = 16;

inline constexpr int k_textSizeMin = 6;      //!< Below this the lettering stops being lettering.
inline constexpr int k_textSizeMax = 400;
inline constexpr int k_textSizeBarMax = 120;      //!< Where the number box's bar ends: headings rarely pass it.
inline constexpr int k_lineSpacingMin = 25;    //!< Percent. Below this the lines sit on each other.
inline constexpr int k_lineSpacingMax = 400;
inline constexpr int k_lineSpacingBarMax = 200;
inline constexpr int k_letterSpacingMin = -500;   //!< Thousandths of an em: half an em, letters well onto each other.
inline constexpr int k_letterSpacingMax = 1000;   //!< ...and an em between letters.
inline constexpr int k_letterSpacingBarMax = 500;  //!< The bar's middle is the font's own spacing, 0.

inline constexpr int k_strokeWidthMin = 0;    //!< A balloon with no outline at all is a legitimate look.
inline constexpr int k_strokeWidthMax = 40;

inline constexpr int k_tailWidthMinPx  = 4;     //!< Narrower than this and a tail stops reading as one.
inline constexpr int k_tailWidthMaxPx  = 400;
inline constexpr int k_tailWidthBarMaxPx = 120;   //!< Where the number box's bar ends; typing reaches the maximum.
inline constexpr int k_tailBendPercent = 100;   //!< A tail bends ±this, as a percentage of its length.

/**
 * \brief One property group's controls, bound to whatever is selected.
 *
 * The contract that stops two editors overwriting each other. An editor **reads** its subject through
 * bind() and **writes** through applyTo(), which touches only the properties its group owns — so
 * "an editor wrote a field that was not its own" becomes unstateable rather than something to
 * remember. The panel that used to do this kept a whole copy of the selected composition and wrote the
 * whole copy back on every control change, which is why a canvas resize had to be pushed into it by
 * hand to stop the stale copy writing the old box back.
 *
 * An editor **never knows which panel it is in**. If it has to be more compact under the tool rail
 * than on the right, the surface asks; the editor does not ask where it is. The previous attempt
 * carried an enum naming its own seat, and the visible result was two panels showing the same
 * controls a few hundred pixels apart.
 *
 * Two signals, following the contract both existing panels already use: \c changed() continuously,
 * for the live preview, and \c committed() once for a settled edit, which is one undo step.
 */
class PropertyGroupEditor : public QWidget
{
    Q_OBJECT

public:
    /**
     * \brief What is being edited — one composition today, several once multi-selection lands.
     *
     * Plural from the first line of code on purpose: retrofitting many subjects into every editor
     * later is the expensive version of this change. Until a selection model can produce more than
     * one, an editor binding several may show the first; rendering a disagreement as *Mixed* arrives
     * with multi-selection, which is the increment that can also produce it.
     */
    using Subjects = QList<const Composition*>;

    explicit PropertyGroupEditor(QWidget* parent = nullptr) : QWidget(parent) {}

    [[nodiscard]] virtual PropertyGroup group() const = 0;

    //! Shows these values. Never emits — populating is not editing.
    virtual void bind(const Subjects& subjects) = 0;

    //! Writes this group's properties into \p target, and nothing else.
    virtual void applyTo(Composition& target) const = 0;

    //! The single-subject case: one selected object, a tail, or the tool options' prototype.
    void bindOne(const Composition& subject) { bind(Subjects{&subject}); }

    /**
     * \brief Writes into @p target only the properties the artist has **touched** since bind().
     *
     * The whole-group write is right for one object and wrong for several: it would stamp the first
     * object's other values onto everything else in the selection. Editors that can be bound to a set
     * override this; the default is the group, which is what a single subject wants.
     */
    virtual void applyEditedTo(Composition& target) const { applyTo(target); }

    //! The rows of this group a tool's options can show or leave out; none for a group they never show.
    [[nodiscard]] virtual QList<Row> rows() const { return {}; }
    //! Shows only @p shown of rows(), for TOOL OPTIONS (Tool::optionRows). Until it is called, every row shows.
    void showOnly(const QList<Row>& shown)
    {
        m_only     = shown;
        m_filtered = true;
        updateRows();
    }

protected:
    //! Whether @p row is shown: always, unless showOnly() left it out.
    [[nodiscard]] bool shows(Row row) const { return !m_filtered || m_only.contains(row); }
    //! Re-applies shows() to the rows; showOnly() calls it.
    virtual void updateRows() {}

private:
    QList<Row> m_only;
    bool       m_filtered = false;

public:

signals:
    void changed();     //!< A control moved — live preview, no history step.
    void committed();  //!< The edit settled, or a dialog returned — one history step.
};

/**
 * \brief Puts \p c on \p swatch as an icon.
 *
 * An icon rather than a stylesheet: the button keeps the theme's own look (see the "inherit, don't
 * hardcode colours" rule) and only carries the chosen colour as a chip.
 */
/**
 * \brief Shows @p c on @p swatch — framed, chequered under transparency, and named in the tooltip.
 *
 * A bare square of colour is unreadable at both ends of the range: black on a dark theme and white on a
 * light one vanish into the button, which is exactly when the artist most needs to see what they picked.
 * The frame is the palette's text colour, so it works in either theme, and the chequer is what tells a
 * 10% alpha fill from a pale one. The hex goes in the tooltip because a swatch cannot be read aloud.
 */
inline void paintColourSwatch(QPushButton* swatch, const QColor& c)
{
    const QPalette& pal = swatch->palette();
    QPixmap pm(k_swatchPx, k_swatchPx);
    pm.fill(Qt::transparent);

    QPainter p(&pm);
    const QRectF box(0.5, 0.5, k_swatchPx - 1, k_swatchPx - 1);
    if (c.alpha() < 255) {
        const qreal half = k_swatchPx / 2.0;
        p.fillRect(box, pal.color(QPalette::Base));
        p.fillRect(QRectF(box.left(), box.top(), half, half), pal.color(QPalette::Mid));
        p.fillRect(QRectF(box.left() + half, box.top() + half, half, half), pal.color(QPalette::Mid));
    }
    p.fillRect(box, c);
    QColor frame = pal.color(QPalette::Text);
    frame.setAlpha(160);
    p.setPen(frame);
    p.setBrush(Qt::NoBrush);
    p.drawRect(box);
    p.end();

    swatch->setIcon(QIcon(pm));
    swatch->setToolTip(c.name(QColor::HexArgb));
}

/**
 * \brief A spin box that, showing **Mixed** (showSpin()), steps from the values it stands for: up from the least,
 *        down from the greatest — not from the sentinel below its minimum.
 */
class MixedSpinBox : public QSpinBox
{
public:
    using QSpinBox::QSpinBox;

    //! The least and the greatest of the values its Mixed stands for (showSpin() sets it).
    void setSpread(int least, int greatest)
    {
        m_least    = least;
        m_greatest = greatest;
    }

protected:
    void stepBy(int steps) override
    {
        if (showsMixed())
            setValue(steps > 0 ? m_least + steps : m_greatest + steps);
        else
            QSpinBox::stepBy(steps);
    }
    StepEnabled stepEnabled() const override
    {
        return showsMixed() ? (StepUpEnabled | StepDownEnabled) : QSpinBox::stepEnabled();
    }

private:
    [[nodiscard]] bool showsMixed() const { return !specialValueText().isEmpty() && value() == minimum(); }

    int m_least    = 0;
    int m_greatest = 0;
};

/**
 * \brief Shows @p value in @p spin, or **Mixed** when the selection disagrees.
 *
 * A spin box has no third state, so the value one below its minimum becomes the sentinel and Qt's own
 * `specialValueText` renders it. Stepping or typing leaves the sentinel behind, which is what tells the
 * editor the artist has taken a position — see restoreSpin().
 */
inline void showSpin(QSpinBox* spin, bool mixed, int value, int min, int max)
{
    const QSignalBlocker block(spin);
    // Only what differs: setRange() stops a held arrow's auto-repeat, and a spin is re-shown while held.
    const int     low     = mixed ? min - 1 : min;
    const QString special = mixed ? QObject::tr("Mixed") : QString();
    if (spin->specialValueText() != special)
        spin->setSpecialValueText(special);
    if (spin->minimum() != low || spin->maximum() != max)
        spin->setRange(low, max);
    spin->setValue(mixed ? low : value);
}

//! Takes the Mixed sentinel away once the artist has moved @p spin. Returns false if it was never there.
inline bool restoreSpin(QSpinBox* spin, int min)
{
    if (spin->minimum() == min)
        return false;
    const QSignalBlocker block(spin);
    spin->setSpecialValueText(QString());
    spin->setRange(min, spin->maximum());
    return true;
}

//! showSpin() for a number with decimals: the sentinel is one step below the minimum.
inline void showSpin(QDoubleSpinBox* spin, bool mixed, double value, double min, double max)
{
    const QSignalBlocker block(spin);
    const double  low     = mixed ? min - spin->singleStep() : min;
    const QString special = mixed ? QObject::tr("Mixed") : QString();
    if (spin->specialValueText() != special)
        spin->setSpecialValueText(special);
    // +1 so a bound of exactly 0 compares: qFuzzyCompare() never calls 0 equal to anything.
    if (!qFuzzyCompare(1.0 + spin->minimum(), 1.0 + low) || !qFuzzyCompare(1.0 + spin->maximum(), 1.0 + max))
        spin->setRange(low, max);
    spin->setValue(mixed ? low : value);
}

//! restoreSpin() for a number with decimals.
inline bool restoreSpin(QDoubleSpinBox* spin, double min)
{
    if (spin->specialValueText().isEmpty())
        return false;
    const QSignalBlocker block(spin);
    spin->setSpecialValueText(QString());
    spin->setRange(min, spin->maximum());
    return true;
}

/**
 * \brief Shows entry @p index in @p combo, or **Mixed** when the selection disagrees.
 *
 * No fake entry in the list: an unset combo shows its placeholder, so *Mixed* cannot be picked by
 * accident and cannot end up written to anything.
 */
inline void showCombo(QComboBox* combo, bool mixed, int index)
{
    const QSignalBlocker block(combo);
    combo->setPlaceholderText(QObject::tr("Mixed"));
    combo->setCurrentIndex(mixed ? -1 : index);
}

//! Shows @p on in @p box, or **Mixed** as Qt's own partially-checked state.
inline void showCheck(QCheckBox* box, bool mixed, bool on)
{
    const QSignalBlocker block(box);
    box->setTristate(mixed);
    box->setCheckState(mixed ? Qt::PartiallyChecked : (on ? Qt::Checked : Qt::Unchecked));
}

/**
 * \brief Marks a colour swatch as **Mixed** — the selection disagrees about this colour.
 *
 * A chequer rather than one of the colours, because showing any single value here would be the panel
 * claiming something about objects that do not have it. Pressing it still picks, and the pick then
 * lands on every selected object that has this colour.
 */
inline void paintMixedSwatch(QPushButton* swatch, const QPalette& pal)
{
    QPixmap pm(k_swatchPx, k_swatchPx);
    pm.fill(pal.color(QPalette::Base));
    QPainter p(&pm);
    const int half = k_swatchPx / 2;
    p.fillRect(0, 0, half, half, pal.color(QPalette::Mid));
    p.fillRect(half, half, k_swatchPx - half, k_swatchPx - half, pal.color(QPalette::Mid));
    p.end();
    swatch->setIcon(QIcon(pm));
}

}  // namespace StripEdit

#endif // STRIPEDIT_PROPERTYGROUPEDITOR_HPP
