#pragma once

#include "scriptfile.hpp"
#include "stripdiff.hpp"

#include <QList>
#include <QStringList>
#include <QWidget>

#include <utility>

class QDropEvent;
class QMenu;
class QPushButton;
class QScrollArea;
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
 * Page-boxes and text-boxes are added and deleted from their ⋮ menu (or a right click), and dragged by their
 * handle. A bound page-box is neither dragged nor deleted: it stands for its strip page, which is always in the
 * script in the strip's order (Script::follow()). Its text-boxes are, as any.
 *
 * In a diff it is either side: the script, or a file read only, whose text-boxes are dragged onto the script's
 * page-boxes or copied there (*Copy to…*); what that does is the owner's.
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
    };

    //! What the other side has and no text-box here: shown greyed in page-box @p page, before its text-box @p before.
    struct Absent
    {
        int     page   = -1;
        int     before = 0;
        QString text;
    };

    /**
     * \brief Marks each text-box (as the script's page-boxes and text-boxes; none where the lists fall short), shows
     *        @p absent, and, when @p headers has one per page-box, heads each with its own line. Kept until the next
     *        setScript().
     */
    void setMarks(const QList<QList<Mark>>& marks, const QStringList& headers = {}, const QList<Absent>& absent = {});

    //! A side that shows a file: its text is read, nothing is added, moved, deleted or typed.
    void setReadOnly(bool readOnly);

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
    [[nodiscard]] QString pageTitle(int page) const { return m_pageTitles.value(page); }

signals:
    //! The author changed the script into @p script; @p undoText names the step.
    void edited(const Script::Document& script, const QString& undoText);
    //! The author asked for a script for a project that has none.
    void createRequested();
    //! The author asked to read a file into the script.
    void importRequested();
    //! The author asked for a copy of the script outside the workspace.
    void exportRequested();
    //! An arrow of text-box @p text of page-box @p page was clicked: → (@p right) or ←.
    void arrowClicked(int page, int text, bool right);
    //! The → of absent text @p absent (in setMarks()' list) was clicked, or (@p keepOut) its *Keep out of the script*.
    void absentClicked(int absent, bool keepOut);
    //! On a side that shows a file: *Copy to…* on text-box @p text of page-box @p page.
    void copyRequested(int page, int text);
    //! Text-box @p text of page-box @p page of the other side was dropped onto this side's page-box @p onto.
    void textDropped(int page, int text, int onto);

private:
    struct Field
    {
        int        page = -1;
        int        text = -1;
        QTextEdit* edit = nullptr;
    };

    //! A page-box or a text-box being dragged (text -1 for a page-box), or a place it would be dropped.
    struct Spot
    {
        int page = -1;
        int text = -1;
    };

    bool eventFilter(QObject* watched, QEvent* event) override;
    void rebuild();
    //! Says what was typed, if anything was.
    void commit();
    //! Says the script changed as @p undoText names, and shows it.
    void changed(const QString& undoText);
    [[nodiscard]] QWidget* pageBox(int page, const Script::PageState& state);
    [[nodiscard]] QWidget* textBox(int page, int text);
    [[nodiscard]] QWidget* absentBox(int absent);
    [[nodiscard]] QString  headerOf(const Script::PageState& state) const;
    [[nodiscard]] QMenu*   pageMenu(int page, QWidget* parent);
    [[nodiscard]] QMenu*   textMenu(int page, int text, QWidget* parent);
    void                   addText(int page, int before);
    void                   startDrag(const Spot& dragged, QWidget* box);
    //! Drags text-box @p text of page-box @p page out to the other side.
    void                   startTake(int page, int text, QWidget* box);
    //! The page-box under @p y (in the content's coordinates): the last one starting above it.
    [[nodiscard]] int      pageAt(int y) const;
    //! Where the dragged box would be dropped at @p y (in the content's coordinates), and the line that shows it.
    //! A page-box lands before a page-box (Spot::page; the count for last); a text-box, before a text-box of a
    //! page-box (Spot::text; the page-box's text count for last).
    [[nodiscard]] Spot dropAt(int y, QRect* line) const;
    //! Handles @p event if it is a box of this editor, or of the other side, dragged over @p target (the content, or a
    //! text over it).
    [[nodiscard]] bool dragEvent(QWidget* target, QEvent* event);
    //! dragEvent() for a text-box of the other side: onto the page-box under it, which textDropped() names.
    bool takeEvent(QWidget* target, QDropEvent* drop);

    Script::Document        m_script;
    Script::Strip           m_strip;
    QStringList             m_fileNames;
    bool                    m_exists   = false;
    bool                    m_readOnly = false;
    bool                    m_inDiff   = false;
    bool                    m_differencesOnly = false;
    QList<QList<Mark>>      m_marks;
    QStringList             m_headers;
    QList<Absent>           m_absent;
    QList<QWidget*>         m_absentBoxes;   //!< As m_absent: each one's row, once shown.
    QWidget*                m_bar      = nullptr;
    QScrollArea*            m_scroll  = nullptr;
    QPushButton*            m_import  = nullptr;
    QPushButton*            m_export  = nullptr;
    QWidget*                m_content = nullptr;
    QVBoxLayout*            m_layout  = nullptr;
    QTimer*                 m_idle    = nullptr;   //!< A pause in typing says it.
    QList<Field>            m_fields;
    QList<QWidget*>         m_pageBoxes;   //!< As the script's page-boxes.
    QList<QList<QWidget*>>  m_textBoxes;   //!< As each page-box's text-boxes.
    QList<QWidget*>         m_pageEnds;    //!< Each page-box's last row: a text-box dropped last stands above it.
    QStringList             m_pageTitles;  //!< Each page-box's header.
    QWidget*                m_dropLine = nullptr;
    Spot                    m_dragged;
    Spot                    m_focusAfter;   //!< The text-box given the focus once shown: one just added.
};

}  // namespace ScriptEdit
