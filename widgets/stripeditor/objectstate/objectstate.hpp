#ifndef STRIPEDIT_OBJECTSTATE_HPP
#define STRIPEDIT_OBJECTSTATE_HPP

#include <QHash>
#include <QWidget>

#include <optional>

#include "properties/blendeditor.hpp"
#include "properties/propertygroupset.hpp"

class CollapsibleSection;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QTimer;

class QHBoxLayout;

namespace StripEdit {

class PresetStore;

class TailEditor;
class MaskEditor;
class CensorEditor;
class TailListEditor;

/**
 * \brief What the selected object **is** — the right-hand panel, and nothing else's business.
 *
 * It follows the selection and never the active tool. A tool chosen minutes ago is a cause the artist
 * cannot see, so it decides what a *placement* creates and nothing about what is already there.
 *
 * **Which sections exist comes from the selected object's kind.** A shapeless text object has no fill to
 * edit and no tail to grow, so those sections are *absent* rather than greyed: a greyed control promises
 * something deferred, and these are not deferred — they are not part of that object. Two things keep
 * that from making the panel restless. Section order is fixed, so a group present on both the old and
 * the new selection stays where it was; and the editors are updated in place rather than rebuilt, so
 * expansion and keyboard focus survive. The panel therefore does not move when one balloon is selected
 * after another — almost every selection — and moves exactly when the kind changes, which is worth
 * seeing.
 *
 * Shape is a section like any other and goes with them: it answers *which* balloon, and an object with
 * no balloon has no answer to give. Whether there is one at all is a kind, and kinds are changed by
 * *Convert to ▸* — which is what took that job over, as this comment used to predict it would.
 *
 * Follows the same contract as `GradeToolOptions`: \c setComposition() populates without emitting; editing emits
 * \c changed() continuously (live preview) and \c committed() once the controls settle (debounced) or on
 * a discrete action (persisted, one undo step).
 */
class ObjectState : public QWidget
{
    Q_OBJECT

public:
    ObjectState(PresetStore& presets, QWidget* parent = nullptr);

    //! The width that holds every row of the panel, whatever is selected. Known once built, hidden rows included.
    [[nodiscard]] int neededWidth() const { return m_neededWidth; }

    //! Shows \p a and names it in the header. Emits nothing.
    void setComposition(const Composition& a);

    /**
     * \brief Shows tail @p index of \p a — a tail selected on its own. Emits nothing.
     *
     * One section, the tail's, and *Delete tail*. The balloon's own groups are the balloon's, and showing
     * them here would make an edit look as if it belonged to the tail. Edits still arrive as the whole
     * composition through changed() and committed(), with only that tail written.
     */
    void setTail(const Composition& a, int index);

    /**
     * \brief Shows the words of id @p id of @p a, picked on their own. Emits nothing.
     *
     * One section, the Text section, for those words alone, and *Delete words*; *Fit to text* and *Add words* stay,
     * as they are the object's. Edits arrive as the whole composition, with only those words' lettering written.
     */
    void setWords(const Composition& a, ElementId id);

    /**
     * \brief Shows body @p id of @p a, one bubble of a balloon of several, picked on its own. Emits nothing.
     *
     * Its Shape and Tails sections, for that body alone; the balloon's look stays the balloon's. Edits arrive as
     * the whole composition, with only that body's shape and tails written.
     */
    void setBody(const Composition& a, ElementId id);
    //! The object's own mask picked, its id @p id of @p a: the Shape section its region's while it has one, the Mask
    //! section its own.
    void setMask(const Composition& a, ElementId id);

    /**
     * \brief Shows @p objects as one subject — the **union** of what they have in common. Emits nothing.
     *
     * The sections that appear are those at least one selected object carries; a control whose value
     * differs across the selection says **Mixed** rather than showing the first object's. An edit then
     * reaches every object that has that property and leaves the others exactly as they were, which is
     * what `PropertyGroupEditor::applyEditedTo()` is for.
     *
     * Today that is the two colour groups: a swatch is the one control that can say *Mixed*. The rest of
     * the typography is hidden while a set is bound rather than showing one object's numbers.
     */
    void setCompositions(const QList<Composition>& objects);

    /**
     * \brief Names a selection of @p count things of **different kinds** — objects and tails together.
     *
     * The union of their roles is *position*, and position is not edited here: it is edited by dragging.
     * So the panel says how many things are selected and offers nothing else, which is a
     * legitimate state — "these things have nothing in common but where they are". Delete still acts on
     * all of them.
     *
     */
    void setMixedSubjects(int count);
    //! Several tails, no whole object: @p balloons are their balloons, @p tails each (balloon, tail index).
    void setTails(const QList<Composition>& balloons, const QList<QPair<int, int>>& tails);


    /**
     * \brief Shows how the selection is composited — @p blend, or *Mixed* when it has no one answer.
     *
     * Separate from the setters above because it is not one of the object's property groups: blend
     * belongs to the overlay rather than to the composition a balloon is drawn from, and every kind of
     * object has one. @p applies is false where there is no object to ask — nothing selected, or a
     * tail, whose composite is its balloon's.
     */
    void setSelectionBlend(std::optional<Platemaker::Models::BlendMode> blend, bool applies);

    /**
     * \brief How big an imported picture is drawn, as a **percentage of its own pixels** — or nothing.
     *
     * The one thing about a picture that is ours to decide. Like blend, it belongs to the overlay
     * rather than to the drawing, so it is not a property group and arrives through its own setter;
     * `std::nullopt` is every other kind, which has no such question and does not see the row.
     *
     * A percentage rather than a width because the artist's question is *how much bigger than it was
     * drawn*, and because the stored form is a fraction of the page, so the same percentage survives a
     * re-profile. 100% is one image pixel per strip pixel.
     */
    void setPictureScale(std::optional<double> percent);


    //! Nothing is selected: the sections go away and the panel says why.
    void clearSelection();

    //! Puts the caret in the text box — called right after a bubble is placed, so you can just type.
    void focusText();

signals:
    void changed(const Composition& a);    //!< Continuous — for the live preview.
    void committed(const Composition& a);  //!< Debounced / discrete — persist + undo.

    //! The same two, for a set: the objects in the order they were given to setCompositions().
    void changedMany(const QList<Composition>& objects);
    void committedMany(const QList<Composition>& objects);
    //! Live — while the spin box moves. The owner resizes the picture without a history step.
    void scaleChanged(double percent);
    //! Settled — one history step.
    void scaleCommitted(double percent);

    //! A blend mode was picked for the whole selection. One history step, the owner's to name.
    void blendPicked(Platemaker::Models::BlendMode blend);
    void fitRequested();                    //!< "Fit to text" — the editor resizes the selected bubble.
    void addWordsRequested();               //!< "Add words" — more words on the selected balloon or picture.
    void deleteRequested();                 //!< Removes the selected object.
    //! The chip naming the preset the selection was made from was clicked.
    void presetOriginClicked(const PresetOrigin& origin);
    //! A preset was picked to restyle the selection with: the store's @p index. The editor confirms first.
    void presetApplyRequested(int index);
    //! *Reset to default* was clicked. The editor confirms first.
    void resetLookRequested();

private:
    int m_neededWidth = 0;
    void onControlChanged();   //!< A group reported an edit → collect, preview, arm the commit timer.
    //! Shows the sections this composition's kind has, and hides the rest.
    void applyKindVisibility();
    //! Remembers which sections are open, so the choice follows the artist rather than the object.
    void restoreExpansion();
    //! Rebuilds the chip beside the subject: which preset the selection looks like, right now.
    void refreshLook();

    PresetStore& m_presets;

    PropertyGroupSet m_groups;
    TailListEditor*  m_tailList = nullptr;   //!< A balloon's tails, as a collection.
    TailEditor*      m_tail     = nullptr;   //!< One selected tail.
    MaskEditor*      m_mask     = nullptr;   //!< An object's own mask, picked.
    CensorEditor*    m_censor   = nullptr;   //!< A censor's effect.
    int              m_tailIndex = -1;       //!< The tail on show, or -1 when the subject is the balloon.
    QList<QPair<int, int>> m_tailSet;        //!< Several tails: each (index into m_subjects, tail index).
    //! Whether the subject is a tail, or several: the tail's section alone, and no look of its own.
    [[nodiscard]] bool tailSubject() const { return m_tailIndex >= 0 || !m_tailSet.isEmpty(); }
    ElementId m_wordsId;   //!< The words on show (their id), or none when the subject is not words picked on their own.
    ElementId m_bodyId;    //!< The body on show (its id), or none when the subject is not a body picked on its own.
    ElementId m_maskId;    //!< The mask on show (its id), or none when the subject is not a mask.

    QLabel*             m_subject   = nullptr;  //!< Names what is being edited.
    QHBoxLayout*        m_header    = nullptr;  //!< The subject and, after it, the look chip.
    QWidget*            m_lookChip  = nullptr;  //!< *Shout-based* / *Mixed*. Rebuilt, never relabelled.
    QComboBox*          m_presetPicker = nullptr;   //!< *Apply a preset…* to the selection; never shows a pick.
    QWidget*            m_presetRow    = nullptr;   //!< The picker and *Reset to default*.
    bool                m_pickerBubble = false;     //!< The kinds the picker lists now: balloons' presets…
    bool                m_pickerText   = false;     //!< …and text presets.
    void refreshPresetPicker(bool bubble, bool text);
    QLabel*             m_emptyHint = nullptr;  //!< Stands in for the sections when nothing is selected.
    BlendEditor*        m_blend     = nullptr;  //!< The one property every kind of object carries.
    QWidget*            m_scaleRow  = nullptr;  //!< A picture's size; hidden for every other kind.
    QDoubleSpinBox*     m_scale     = nullptr;
    QWidget*            m_actions   = nullptr;  //!< Fit / Add words / Delete — they act on the selection.
    QString             m_emptyText;            //!< What the hint says with nothing selected.
    QPushButton*        m_fitButton    = nullptr;
    QPushButton*        m_addWordsButton = nullptr;   //!< *Add words*: shown for a balloon or a picture.
    QPushButton*        m_deleteButton = nullptr;   //!< "Delete", or "Delete tail" when a tail is the subject.
    QTimer*             m_commitTimer = nullptr;
    QHash<int, CollapsibleSection*> m_sections; //!< Keyed by PropertyGroup.

    Composition m_composition;
    QList<Composition> m_subjects;   //!< The whole selection, when there is more than one of it.        //!< Working copy of the selected object.
    bool m_populating   = false;    //!< Suppresses change signals while binding.
    //! One composition is bound, so an edit may be emitted about it. False for a set — there is no single
    //! object those controls would be describing.
    bool m_hasComposition = false;
    //! How many objects the panel is speaking for. Delete acts on all of them; 0 means nothing is selected.
    int  m_selectionCount = 0;
};

}  // namespace StripEdit

#endif // STRIPEDIT_OBJECTSTATE_HPP
