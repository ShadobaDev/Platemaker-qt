#pragma once

#include "scriptfile.hpp"
#include "stripdiff.hpp"

#include <QColor>
#include <QList>
#include <QStringList>
#include <QWidget>

#include <functional>
#include <utility>

class QDropEvent;
class QHBoxLayout;
class QKeyEvent;
class QMenu;
class QMimeData;
class QPushButton;
class QScrollArea;
class QSpacerItem;
class QTextEdit;
class QTimer;
class QVBoxLayout;

/**
 * \brief The script editor: a chapter's manuscript as page-boxes of text-boxes, the text edited in place.
 *
 * It shows a script it is given and says when the author changed it; keeping the script, its file and its history
 * is the main window's. Each page-box says which strip page it stands for (bound, lined up by order, waiting for a
 * removed page, or with no page yet); a text-box shows its speaker and whether it carries a comment, never its id.
 *
 * A panel (Script::Text::panel) is one of the text-boxes, numbered through the chapter and set apart by its ground: what
 * it shows is typed in it, and it moves with the texts said in it.
 *
 * Page-boxes and text-boxes are added and deleted from their ⋮ menu (or a right click), and dragged by their
 * handle. A bound page-box is neither dragged nor deleted: it stands for its strip page, which is always in the
 * script in the strip's order (Script::follow()). Its text-boxes are, as any.
 *
 * In a diff it is either side: the script, or a file read only, whose text-boxes are dragged onto the script's
 * page-boxes or copied there (*Copy to…*); what that does is the owner's.
 *
 * What it is given is laid against what it shows, page-box by page-box: one whose boxes are the same keeps its
 * widgets, its texts and badges changed in place, so a text being typed in is never made anew; only a page-box whose
 * boxes changed is built again. Meanwhile what was in view stays where it stood.
 */
namespace ScriptEdit {

class Editor : public QWidget
{
    Q_OBJECT
public:
    explicit Editor(QWidget* parent = nullptr);

    /**
     * \brief Shows @p script against @p strip's pages (@p fileNames: each page's file name, for its header). A text
     *        being typed keeps its place: what was typed is said first (edited()). When the project has no script
     *        (@p exists false), only the way to create one is shown: a script is made on demand, never by looking.
     *        The marks stay until the next setMarks().
     */
    void setScript(const Script::Document& script, const Script::Strip& strip, const QStringList& fileNames,
                   bool exists);

    //! Whether the author is typing: a text has the focus, or what was typed is not said yet.
    [[nodiscard]] bool editing() const;

    /**
     * \brief What a diff says of one text-box: a badge (none: in step), and an arrow each way whose tooltip is not
     *        empty; an arrow points at the side it changes.
     */
    struct Mark
    {
        QString badge;
        QString left;    //!< The ← arrow's tooltip.
        QString right;   //!< The → arrow's tooltip.
        bool    drag = false;   //!< It may be dragged onto the other side's page-boxes (textDropped() there).
        //! Where its text says what the other side does not (Script::changedWords()), highlighted.
        QList<std::pair<qsizetype, qsizetype>> changed;

        [[nodiscard]] bool operator==(const Mark&) const = default;
    };

    //! What the other side has and no text-box here: shown greyed in page-box @p page, before its text-box @p before.
    struct Absent
    {
        int     page   = -1;
        int     before = 0;
        QString text;

        [[nodiscard]] bool operator==(const Absent&) const = default;
    };

    //! A page-box's own line: its title, and what a diff says of the whole page-box (its arrows, its drag).
    struct Header
    {
        QString title;
        Mark    mark;

        [[nodiscard]] bool operator==(const Header&) const = default;
    };

    /**
     * \brief Marks each text-box (as the script's page-boxes and text-boxes; none where the lists fall short), shows
     *        @p absent, and, when @p headers has one per page-box, heads each with its own line and mark. Kept until
     *        the next setMarks(): as many as the script given then has.
     */
    void setMarks(const QList<QList<Mark>>& marks, const QList<Header>& headers = {}, const QList<Absent>& absent = {});

    //! A side that shows a file: its text is read, nothing is added, moved, deleted or typed.
    void setReadOnly(bool readOnly);

    //! Beside the strip, where the boxes stand to be level with what they stand for there; none past a list.
    struct Levels
    {
        QList<int>        pages;    //!< Each page-box at least this tall: its strip page's height as shown.
        QList<QList<int>> texts;    //!< Each text-box's top below its page-box's top: its object's below its page's.
        QList<int>        absent;   //!< Each absent text's top likewise, by its index in setMarks()' list.
        //! Above each page-box (one more: below the last), the heights of the other side's page-boxes that stand
        //! there alone: empty room for each, with its gap, so the pairs around them stand level.
        QList<QList<int>> rooms;

        [[nodiscard]] bool operator==(const Levels&) const = default;
    };

    /**
     * \brief Beside the strip: each page-box at least as tall as its strip page, so the two scroll level, and each box
     *        in it level with its object where the boxes above leave room (Diff::levelled()). None given: each
     *        page-box as tall as its texts, stacked.
     */
    void setLevels(const Levels& levels);
    //! Page-box @p page's height as its texts make it at its width now, whatever setLevels() asks of it.
    [[nodiscard]] int naturalHeight(int page) const;

    //! Text-boxes @p texts (page-box, text-box) light up in @p colour and fade out, framed in it for @p frameMs (0:
    //! no frame); the first is brought into view. What changed, shown to the author as it happens (an assistant's write).
    void flash(const QList<std::pair<int, int>>& texts, const QColor& colour, int frameMs);

    //! Marks text-boxes @p texts (page-box, text-box) as selected: what is selected on the strip is theirs. Kept until
    //! the next call, as many as the script then has.
    void setSelected(const QList<std::pair<int, int>>& texts);

    //! Brings text-box @p text of page-box @p page into view, and with @p type puts the caret in it.
    void reveal(int page, int text, bool type);

    //! The ← (or → when @p right) of text-box @p text of page-box @p page, if it has that arrow: as a click on it.
    void pressArrow(int page, int text, bool right);

    //! While a diff is open, *Import…* and *Export a copy…* are hidden: they wait for it to end.
    void setInDiff(bool inDiff);

    //! *Differences only:* a text-box marked in step (an empty badge) is hidden, from the next setMarks() on.
    void setDifferencesOnly(bool only) { m_differencesOnly = only; }

    [[nodiscard]] QScrollArea* scrollArea() const { return m_scroll; }

    //! Where page-box @p page stands in the scrolled content: its top and its height.
    [[nodiscard]] std::pair<int, int> pageSpan(int page) const;
    //! Where text-box @p text of page-box @p page stands in the scrolled content: its top and its height.
    [[nodiscard]] std::pair<int, int> textSpan(int page, int text) const;
    //! Where absent text @p absent (in setMarks()' list) stands in the scrolled content: its top and its height.
    [[nodiscard]] std::pair<int, int> absentSpan(int absent) const;
    //! What page-box @p page's header says.
    [[nodiscard]] QString pageTitle(int page) const { return m_pages.value(page).look.title; }
    //! The box a drag from a script editor carries (@p data its MIME data): its page-box and text-box, the text-box -1
    //! for a page-box; both -1 for no such drag.
    [[nodiscard]] static std::pair<int, int> draggedBox(const QMimeData* data);

signals:
    //! The author changed the script into @p script; @p undoText names the step.
    void edited(const Script::Document& script, const QString& undoText);
    //! The author asked for a script for a project that has none.
    void createRequested();
    //! The author asked to read a file into the script.
    void importRequested();
    //! The author asked for a copy of the script outside the workspace.
    void exportRequested();
    //! An arrow of text-box @p text of page-box @p page was clicked: → (@p right) or ←; @p text -1: the page-box's own.
    void arrowClicked(int page, int text, bool right);
    //! The → of absent text @p absent (in setMarks()' list) was clicked, or (@p keepOut) its *Keep out of the script*.
    void absentClicked(int absent, bool keepOut);
    //! On a side that shows a file: *Copy to…* on text-box @p text of page-box @p page.
    void copyRequested(int page, int text);
    //! On a side that shows a file: *Merge into page…* on page-box @p page.
    void mergeRequested(int page);
    //! Text-box @p text of page-box @p page of the other side was dropped onto this side's page-box @p onto, before
    //! its text-box @p before (the count for last); @p text -1: that page-box itself, dropped before this side's
    //! page-box @p onto (the count for last).
    void textDropped(int page, int text, int onto, int before);
    //! Page-box @p page of the other side was dropped onto the middle of this side's page-box @p onto: the two are to be one.
    void pageDropped(int page, int onto);
    //! The text of text-box @p text of page-box @p page got the focus: the author is at it.
    void textFocused(int page, int text);
    //! The pointer came onto text-box @p text of page-box @p page; both -1: it left.
    void textHovered(int page, int text);
    //! The pointer came onto absent text @p absent (in setMarks()' list); -1: it left.
    void absentHovered(int absent);
    //! Its boxes were laid out again (moved or resized, the whole height the same or not): what is drawn beside them
    //! follows. Once for every burst of changes.
    void laidOut();

private:
    //! What a text-box's badge row shows: when it changes, the row is made anew; the text below it stays.
    struct TextLook
    {
        Mark        mark;
        bool        marked   = false;   //!< The marks reach it.
        int         panel    = 0;       //!< A panel's number in the chapter, from 1; 0 for a text.
        QString     speaker;
        QColor      colour;   //!< The speaker's: by their place among the chapter's, so it moves when they do.
        QStringList comments;
        bool        excluded = false;   //!< Kept out of the script: no text to edit.

        [[nodiscard]] bool operator==(const TextLook&) const = default;
    };

    //! What a page-box's own widgets show: when it changes, the page-box is made anew.
    struct PageLook
    {
        QString                     title;
        Mark                        mark;             //!< What a diff says of the whole page-box.
        bool                        dimmed = false;   //!< Its header greyed: it stands for no page for sure.
        bool                        grip   = false;   //!< It may be dragged to another place.
        QStringList                 comments;
        QList<bool>                 excluded;         //!< Its text-boxes, each kept out of the script or not.
        QList<bool>                 panels;           //!< Its text-boxes, each a panel or not.
        QList<std::pair<int, Absent>> absent;         //!< What the other side has alone in it, by its index.

        [[nodiscard]] bool operator==(const PageLook&) const = default;
    };

    struct TextView
    {
        QWidget*   box    = nullptr;
        QWidget*   badges = nullptr;   //!< Its badge row.
        QWidget*   notes  = nullptr;   //!< Its comments, under its text.
        QTextEdit* edit   = nullptr;   //!< None when kept out of the script.
        TextLook   look;
    };

    struct PageView
    {
        QWidget*                        box = nullptr;
        QWidget*                        end = nullptr;   //!< Its last row: a text-box dropped last stands above it.
        QWidget*                        notes = nullptr;   //!< Its comments, under its header.
        PageLook                        look;
        QList<TextView>                 texts;
        QList<std::pair<int, QWidget*>> absent;   //!< Each absent text's row, by its index in m_absent.
    };

    //! A page-box or a text-box being dragged (text -1 for a page-box), or a place it would be dropped.
    struct Spot
    {
        int page = -1;
        int text = -1;
    };

    //! A box in view, and how far below the top of the view it stood.
    struct Place
    {
        int page   = -1;
        int text   = -1;   //!< -1: the page-box itself.
        int offset = 0;
    };

    bool eventFilter(QObject* watched, QEvent* event) override;
    /**
     * \brief The keys of a text being typed in (@p watched): Ctrl+Enter a text-box after it, Alt+Enter a panel after
     *        it, Ctrl+Shift+Enter a page-box after its page-box, Tab / Shift+Tab the next / previous text, Esc disarms it, F2 its speaker.
     *        True when @p key is one of them; done only when @p act.
     */
    bool keyPressed(const QObject* watched, const QKeyEvent* key, bool act);
    //! Types in the text after (@p forward) or before text-box @p text of page-box @p page, the hidden ones skipped.
    void typeNext(int page, int text, bool forward);
    //! A page-box at @p before with one empty text-box, typed in: one undo step.
    void addWritingPage(int before);
    //! Lays what it is given against what it shows: rebuilds all only when what kind of content it shows changes.
    void refresh();
    //! Makes the content anew.
    void rebuild();
    //! Lays the script's page-boxes against those shown; says whether any widget was made anew or resized.
    bool reconcile();
    //! Updates page-box @p page's texts and badges in place; says whether any changed.
    bool updateTexts(int page);
    //! Remembers what is in view (unless a change still settling did); keepPlace() scrolls it back.
    void holdPlace();
    void keepPlace();
    //! Keeps the place until the new widgets have their heights; @p repaint holds the painting until then.
    void settle(bool repaint);
    //! Says what was typed, if anything was.
    void commit();
    //! Says the script changed as @p undoText names, and shows it.
    void changed(const QString& undoText);
    [[nodiscard]] PageLook pageLook(int page, const Script::PageState& state) const;
    [[nodiscard]] TextLook textLook(int page, int text) const;
    [[nodiscard]] PageView pageBox(int page, const PageLook& look);
    //! No room at the content's sides in a diff, so the page-boxes meet the gutter; the style's alone.
    void                   fitMargins();
    //! Puts Levels::rooms among the page-boxes, the ones there before taken out.
    void                   placeRooms();
    //! Frames the text-boxes setSelected() names in the highlight colour, the others plainly; the one being typed in
    //! with a highlighted left edge.
    void                   showSelected();
    //! Gives page-box @p page's boxes their levels (setLevels()).
    void                   level(const PageView& view, int page) const;
    [[nodiscard]] TextView textBox(int page, int text);
    [[nodiscard]] QWidget* badgeRow(int page, int text, const TextLook& look);
    [[nodiscard]] QWidget* absentBox(int absent);
    //! The text-box hidden by *Differences only*.
    [[nodiscard]] bool     hiddenBy(const TextLook& look) const;
    [[nodiscard]] QString  headerOf(const Script::PageState& state) const;
    [[nodiscard]] QMenu*   pageMenu(int page, QWidget* parent);
    [[nodiscard]] QMenu*   textMenu(int page, int text, QWidget* parent);
    void                   addText(int page, int before);
    //! A panel before text-box @p before, typed in: the texts from there to the next panel are then said in it.
    void                   addPanel(int page, int before);
    //! Makes text-box @p text's badge row and comments anew for @p look.
    void                   renewBadges(int page, int text, const TextLook& look);
    //! Puts a field in place of text-box @p text's speaker chip: the chapter's names offered, any typed.
    void                   editSpeaker(int page, int text);
    //! Text-box @p text's speaker is @p name (trimmed; empty, none): one undo step, or nothing when it already was.
    void                   setSpeaker(int page, int text, const QString& name);
    //! Says a comment of the entries it names: Script::setComment(), one undo step when they changed.
    using CommentSetter = std::function<bool(qsizetype nth, const QString& value)>;
    [[nodiscard]] CommentSetter commentSetter(std::function<Script::Entries&()> entries);
    [[nodiscard]] CommentSetter pageComments(int page);
    [[nodiscard]] CommentSetter textComments(int page, int text);
    //! @p comments, each a note edited in place; hidden when there are none.
    [[nodiscard]] QWidget* notes(const QStringList& comments, const CommentSetter& set);
    [[nodiscard]] QWidget* note(qsizetype nth, const QString& comment, const CommentSetter& set);
    //! Adds an empty note to @p notes, the comment @p nth to come, and types in it: said once the focus leaves it.
    void                   addNote(QWidget* notes, qsizetype nth, const CommentSetter& set);
    //! A panel goes alone: its texts are then said in the one above.
    void                   deleteText(int page, int text);
    //! Script::stepText(), the text then typed in.
    void                   stepText(int page, int text, bool down);
    void                   addPage(int before);
    void                   deletePage(int page);
    //! Moves page-box @p page one place @p down or up.
    void                   stepPage(int page, bool down);
    void                   startDrag(const Spot& dragged, QWidget* box);
    //! Adds to @p row what @p mark says of text-box @p text of page-box @p page (-1: the page-box).
    void                   addMark(QHBoxLayout* row, const Mark& mark, int page, int text);
    //! Drags text-box @p text of page-box @p page out to the other side; @p text -1: the page-box itself.
    void                   startTake(int page, int text, QWidget* box);
    //! The page-box under @p y (in the content's coordinates): the last one starting above it.
    [[nodiscard]] int      pageAt(int y) const;
    //! Where the dragged box would be dropped at @p y (in the content's coordinates), and the line that shows it.
    //! A page-box lands before a page-box (Spot::page; the count for last); a text-box, before a text-box of a
    //! page-box (Spot::text; the page-box's text count for last). @p pageBox: the box dragged is a page-box.
    [[nodiscard]] Spot dropAt(int y, QRect* line, bool pageBox) const;
    //! The page-box whose middle half is at @p y (in the content's coordinates), or -1: nearer its edges a drop is between page-boxes.
    [[nodiscard]] int middleAt(int y) const;
    //! Marks page-box @p page as what a drop goes into, by a bar at its side.
    void markInto(int page);
    //! The empty bound page-box at @p y the page-box being dragged may be bound to (dropped on its middle), or -1.
    [[nodiscard]] int bindTarget(int y) const;
    //! Handles @p event if it is a box of this editor, or of the other side, dragged over @p target (the content, or a
    //! text over it).
    [[nodiscard]] bool dragEvent(QWidget* target, QEvent* event);
    //! dragEvent() for a box of the other side: where it would land, which textDropped() names.
    bool takeEvent(QWidget* target, QDropEvent* drop);
    //! A drag held at @p drop over @p target near the view's top or bottom scrolls it; elsewhere, or with no @p drop
    //! (the drag left or ended), it stops.
    void scrollWhileDragging(const QWidget* target, const QDropEvent* drop);

    Script::Document        m_script;
    Script::Strip           m_strip;
    QStringList             m_fileNames;
    bool                    m_exists   = false;
    bool                    m_readOnly = false;
    bool                    m_inDiff   = false;
    bool                    m_differencesOnly = false;
    QList<QList<Mark>>      m_marks;
    QStringList             m_chapterComments;   //!< The ones shown above the page-boxes.
    QWidget*                m_chapterNotes = nullptr;
    QStringList             m_speakers;   //!< The script's speakers, alphabetical: their places give their colours.
    QList<Header>           m_headers;
    QList<Absent>           m_absent;
    Levels                  m_levels;   //!< setLevels().
    QList<std::pair<int, int>> m_selected;   //!< setSelected().
    QWidget*                m_bar      = nullptr;
    QScrollArea*            m_scroll  = nullptr;
    QPushButton*            m_import  = nullptr;
    QPushButton*            m_export  = nullptr;
    QWidget*                m_content = nullptr;
    QVBoxLayout*            m_layout  = nullptr;
    QTimer*                 m_idle    = nullptr;   //!< A pause in typing says it.
    QTimer*                 m_dragScroll = nullptr;   //!< Scrolls the view while a drag is held near its edge.
    int                     m_dragStep   = 0;         //!< How far it scrolls per tick (Diff::edgeScroll()).
    QList<PageView>         m_pages;   //!< As the script's page-boxes, when shown.
    QList<QSpacerItem*>     m_rooms;   //!< Levels::rooms, in m_layout.
    bool                    m_laidOutDue = false;   //!< laidOut() is on its way.
    bool                    m_paged = false;   //!< The content shows page-boxes (not *Create script* or *Add page*).
    QWidget*                m_dropLine = nullptr;
    Spot                    m_dragged;
    Spot                    m_focusAfter;   //!< The text-box given the focus once shown: one just added.
    Place                   m_place;   //!< What stays in view while new widgets take their heights.
};

}  // namespace ScriptEdit
