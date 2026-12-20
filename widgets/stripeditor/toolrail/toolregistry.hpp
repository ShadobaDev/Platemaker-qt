#ifndef STRIPEDIT_TOOLREGISTRY_HPP
#define STRIPEDIT_TOOLREGISTRY_HPP

#include <optional>

#include <QList>
#include <QString>

#include "composition.hpp"
#include "properties/propertygroup.hpp"

namespace StripEdit {

/**
 * \brief What a tool does to the canvas. There are exactly these, and every tool is one of them.
 *
 * Selecting, moving and dragging a handle are **not** here: they are what the canvas does under every
 * tool, so no tool grants them. `Select` is the default state rather than a tool that permits anything.
 */
enum class ToolKind {
    Select,   //!< The default state: a drag on the bare strip draws a rubber band over what it covers.
    Pan,      //!< A drag on the bare strip scrolls the view. The left button belongs to the viewport.
    Create,   //!< A drag on empty strip places an object.
    Grade,    //!< Edits the selected object's colour; picked with nothing selected, it takes the strip.
    Sample,   //!< A press reads the canvas instead of changing it — the eyedropper.
    Apply,    //!< A press spends the colour pair on the object it lands on.
    Paint,    //!< Draws on the selected mask (MaskGesture). Moves nothing.
};

//! `Paint` only: which mask tool, so which of the mask tools' options show (MaskToolOptions).
enum class MaskTool {
    Brush,   //!< A round brush's track.
    Shape,   //!< A rectangle or an ellipse, dragged.
    Lasso,   //!< An outline, freehand or a corner per click.
    Wand,    //!< A click: the page's pixels of one colour round it.
};

/**
 * \brief Which rail a tool is on. Common: always, on COMMON TOOLS. Any other: on SPECIALIZED TOOLS, only while the
 *        selection calls for that set (a mask selected: Mask). A multi-selection calls for none.
 */
enum class ToolSet {
    Common,
    Mask,   //!< The tools that draw on a mask: shown while one mask is selected (ObjectController::canPaintMask()).
};

//! `Create` only: what a placement puts down.
enum class Places {
    Options,      //!< What TOOL OPTIONS describes: a balloon, lettering, or a picture.
    MaskObject,   //!< A mask object (maskObject()).
    Censor,       //!< A censor, of the Censor tool's options.
};

/**
 * \brief The cursor a tool asks for. `Inherit` means "whatever this tool shows over the bare strip".
 *
 * A style rather than a `QCursor`, so the table stays data: what a style is drawn as belongs to
 * `cursors.cpp`, which is also where a generated tool-glyph cursor will come from.
 */
enum class CursorStyle {
    Arrow,
    Hand,
    Cross,
    Move,
    Inherit,
    None,   //!< No pointer: the tool draws its own on the strip, as the Mask brush its ring.
};

/**
 * \brief One entry on the tool rail — a composition, because a tool is stateless.
 *
 * What the editor asks of a tool is a name, an icon, a tooltip, what it does to the canvas and which
 * tool-options page it shows. That is data, so the framework is a table rather than a class hierarchy:
 * a composition cannot grow a per-tool copy of the document by accident, and adding a tool cannot mean
 * editing the rail, the options stack, the drag mode and two panels one at a time.
 *
 * The day a tool needs behaviour of its own — the eyedropper's press on the canvas is the first — this
 * record gains one hook. It does not become a class per button.
 */
struct Tool
{
    QString  id;                 //!< Stable name: `setTool()`, settings, tests. Never shown.
    QString  icon;               //!< Resource path to the rail button's glyph.
    //! What the rail calls it, untranslated: a static table is built once, and a language change must
    //! not freeze into it. A name, not a sentence — the sentence is below.
    const char* name = nullptr;
    /**
     * \brief One sentence: what a press or a drag with this tool does. Untranslated, as above.
     *
     * **A tool with no options page shows this in TOOL OPTIONS**, because an empty options panel reads as
     * *nothing is armed* — which is how a tool gets picked by accident and the artist then looks for the
     * fault somewhere else entirely. It is also the second half of the rail button's tooltip, so the sentence
     * is written once rather than once per place it is read; `toolTooltip()` joins the two.
     */
    const char* hint = nullptr;
    ToolKind kind = ToolKind::Select;   //!< What a press or a drag does to the canvas.
    //! `Create` only: the shape a placement gets. No value leaves the choice to the shape tiles in TOOL
    //! OPTIONS, which is the Bubble tool; `Shape::None` is the Text tool, letters with no balloon.
    std::optional<ShapeProperties::Kind> shape;
    //! Which tool-options page: empty for none, `grade`, `bubble` (what the next balloon or lettering
    //! will be) or `artwork` (which picture the next placement puts down).
    QString optionsPage;

    //! Over the bare strip. `Hand` is what `ScrollHandDrag` writes anyway, so the two agree.
    CursorStyle cursor = CursorStyle::Arrow;
    //! Over an object's body. `Inherit` keeps the one above — a tool that acts on objects usually should.
    CursorStyle cursorOnObject = CursorStyle::Inherit;
    /**
     * `bubble` page only: **the map** — which of OBJECT STATE's rows this tool's options show. The rest of
     * the next object comes from the preset picked, or the default, untouched. The preset picker is on the
     * page for every tool that has it, so it is not a row.
     */
    QList<Row> optionRows;
    /**
     * `Create` only: what it places. A mask object's or a censor's drag starts on an object too, as each is drawn over
     * what it acts on.
     */
    Places places = Places::Options;
    MaskTool maskTool = MaskTool::Brush;   //!< `Paint` only.
    ToolSet  set      = ToolSet::Common;   //!< Which rail, and when it shows.
};

//! Every tool the rail offers, in rail order. **A tool that reuses an existing ToolKind and options page
//! is one row here and nothing else**; a new page or kind reaches the Editor too (docs/SPECIFICATION.md).
[[nodiscard]] const QList<Tool>& tools();

//! What to call the tool, translated.
[[nodiscard]] QString toolName(const Tool& t);

//! Its sentence, translated; empty when the row carries none.
[[nodiscard]] QString toolHint(const Tool& t);

//! The rail button's tooltip: the name, and the sentence after it when there is one.
[[nodiscard]] QString toolTooltip(const Tool& t);

//! Whether @p t stays on the rail while the strip is compared with the script: what reads or paints the strip, never
//! what creates, grades or draws a mask.
[[nodiscard]] bool inBasicRail(const Tool& t);

//! The tool with @p id, or nullptr if there is none.
[[nodiscard]] const Tool* toolById(const QString& id);

//! Its position in tools() — the rail button's id — or -1.
[[nodiscard]] int toolIndex(const QString& id);

}  // namespace StripEdit

#endif // STRIPEDIT_TOOLREGISTRY_HPP
