#ifndef STRIPEDIT_TILESIZE_HPP
#define STRIPEDIT_TILESIZE_HPP

#include <QSettings>
#include <QtMath>

namespace StripEdit {

/**
 * \brief How big the strip editor's tiles are drawn: the tool rail's and the bubble shapes'.
 *
 * A preference of the application, not of a workspace; Medium by default. Large is the size the tiles were
 * designed at; the others scale every measure of a tile — the tile and its icon — by one factor.
 */
enum class TileSize { Large, Medium, Small };

inline constexpr qreal k_mediumTileScale = 0.85;   //!< Medium, against Large.
inline constexpr qreal k_smallTileScale  = 0.7;    //!< Small, against Large.

//! The saved tile size; Medium when none was saved.
[[nodiscard]] inline TileSize savedTileSize()
{
    return static_cast<TileSize>(
        QSettings().value(QStringLiteral("stripEditor/tileSize"), static_cast<int>(TileSize::Medium)).toInt());
}

inline void saveTileSize(TileSize size)
{
    QSettings().setValue(QStringLiteral("stripEditor/tileSize"), static_cast<int>(size));
}

//! @p largePx, a measure of a Large tile, at the saved size.
[[nodiscard]] inline int tilePx(int largePx)
{
    switch (savedTileSize()) {
    case TileSize::Medium: return qRound(largePx * k_mediumTileScale);
    case TileSize::Small:  return qRound(largePx * k_smallTileScale);
    case TileSize::Large:  break;
    }
    return largePx;
}

} // namespace StripEdit

#endif // STRIPEDIT_TILESIZE_HPP
