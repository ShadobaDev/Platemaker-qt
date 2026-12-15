#ifndef STRIPEDIT_BUBBLETOOLOPTIONS_HPP
#define STRIPEDIT_BUBBLETOOLOPTIONS_HPP

#include <optional>

#include <QHash>
#include <QWidget>

#include "properties/propertygroupset.hpp"
#include "properties/nexttaileditor.hpp"

class QAction;
class QComboBox;
class QGroupBox;

namespace StripEdit {

class PresetStore;

/**
 * \brief Options for the Bubble and Text tools: **what the next object will be**.
 *
 * One panel for both, because they author the same object — the Text tool's is a `Composition` with no
 * balloon. Switching between them hides the shape group rather than swapping in a second panel, so there
 * is one set of controls and no chance of two drifting apart.
 *
 * It describes an object that **does not exist yet**, so it edits nothing and emits nothing. There is no
 * text to type into it, no tail to add to something that is not there, and nothing to delete. What *is*
 * selected belongs to `ObjectState`, which is a different class answering a different question —
 * the arrangement that stops either of them meaning two things at once.
 *
 * The preset picker lives here because a preset is what the next object starts from. Applying one to an
 * object that already exists is a different act, and it has its own place: the object's context menu.
 */
class BubbleToolOptions : public QWidget
{
    Q_OBJECT

public:
    BubbleToolOptions(PresetStore& presets, QWidget* parent = nullptr);

    /**
     * \brief The shape the active tool places — or no value, when the artist picks it here.
     *
     * The Bubble tool passes no value and the shape tiles are shown; the Text tool passes `Kind::None`
     * and the tiles go away, because a tool that places one shape has already answered that question. prototype() then applies it **over** the artist's pick without
     * disturbing it, so switching back to the Bubble tool brings back the shape that was chosen before.
     *
     * A tool's options follow the tool, which is exactly what a panel describing a *selected object*
     * must never do.
     */
    void setToolShape(std::optional<ShapeProperties::Kind> shape);

    //! Shows the rows of @p rows only (the tool's map, Tool::optionRows), and the boxes that hold any of them.
    void showRows(const QList<Row>& rows);

    //! A fresh object carrying the panel's current styling — what a new placement starts from.
    [[nodiscard]] Composition prototype() const;
    //! What the Balloon tool places, whichever tool is armed: a balloon from a text-box of the script.
    [[nodiscard]] Composition balloonPrototype() const;

    /**
     * \brief The balloon the panel is set to — **the artist's own pick, never the active tool's**.
     *
     * The whole shape group, parameters and nodes included, and the style: what *Convert to ▸ Balloon*
     * arrives at, and what the Bubble tool places. Never of kind `None`: the tiles do not offer "no
     * balloon", because that is a kind of object rather than a silhouette.
     */
    [[nodiscard]] BalloonLook balloon() const;

signals:
    //! *Manage presets…*, on the picked preset (its uid; empty for none).
    void manageRequested(const QString& presetUid);

private:
    //! prototype() as a tool placing @p toolShape would have it (none: the artist's pick).
    [[nodiscard]] Composition prototypeOf(std::optional<ShapeProperties::Kind> toolShape) const;
    void onControlChanged();     //!< A group reported an edit → read it into the prototype's values.
    void syncFromModel();         //!< Push the prototype's values into the controls.
    void refreshPresetCombo();
    void applyPreset(int entry);   //!< The picker's entry: 0 is *No preset*; each other carries its store index.
    void onDeletePreset();

    PresetStore& m_presets;

    QComboBox* m_presetCombo  = nullptr;
    QAction*   m_presetDelete = nullptr;
    QGroupBox* m_shapeGroup   = nullptr;
    QGroupBox* m_textGroup    = nullptr;

    PropertyGroupSet m_groups;
    //! The next balloon's tail. Not in the set: an existing balloon's tails are edited as objects instead.
    NextTailEditor*     m_tails = nullptr;
    //! The rule above each of Fill, Line, Texture and Effects, shown with it.
    QHash<QWidget*, QWidget*> m_ruleAbove;

    //! The next placement's working values: a balloon whatever the tool, so the Text tool keeps the look.
    Composition m_composition = withBalloon(textObject(), {});
    //! The uid of the preset the picker names, per kind (bubble, text); empty for *No preset*.
    QString m_pickedBubble;
    QString m_pickedText;
    //! The picked uid of the active tool's kind: the Text tool's is a text preset.
    [[nodiscard]] QString& pickedUid() { return m_toolShape == ShapeProperties::Kind::None ? m_pickedText : m_pickedBubble; }
    bool m_populating   = false;   //!< Suppresses change signals while binding.
    //! The active tool's fixed shape, if it has one → the tiles are hidden and a preset restyles
    //! without changing shape, because the shape is the tool's to say.
    std::optional<ShapeProperties::Kind> m_toolShape;
};

}  // namespace StripEdit

#endif // STRIPEDIT_BUBBLETOOLOPTIONS_HPP
