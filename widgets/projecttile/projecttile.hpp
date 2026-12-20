#pragma once

#include <QStringList>
#include <QWidget>

class QLabel;

/**
 * \brief A project's tile in the Workspace tab: its first pages fanned out like printed sheets, its name,
 *        and a few lines of facts.
 *
 * Shows only what it is given; the facts are read from the model by the owner. Put into the project list
 * with QListWidget::setItemWidget(), as the Input tab puts its ImageTiles: the list keeps the selection,
 * the double-click and the context menu.
 */
class ProjectTile : public QWidget
{
    Q_OBJECT

public:
    explicit ProjectTile(QWidget* parent = nullptr);

    void setName(const QString& name);
    //! The lines under the name, each cut with … where it would not fit; @p warnLine, if any, is drawn in
    //! the warning colour.
    void setFacts(const QStringList& lines, int warnLine = -1);
    //! The first pages' files (up to k_stackPages are used), made into thumbnails on the thread pool through
    //! the lib's ThumbnailCache in @p cacheDir. The same files again change nothing.
    void setPages(const QStringList& files, const QString& cacheDir);
    //! Its layout's size, at least its fixed width: QWidget's own hint ignores the fixed width, and the list
    //! sizes the tile's item by the hint.
    [[nodiscard]] QSize sizeHint() const override;

    static constexpr int   k_stackPages = 3;    //!< Pages in the fan.
    static constexpr int   k_artWidth   = 200;  //!< The fan's area: the fan is sized to fill it, never more.
    static constexpr int   k_artHeight  = 140;  //!< …
    static constexpr int   k_stackStepY = 6;    //!< Each page under the one before it is this much lower…
    static constexpr qreal k_stackStepX = 0.8;  //!< …and this share of a sheet's width to the right.
    static constexpr int   k_tileWidth  = 260;  //!< A tile's width in the grid.
    static constexpr qreal k_nameScale  = 1.4;  //!< The name's font, against the list's.
    static constexpr int   k_textMargin = 6;    //!< Space left and right of the name and the facts.

private:
    //! The width a line of text has: the tile's, less its margins and the text's.
    [[nodiscard]] int textWidth() const;

    QWidget*    m_art   = nullptr;   //!< The fan, drawn into its fixed area.
    QLabel*     m_name  = nullptr;
    QLabel*     m_facts = nullptr;
    QStringList m_files;   //!< The files the fan shows, so a refresh with the same ones is free.
};
