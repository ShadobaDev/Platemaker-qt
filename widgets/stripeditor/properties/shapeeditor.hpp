#ifndef STRIPEDIT_SHAPEEDITOR_HPP
#define STRIPEDIT_SHAPEEDITOR_HPP

#include <QPalette>
#include <QPushButton>
#include <QPixmap>

#include "properties/fieldrows.hpp"
#include "properties/propertygroupeditor.hpp"

class QButtonGroup;
class QComboBox;
class QFormLayout;

namespace StripEdit {

//! The size every generated bubble thumbnail comes out at — the shape tiles' and the preset combo's.
inline constexpr int k_bubbleThumbW = 34;
inline constexpr int k_bubbleThumbH = 26;

/**
 * \brief A miniature of \p shape, drawn by the very rasteriser that draws the real bubble.
 *
 * Reusing it means a tile cannot misrepresent its shape, and it costs no icon assets: the picker is
 * generated, not drawn by hand. The caller chooses the colours, because a shape tile is UI chrome (it
 * wears the palette) while a preset's tile is a swatch of the preset itself. A shape that speaks
 * (Geometry::shapeSpeaks()) is drawn with a tail, so a tile cannot promise a shape that placing it does
 * not give you.
 */
[[nodiscard]] QPixmap bubbleThumbnail(const ShapeProperties& shape, const QColor& fill,
                                      const QColor& stroke, const QColor& ink);
//! The same, of @p look's shape and colours: a preset's tile (BubblePreset::look()). No balloon, no shape.
[[nodiscard]] QPixmap bubbleThumbnail(const Composition& look);

//! The shape picker's tiles: UI chrome, so they wear the palette rather than three white blobs.
[[nodiscard]] QPixmap shapeThumbnail(const ShapeProperties& shape, const QPalette& pal);
//! A censor's tile: @p shape's area filled in the palette's text colour, no line and no tail.
[[nodiscard]] QPixmap areaThumbnail(const ShapeProperties& shape, const QPalette& pal);

/**
 * \brief The shape picker: one checkable tile per template, laid out like the editor's tool rail, and
 *        the rows of the kind's parameters, on a widget of their own (parameters()).
 *
 * A grid of previews rather than a drop-down, because a bubble shape is a *look* — a name in a list
 * makes you open it to find out what it is. Each tile's icon is produced by the same rasteriser that
 * draws the bubble, so the tile is a true miniature of what placing it gives you. A tile is current
 * while the shape equals its template; a parameter edited off every template leaves none current.
 */
class ShapeEditor : public PropertyGroupEditor
{
    Q_OBJECT

public:
    explicit ShapeEditor(QWidget* parent = nullptr);

    [[nodiscard]] PropertyGroup group() const override { return PropertyGroup::Shape; }
    [[nodiscard]] QList<Row> rows() const override { return {Row::ShapeTiles, Row::ShapeParameters}; }

    void bind(const Subjects& subjects) override;
    void applyTo(Composition& target) const override;

    [[nodiscard]] const ShapeProperties& values() const { return m_values; }
    //! The body this editor reads and writes, by id; none for the first (a balloon's own Shape section).
    void setBody(ElementId id) { m_body = id; }
    //! Whether the tiles show their shapes with no tail, as a censor takes them; a speaking shape's tail by default.
    void setTailless(bool tailless);

    //! Sizes the shape tiles at the saved tile size (savedTileSize()).
    void applyTileSize();

    /**
     * \brief The kind's parameter rows (the corner, the lobes, the edge), apart from the tiles: the panel
     *        lays them out where it wants them (OBJECT STATE and TOOL OPTIONS: under the tiles). Not in this widget's layout.
     */
    [[nodiscard]] QWidget* parameters() const { return m_parameters; }

signals:
    /**
     * \brief A tile was picked, before the changed() it also brings.
     *
     * What the tails follow: picking a speaking shape grows a tail, picking a caption drops it. Editing a
     * parameter is changed() alone, so turning a caption's corners does not give it a tail.
     */
    void picked();

protected:
    //! Re-renders the tiles when the theme flips — they are drawn in the palette's colours.
    void changeEvent(QEvent* e) override;
    void updateRows() override;

private:
    void refreshTiles();
    //! Opens *Regular polygon / star…* and gives the Polygon the nodes it makes, shown as they change.
    void makeRegular();
    //! Checks the tile whose template the shape is, or none, and shows the kind's rows.
    void syncFromValues();

    QButtonGroup*               m_tiles = nullptr;
    QWidget*                    m_tileHost = nullptr;
    QWidget*                    m_parameters = nullptr;
    QFormLayout*                m_form  = nullptr;
    SectionRows<ShapeProperties> m_sections;   //!< Every family's numbers; those of the kind shown.
    QPushButton*                m_regular = nullptr;   //!< Opens *Regular polygon / star…*, on a Polygon.
    QComboBox*                  m_edge = nullptr;   //!< The edge's modulation, any family.
    FieldRows<EdgeParams>       m_edgeRows;         //!< Whether the tails wear it, and its teeth: spacing, depth, irregularity.
    ShapeProperties             m_values;
    ElementId                   m_body;       //!< See setBody().
    bool                        m_tailless = false;   //!< See setTailless().
    bool                        m_populating = false;
};

}  // namespace StripEdit

#endif // STRIPEDIT_SHAPEEDITOR_HPP
