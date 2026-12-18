#ifndef STRIPEDIT_TOOLRAIL_HPP
#define STRIPEDIT_TOOLRAIL_HPP

#include <QObject>
#include <QString>

#include <optional>

#include "toolrail/toolregistry.hpp"   // ToolSet

class QButtonGroup;
class QLabel;
class QWidget;

namespace StripEdit {

class ColourPair;

/**
 * \brief The two tool rails: COMMON TOOLS, a tile per common row of tools() and the colour pair under them; and
 *        SPECIALIZED TOOLS under it, the tiles of the set the selection calls for (showSet()).
 *
 * Builds both into the form's two rail widgets and keeps them there; what a picked tool *does* is the Editor's
 * (setTool()). One button group across both, so one tool is armed. The common rail is two rows rather than one
 * flow: the tiles, and under them the colour pair. They used to share the flow, which worked and read badly — the
 * pair took its turn in the grid as though it were a ninth tool, and it is furniture.
 *
 * **The specialized rail never hides**: with no set to show it says what would show one, and it keeps a row of
 * tiles' height, so TOOL OPTIONS under it does not jump on every click on the strip.
 */
class ToolRail : public QObject
{
    Q_OBJECT

public:
    //! Builds the common tiles and the colour pair into @p host, which also parents this; the specialized tiles into
    //! @p specialized.
    ToolRail(QWidget* host, QWidget* specialized);

    //! The colour pair under the tiles. The tools that use it hold this pointer, never a colour.
    [[nodiscard]] ColourPair* colours() const { return m_colours; }

    //! How tall @p rows rows of tiles are, a fraction included: what a rail's default height is said in.
    [[nodiscard]] static int heightOfRows(qreal rows);

    //! Checks the tile of tool @p id, without emitting toolPicked().
    void setCurrent(const QString& id);

    //! The specialized rail shows the tiles of @p set; none (or Common), its hint instead.
    void showSet(std::optional<ToolSet> set);

    //! Sizes the tiles at the saved tile size (savedTileSize()); the rails' heights follow.
    void applyTileSize();

signals:
    void toolPicked(const QString& id);   //!< A tile was clicked.

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    //! Keeps @p tiles at least as tall as its wrapping needs at its width: every tool stays visible.
    static void fitHeight(QWidget* tiles);

    QWidget*      m_tiles   = nullptr;   //!< The common tiles.
    QWidget*      m_special = nullptr;   //!< The specialized tiles.
    QLabel*       m_hint    = nullptr;   //!< What the specialized rail says with no set to show.
    QButtonGroup* m_group   = nullptr;   //!< A button's id is its row in tools().
    ColourPair*   m_colours = nullptr;
};

}  // namespace StripEdit

#endif // STRIPEDIT_TOOLRAIL_HPP
