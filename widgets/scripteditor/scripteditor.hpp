#pragma once

#include "scriptfile.hpp"
#include "stripdiff.hpp"

#include <QList>
#include <QStringList>
#include <QWidget>

#include <utility>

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

    //! What a diff says of one text-box: a badge, and an arrow when the arrow's tooltip is not empty.
    struct Mark
    {
        QString badge;
        QString arrow;
    };

    /**
     * \brief Marks each text-box (as the script's page-boxes and text-boxes; none where the lists fall short) and,
     *        when @p headers has one per page-box, heads each with its own line. Kept until the next setScript().
     */
    void setMarks(const QList<QList<Mark>>& marks, const QStringList& headers = {});

    //! A side that shows a file: its text is read, nothing is added, moved, deleted or typed.
    void setReadOnly(bool readOnly);

    //! While a diff is open, *Import…* and *Export a copy…* are hidden: they wait for it to end.
    void setInDiff(bool inDiff);

    [[nodiscard]] QScrollArea* scrollArea() const { return m_scroll; }

    //! Where page-box @p page stands in the scrolled content: its top and its height.
    [[nodiscard]] std::pair<int, int> pageSpan(int page) const;

signals:
    //! The author changed the script into @p script; @p undoText names the step.
    void edited(const Script::Document& script, const QString& undoText);
    //! The author asked for a script for a project that has none.
    void createRequested();
    //! The author asked to read a file into the script.
    void importRequested();
    //! The author asked for a copy of the script outside the workspace.
    void exportRequested();
    //! The arrow of text-box @p text of page-box @p page was clicked.
    void arrowClicked(int page, int text);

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
    [[nodiscard]] QString  headerOf(const Script::PageState& state) const;
    [[nodiscard]] QMenu*   pageMenu(int page, QWidget* parent);
    [[nodiscard]] QMenu*   textMenu(int page, int text, QWidget* parent);
    void                   addText(int page, int before);
    void                   startDrag(const Spot& dragged, QWidget* box);
    //! Where the dragged box would be dropped at @p y (in the content's coordinates), and the line that shows it.
    //! A page-box lands before a page-box (Spot::page; the count for last); a text-box, before a text-box of a
    //! page-box (Spot::text; the page-box's text count for last).
    [[nodiscard]] Spot dropAt(int y, QRect* line) const;
    //! Handles @p event if it is a box of this editor dragged over @p target (the content, or a text over it).
    [[nodiscard]] bool dragEvent(QWidget* target, QEvent* event);

    Script::Document        m_script;
    Script::Strip           m_strip;
    QStringList             m_fileNames;
    bool                    m_exists   = false;
    bool                    m_readOnly = false;
    bool                    m_inDiff   = false;
    QList<QList<Mark>>      m_marks;
    QStringList             m_headers;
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
    QWidget*                m_dropLine = nullptr;
    Spot                    m_dragged;
    Spot                    m_focusAfter;   //!< The text-box given the focus once shown: one just added.
};

}  // namespace ScriptEdit
