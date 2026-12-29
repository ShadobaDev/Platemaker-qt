#pragma once

#include "storyboard.hpp"

#include <QList>
#include <QString>

#include <optional>
#include <utility>

/**
 * \brief The storyboard cut into the pages it will be drawn on.
 *
 * Pure. A cut is a page-box of the script that says how far below its panels it ends (Script::k_cut), so a page is as
 * tall as what stands in it: a panel made taller makes its own page taller and leaves every other as it is.
 *
 * A page is cut between two panels, never through one. Panels that touch or stand beside or over one another are not
 * parted.
 */
namespace Storyboard {

//! The page a chapter is drawn on, in pixels: its size without the margins, the margins, its resolution.
struct Shape
{
    int width = 1600, height = 7680;   //!< The height is the one to aim at: a page ends where the panels let it.
    int top = 300, right = 300, bottom = 300, left = 300;
    int dpi = 300;

    [[nodiscard]] int  across() const { return left + right; }
    [[nodiscard]] int  down() const { return top + bottom; }
    [[nodiscard]] bool operator==(const Shape& o) const
    {
        return width == o.width && height == o.height && top == o.top && right == o.right && bottom == o.bottom && left == o.left
               && dpi == o.dpi;
    }
};

//! A canvas profile there is.
struct Canvas
{
    QString name;
    Shape   shape;
};

//! The shape @p script keeps, whatever it does not say taken from @p usual (the project's own).
[[nodiscard]] Shape shapeOf(const Script::Document& script, const Shape& usual);
//! @p script keeps @p shape; one like @p usual is not written, so it goes on following the project's.
void setShape(Script::Document& script, const Shape& shape, const Shape& usual);

//! What the strip is measured by: the page, and the heights there are canvas profiles for.
struct Drawing
{
    //! A canvas profile as wide as the page, with its margins.
    struct Size
    {
        QString name;
        int     height = 0;   //!< Without the margins.
    };
    Shape       page;
    QList<Size> sizes;
};
//! @p page with those of @p canvases that fit it.
[[nodiscard]] Drawing drawingOn(const Shape& page, const QList<Canvas>& canvases);

//! What a page may be, in pixels of the drawing. Heights are without the margins.
struct PageRules
{
    int        width         = 1600;      //!< The strip's, without the margins.
    int        marginsAcross = 0;         //!< Left and right together,
    int        marginsDown   = 0;         //!< top and bottom together.
    int        target        = 7680;      //!< The height to aim at.
    int        longestSide   = 16384;     //!< The drawing program's limits, margins included: a side,
    double     megapixels    = 134.0;     //!< and the whole canvas, in millions of pixels.
    double     gapChange     = 0.05;      //!< How much a page's gaps may change, for it to be of a size there is.
    int        endGap        = 480;       //!< Below the chapter's last panel, to its end: at least so much, but where the limits do not let it.
    QList<int> sizes;                     //!< The heights there are canvas profiles for.

    //! The tallest page the limits let through; 0 when none is.
    [[nodiscard]] int tallest() const;
};

//! A page of the storyboard: a page-box with panels.
struct Page
{
    int                   box    = -1;    //!< In the script.
    int                   first  = -1;    //!< Its panels, the numbers of the first and the last.
    int                   last   = -1;
    double                lowest = 0.0;   //!< The lowest edge of its panels and those before, in widths of the strip.
    std::optional<double> top;            //!< Where it begins: the page before's end, none while that is not cut.
    std::optional<double> bottom;         //!< Where it ends; none while it is not cut.

    //! How tall it is on a strip @p width pixels wide; none while either end is not cut.
    [[nodiscard]] std::optional<int> height(int width) const;
};

//! The script's page-boxes with panels, on the strip.
[[nodiscard]] QList<Page> pagesOf(const Script::Document& script);

//! What cutIntoPages() did, or why it did not.
struct Cut
{
    QList<int>          heights;       //!< The pages', in order, those kept among them.
    QList<int>          newSizes;      //!< Those there is no profile for.
    double              gapChange = 0.0;   //!< The most a gap was changed by, as a share of it.
    std::pair<int, int> stuck{-1, -1};     //!< Nothing was cut: these panels stand too close together for a page to hold.

    [[nodiscard]] bool done() const { return stuck.first < 0; }
};

//! The PSD made of @p page to draw on, under the workspace's `templates` folder; empty for none, and for a path that
//! leads out of it.
[[nodiscard]] QString templateOf(const Script::Page& page);
void setTemplate(Script::Page& page, const QString& path);   //!< Empty: none.
//! Whether @p page stands for a page of the strip: it is drawn, at the height it had.
[[nodiscard]] bool isDrawn(const Script::Page& page);
/**
 * \brief Which of @p script's pages (pagesOf()) a cut leaves as they are: those drawn, and those cut that have a PSD to draw
 *        on, but for page @p from and all after it.
 */
[[nodiscard]] QList<bool> staysOf(const Script::Document& script, std::optional<int> from = std::nullopt);
//! The first panel past the line that ends page @p page (of pagesOf()), so that the line goes through it; -1 for none.
[[nodiscard]] int panelAcross(const Script::Document& script, int page);

/**
 * \brief Cuts @p script's storyboard into pages by @p rules: as near the target height as the gaps allow, of sizes there
 *        are where they serve, a page's gaps changed together by up to PageRules::gapChange for that.
 *
 * The panels of the page-boxes are dealt to the new pages in their order. One that stays (staysOf(), with @p from) keeps
 * its panels and its height, and what stands between two such is cut anew. The script is left as it was when it cannot be
 * (Cut::stuck). The last page may end in empty room.
 * Every cut begins from the gaps the author gave (Script::k_ownGap), so cutting what is cut changes nothing.
 */
Cut cutIntoPages(Script::Document& script, const PageRules& rules, std::optional<int> from = std::nullopt);

//! Moves the end of the page of page-box @p box by @p by widths, within the gap it is in.
void moveCut(Script::Document& script, int box, double by);
//! How far moveCut() may move that end, up and down; none for one that is not cut, or is the top or the end of a drawn page.
[[nodiscard]] std::optional<std::pair<double, double>> cutReach(const Script::Document& script, int box);

//! Where the panel that text-box @p text of page-box @p box is said in stands on its page, in fractions of the page; null
//! when it is said in none, or the page is not cut.
[[nodiscard]] QRectF frameOnPage(const Script::Document& script, int box, int text);

//! Takes the cuts away, but for those a drawn page begins and ends at: its height is the drawing's. The page-boxes stay, and
//! the gaps are the author's again.
void removeCuts(Script::Document& script);

}  // namespace Storyboard
