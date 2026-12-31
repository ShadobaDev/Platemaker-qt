#include "scripteditor.hpp"
#include "placename.hpp"

#include "diffview.hpp"
#include "scrollsync.hpp"
#include "typedtext.hpp"
#include "barbutton.hpp"
#include "flash.hpp"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QColor>
#include <QComboBox>
#include <QCompleter>
#include <QCursor>
#include <QDrag>
#include <QDropEvent>
#include <QEvent>
#include <QFocusEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLayout>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QShortcut>
#include <QStyle>
#include <QTextCursor>
#include <QTextEdit>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <functional>
#include <memory>
#include <optional>
#include <tuple>
#include <utility>

namespace ScriptEdit {

namespace {

//! A pause this long in typing says what was typed, so an undo step is a train of thought, not a keystroke.
constexpr int k_typingPauseMs = 800;

//! How much of a page-box's first line a menu shows.
constexpr int k_commentPreview = 40;

//! Keys while writing in a text, as the menus show them: a new text-box after it, a new panel, its speaker. Shown as
//! Enter, the key's name on the keyboard, which Qt gives Key_Enter (Key_Return it calls Return); keyPressed() takes
//! both.
const QKeySequence k_addTextKey(Qt::CTRL | Qt::Key_Enter), k_addPanelKey(Qt::ALT | Qt::Key_Enter),
    k_speakerKey(Qt::Key_F2);

//! @p tip with @p key after it, as a tooltip says a shortcut.
QString withKey(const QString& tip, const QKeySequence& key)
{
    return QStringLiteral("%1 (%2)").arg(tip, key.toString(QKeySequence::NativeText));
}

//! The drag's own data: a box of this editor, which nothing else accepts.
constexpr QLatin1StringView k_boxMime{"application/x-platemaker-script-box"};

//! The words of @p edit's text that the other side does not say, highlighted as the gutter colours a text that
//! differs; the text itself untouched.
void highlightChanged(QTextEdit* edit, const QList<std::pair<qsizetype, qsizetype>>& changed)
{
    QList<QTextEdit::ExtraSelection> marked;
    for (const auto& [from, length] : changed) {
        QTextEdit::ExtraSelection s;
        s.cursor = QTextCursor(edit->document());
        s.cursor.setPosition(int(from));
        s.cursor.setPosition(int(from + length), QTextCursor::KeepAnchor);
        s.format.setBackground(Diff::View::Link::colourOf(Diff::View::Link::State::Differs));
        marked << s;
    }
    edit->setExtraSelections(marked);
}

//! A text-box of a diff's other side dragged out to be taken: its page-box and place, as "page text".
constexpr QLatin1StringView k_takeMime{"application/x-platemaker-script-take"};

//! How thick the line showing where a dragged box would land is.
constexpr int k_dropLineWidth = 2;

//! A text-box framed as selected: a pixel wider than its plain frame, and rounded as the style rounds it (by eye).
//! The wider frame grows inward: a plain frame pads the difference, so selecting moves nothing.
constexpr int k_plainFrameWidth    = 1;
constexpr int k_selectedFrameWidth = 2;
constexpr int k_frameRadius        = 4;

//! The text-box being typed in: its left edge this thick, in the highlight colour.
constexpr int k_typingEdgeWidth = 4;

//! The room before a box's delete button: set apart from the buttons that add and move.
constexpr int k_deleteApart = 8;

//! A box's buttons: square, the app's size (barbutton.hpp), this far apart.
constexpr int k_buttonSpacing = 2;

//! Under the mouse, a button that adds is tinted green, delete red: what a click will do, seen before it. At rest
//! they are as plain as the rest, so many boxes stay quiet.
constexpr QLatin1StringView k_addTint{"#2e7d32"}, k_deleteTint{"#b71c1c"};
constexpr int k_buttonRadius = 4;   //!< Rounded as the style rounds a button (by eye).

//! A speaker's chip: a hue by the name's place among the chapter's speakers, dark enough under light letters.
constexpr int    k_hueCircle         = 360;
constexpr double k_goldenAngle       = 137.508;   //!< Each next hue this far round: far from all the ones before it.
constexpr int    k_speakerSaturation = 140;
constexpr int    k_speakerValue      = 125;
constexpr int k_chipRadius        = 4;
constexpr QLatin1StringView k_chipText{"#f2f2f2"};   //!< Its letters: near white, read on any of the hues.
constexpr int k_chipPadding       = 8;

//! The moves' glyphs, as the input tiles' (▲ ▼).
constexpr char16_t k_upGlyph   = 0x25B2;
constexpr char16_t k_downGlyph = 0x25BC;

//! The room between a text-box's frame and what it holds, and between its rows: a one-line text, one line tall.
constexpr int k_textBoxPadding = 4;

//! A drag held within this of the view's top or bottom scrolls it, at most this far per tick, a tick this often: a
//! page out of view is reached without the wheel, which the system's drag loop passes on slowly.
constexpr int k_dragScrollEdge   = 48;
constexpr int k_dragScrollFastest = 24;
constexpr int k_dragScrollTickMs = 16;

//! A page-box dropped on another binds to it within its middle part: the middle 1 - 2/this of its height.
constexpr int k_bindMiddleOf = 4;

//! The arrows of a diff, each pointing at the side it changes (← →).
constexpr char16_t k_leftArrow  = 0x2190;
constexpr char16_t k_rightArrow = 0x2192;

//! Where a comment's badge is cut short (…).
constexpr char16_t k_ellipsis = 0x2026;

QLabel* badge(const QString& text, const QString& tooltip = {})
{
    auto* label = new QLabel(text);
    label->setToolTip(tooltip);
    label->setTextFormat(Qt::PlainText);
    QFont font = label->font();
    font.setPointSizeF(font.pointSizeF() * 0.9);
    label->setFont(font);
    label->setForegroundRole(QPalette::PlaceholderText);
    return label;
}

//! The speakers @p script names, each once (case aside), in alphabetical order.
QStringList speakersOf(const Script::Document& script)
{
    QStringList names;
    for (const Script::Page& p : script.pages)
        for (const Script::Text& t : p.texts)
            if (const QString name = Script::valueOf(t.meta, Script::k_speaker);
                !name.isEmpty() && !names.contains(name, Qt::CaseInsensitive))
                names << name;
    names.sort(Qt::CaseInsensitive);
    return names;
}

//! The number of the panel at text-box @p text of page-box @p page among @p script's, from 1.
int panelNumber(const Script::Document& script, int page, int text)
{
    int number = 0;
    for (int p = 0; p <= page; ++p)
        for (int t = 0; t < script.pages[p].texts.size() && (p < page || t <= text); ++t)
            number += script.pages[p].texts[t].panel ? 1 : 0;
    return number;
}

//! The colour of the speaker in @p place of the chapter's: neighbours in the list are far apart on the wheel.
QColor speakerColour(qsizetype place)
{
    const int hue = int(std::fmod(double(place) * k_goldenAngle, k_hueCircle));
    return QColor::fromHsv(hue, k_speakerSaturation, k_speakerValue);
}

//! A speaker chip's look: @p name's colour behind light bold letters; a button lighter under the mouse.
//! A speaker chip's height: the field that edits it, so the text-box keeps its height when one takes the other's place.
int chipHeight()
{
    static const int height = [] {
        QComboBox field;
        field.setEditable(true);
        return field.sizeHint().height();
    }();
    return height;
}

QString chipStyle(const QColor& colour)
{
    return QStringLiteral("QLabel, QPushButton { background-color: %1; color: %3; font-weight: bold; border: none; "
                          "border-radius: %4px; padding: 1px %5px; } QPushButton:hover { background-color: %2; }")
        .arg(colour.name(), colour.lighter().name(), k_chipText)
        .arg(k_chipRadius)
        .arg(k_chipPadding);
}

//! A text kept out of the script: its words are not the script's.
bool keptOut(const Script::Text& text)
{
    return Script::valueOf(text.meta, Script::k_keptOut).compare(Script::k_yes, Qt::CaseInsensitive) == 0;
}

/**
 * \brief Drags a box from anywhere on it: a press that moves far enough starts the drag.
 *
 * On its text (watchText()), while not typed in, the press is the box's too: released without moving, it puts the
 * caret where it was, and the text is typed in from there. Once typed in, the text's mouse selects, as any text's.
 */
//! Says when the pointer comes onto @p box (true) and leaves it (false); moving onto one of its children is still on it.
class Hover : public QObject
{
public:
    Hover(QWidget* box, std::function<void(bool)> said) : QObject(box), m_said(std::move(said))
    {
        box->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject*, QEvent* event) override
    {
        if (event->type() == QEvent::Enter || event->type() == QEvent::Leave)
            m_said(event->type() == QEvent::Enter);
        return false;
    }

private:
    std::function<void(bool)> m_said;
};

class DragStart : public QObject
{
public:
    DragStart(QWidget* box, std::function<void()> start) : QObject(box), m_start(std::move(start))
    {
        box->installEventFilter(this);   // a press on its badges, which take none, reaches it
    }

    void watchText(QTextEdit* edit)
    {
        m_edit = edit;
        // A press would give it the focus before any filter sees the press, and the press would then select: the
        // focus comes from the click instead (eventFilter()), or from Tab.
        edit->setFocusPolicy(Qt::TabFocus);
        edit->viewport()->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        const bool onText = m_edit && watched == m_edit->viewport();
        if (onText && m_edit->hasFocus())
            return false;
        const auto type = event->type();
        if (type != QEvent::MouseButtonPress && type != QEvent::MouseMove && type != QEvent::MouseButtonRelease)
            return false;
        const auto* mouse = static_cast<QMouseEvent*>(event);
        const QPoint at    = mouse->globalPosition().toPoint();
        if (type == QEvent::MouseButtonPress) {
            if (mouse->button() != Qt::LeftButton)
                return false;
            m_pressed = at;
            return true;
        }
        if (!m_pressed)
            return false;
        if (type == QEvent::MouseMove) {
            if ((at - *m_pressed).manhattanLength() >= QApplication::startDragDistance()) {
                m_pressed.reset();
                m_start();
            }
            return true;
        }
        m_pressed.reset();   // released without a drag: a click
        if (onText) {
            m_edit->setFocus(Qt::MouseFocusReason);
            m_edit->setTextCursor(m_edit->cursorForPosition(mouse->position().toPoint()));
        }
        return true;
    }

private:
    std::function<void()> m_start;
    QTextEdit*            m_edit = nullptr;
    std::optional<QPoint> m_pressed;
};

using MenuMaker = std::function<QMenu*(QWidget*)>;

//! An entry of @p menu named @p name for the assistant's map, saying @p text and doing @p does.
template <class Does>
QAction* entry(QMenu* menu, const char* name, const QString& text, QObject* context, Does does)
{
    return named(menu->addAction(text, context, does), name);
}

//! The ⋮ button that opens the menu @p make makes, when clicked: so it shows the script as it is then.
QToolButton* menuButton(const QString& tooltip, const MenuMaker& make)
{
    auto* button = new QToolButton;
    button->setObjectName(QStringLiteral("more"));
    button->setIcon(QIcon(QStringLiteral(":/icons/more.svg")));
    button->setToolTip(tooltip);
    button->setAutoRaise(true);
    QObject::connect(button, &QToolButton::clicked, button, [button, make] {
        QMenu* menu = make(button);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->popup(button->mapToGlobal(QPoint(0, button->height())));
    });
    return button;
}

//! One of a box's buttons: its icon (in :/icons/script/) or else its glyph, what it says and does, and whether it may.
struct Button
{
    QString               name;   //!< Its object name.
    QString               icon;
    QChar                 glyph;
    QString               tooltip;
    std::function<void()> act;
    bool                  enabled = true;
};

/**
 * \brief A box's buttons, beside its ⋮: always shown, or (@p hovering) while the mouse is over the box or its text is
 *        typed in, and on while a menu opened from it is open. Their room is kept while hidden, so the text beside
 *        them never moves. The last, delete, stands apart.
 */
class Buttons : public QWidget
{
public:
    Buttons(QWidget* box, const QList<Button>& buttons, bool hovering)
    {
        auto* row = new QHBoxLayout(this);
        row->setContentsMargins(0, 0, 0, 0);
        row->setSpacing(k_buttonSpacing);
        for (qsizetype b = 0; b < buttons.size(); ++b) {
            if (b + 1 == buttons.size())
                row->addSpacing(k_deleteApart);
            // Framed, as the input tiles' ▲ ▼: a push button, lighter under the mouse.
            auto* button = new QPushButton;
            button->setObjectName(buttons[b].name);
            if (buttons[b].icon.isEmpty())
                button->setText(buttons[b].glyph);
            else
                button->setIcon(QIcon(QStringLiteral(":/icons/script/") + buttons[b].icon));
            button->setFixedSize(k_buttonHeight, k_buttonHeight);
            button->setIconSize(QSize(k_buttonIcon, k_buttonIcon));
            button->setToolTip(buttons[b].tooltip);
            button->setEnabled(buttons[b].enabled);
            // A fixed square: no padding, or the app's button padding cuts a glyph (the ▲ ▼).
            QString style = QStringLiteral("QPushButton { padding: 0px; }");
            const QString& icon = buttons[b].icon;
            if (icon.startsWith(QStringLiteral("add-")) || icon == QStringLiteral("delete.svg"))
                // Only :hover is tinted: at rest the button is drawn as the others.
                style += QStringLiteral(" QPushButton:hover:enabled { background-color: %1; border: 1px solid %1; "
                                        "border-radius: %2px; }")
                             .arg(icon == QStringLiteral("delete.svg") ? k_deleteTint : k_addTint)
                             .arg(k_buttonRadius);
            button->setStyleSheet(style);
            connect(button, &QPushButton::clicked, this, buttons[b].act);
            row->addWidget(button);
        }
        if (!hovering)
            return;
        QSizePolicy keep = sizePolicy();
        keep.setRetainSizeWhenHidden(true);
        setSizePolicy(keep);
        hide();
        box->installEventFilter(this);
        m_box = box;
    }

    void watchText(QTextEdit* edit)
    {
        m_edit = edit;
        edit->installEventFilter(this);
    }

protected:
    bool eventFilter(QObject* watched, QEvent* event) override
    {
        const auto type = event->type();
        if (type != QEvent::Enter && type != QEvent::Leave && type != QEvent::FocusIn && type != QEvent::FocusOut)
            return QWidget::eventFilter(watched, event);
        // A menu opened from the box takes the mouse and the focus: the buttons stay until it closes, then follow
        // where the mouse is.
        if (auto* menu = qobject_cast<QMenu*>(QApplication::activePopupWidget()); menu && isVisible()) {
            connect(
                menu, &QMenu::aboutToHide, this, [this] { QTimer::singleShot(0, this, [this] { follow(); }); },
                Qt::SingleShotConnection);
            return QWidget::eventFilter(watched, event);
        }
        // Only the box's own: the mouse leaving its text for these buttons is still over the box.
        if (watched == m_box && (type == QEvent::Enter || type == QEvent::Leave))
            m_hovered = type == QEvent::Enter;
        setVisible(m_hovered || (m_edit && m_edit->hasFocus()));
        return QWidget::eventFilter(watched, event);
    }

private:
    void follow()
    {
        m_hovered = m_box->rect().contains(m_box->mapFromGlobal(QCursor::pos()));
        setVisible(m_hovered || (m_edit && m_edit->hasFocus()));
    }

    QWidget*   m_box     = nullptr;
    QTextEdit* m_edit    = nullptr;
    bool       m_hovered = false;
};

//! @p edit as tall as its text: the page-box, not each text, scrolls.
void fitHeight(QTextEdit* edit)
{
    edit->setFixedHeight(int(edit->document()->size().height()) + 2 * edit->frameWidth());
}

//! A text edit with no frame or scroll bars, as tall as its text.
void makeFlat(QTextEdit* edit, const QString& text)
{
    edit->setAcceptRichText(false);
    edit->setPlainText(text);
    edit->setFrameShape(QFrame::NoFrame);
    edit->viewport()->setAutoFillBackground(false);   // on its card's ground, not on a field of its own
    edit->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    edit->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // A fixed height alone still lets the edit's Expanding policy make its text-box and page-box take a share of a
    // short side's spare height; Fixed keeps them as tall as their content.
    edit->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    QObject::connect(edit->document()->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged, edit,
                     [edit] { fitHeight(edit); });
    fitHeight(edit);
}

//! Comments stand as a quote does in Markdown: a grey bar down their left, their text this far from it.
constexpr int k_quoteBarWidth = 3;
constexpr int k_quoteGap      = 8;

//! A comment's note: muted and slanted, apart from the text; what it says is said when the focus leaves it.
class NoteEdit : public QTextEdit
{
public:
    NoteEdit(const QString& comment, std::function<void(NoteEdit*)> done) : m_done(std::move(done))
    {
        makeFlat(this, comment);
        QFont slanted = font();
        slanted.setItalic(true);
        setFont(slanted);
        QPalette muted = palette();
        muted.setColor(QPalette::Text, muted.color(QPalette::PlaceholderText));
        setPalette(muted);
        fitHeight(this);
    }

protected:
    void focusOutEvent(QFocusEvent* event) override
    {
        QTextEdit::focusOutEvent(event);
        if (m_done && event->reason() != Qt::PopupFocusReason)   // its own context menu: still at it
            m_done(this);
    }

private:
    std::function<void(NoteEdit*)> m_done;
};

//! @p box opens the menu @p make makes on a right click.
void openOnRightClick(QWidget* box, const MenuMaker& make)
{
    box->setContextMenuPolicy(Qt::CustomContextMenu);
    QObject::connect(box, &QWidget::customContextMenuRequested, box, [box, make](const QPoint& at) {
        QMenu* menu = make(box);
        menu->setAttribute(Qt::WA_DeleteOnClose);
        menu->popup(box->mapToGlobal(at));
    });
}

/**
 * \brief A page-box's rows, top to bottom, each level with what it stands for where the rows above leave room
 *        (Diff::levelled()), the box at least as tall as its minimum. A row's height follows its content, so a text
 *        typed taller pushes down only the rows it reaches.
 */
class LevelLayout : public QLayout
{
public:
    explicit LevelLayout(QWidget* parent) : QLayout(parent) {}
    ~LevelLayout() override
    {
        while (QLayoutItem* item = LevelLayout::takeAt(0))
            delete item;
    }

    void addItem(QLayoutItem* item) override { m_rows.append({item, -1}); }
    void addRow(QLayout* row)
    {
        addChildLayout(row);
        addItem(row);
    }
    [[nodiscard]] int          count() const override { return int(m_rows.size()); }
    [[nodiscard]] QLayoutItem* itemAt(int index) const override
    {
        return index >= 0 && index < m_rows.size() ? m_rows[index].first : nullptr;
    }
    QLayoutItem* takeAt(int index) override
    {
        return index >= 0 && index < m_rows.size() ? m_rows.takeAt(index).first : nullptr;
    }

    //! @p row's top below the box's top (-1: none, it follows the row above).
    void setTarget(const QWidget* row, int top)
    {
        for (auto& [item, target] : m_rows)
            if (item->widget() == row && target != top) {
                target = top;
                invalidate();
            }
    }
    void setMinimumHeight(int height)
    {
        if (height != m_minimum) {
            m_minimum = height;
            invalidate();
        }
    }

    [[nodiscard]] Qt::Orientations expandingDirections() const override { return {}; }
    [[nodiscard]] bool             hasHeightForWidth() const override { return true; }
    [[nodiscard]] int heightForWidth(int width) const override { return place(QRect(0, 0, width, 0), false); }
    //! How tall the rows make the box at @p width, whatever setMinimumHeight() asked.
    [[nodiscard]] int natural(int width) const { return place(QRect(0, 0, width, 0), false, false); }
    [[nodiscard]] QSize sizeHint() const override { return sized(&QLayoutItem::sizeHint); }
    [[nodiscard]] QSize minimumSize() const override { return sized(&QLayoutItem::minimumSize); }
    void setGeometry(const QRect& rect) override
    {
        QLayout::setGeometry(rect);
        place(rect, true);
    }

private:
    //! As wide as the widest row's @p size, as tall as the rows laid out at that width.
    [[nodiscard]] QSize sized(QSize (QLayoutItem::*size)() const) const
    {
        const QMargins margins = contentsMargins();
        int            width   = 0;
        for (const auto& [item, target] : m_rows)
            if (!item->isEmpty())
                width = std::max(width, (item->*size)().width());
        width += margins.left() + margins.right();
        return {width, heightForWidth(width)};
    }

    //! Lays the rows out in @p rect (only measures, unless @p apply); says how tall the box is then, at least the
    //! minimum when @p atLeast.
    int place(const QRect& rect, bool apply, bool atLeast = true) const
    {
        const QMargins            margins = contentsMargins();
        const int                 width   = rect.width() - margins.left() - margins.right();
        QList<QLayoutItem*>       shown;
        QList<Diff::Level>        rows;
        for (const auto& [item, target] : m_rows)
            if (!item->isEmpty()) {   // a hidden text-box takes no room
                shown << item;
                rows << Diff::Level{item->hasHeightForWidth() ? item->heightForWidth(width) : item->sizeHint().height(),
                                    target};
            }
        const QList<int> tops = Diff::levelled(rows, margins.top(), gap());
        if (apply)
            for (int r = 0; r < shown.size(); ++r)
                shown[r]->setGeometry(
                    QRect(rect.left() + margins.left(), rect.top() + tops[r], width, rows[r].height));
        const int bottom = tops.isEmpty() ? margins.top() : tops.last() + rows.last().height;
        return std::max(bottom + margins.bottom(), atLeast ? m_minimum : 0);
    }

    [[nodiscard]] int gap() const
    {
        if (spacing() >= 0)
            return spacing();
        const QWidget* box = parentWidget();
        return box ? box->style()->pixelMetric(QStyle::PM_LayoutVerticalSpacing, nullptr, box) : 0;
    }

    QList<std::pair<QLayoutItem*, int>> m_rows;   //!< Each row, and its target.
    int                                 m_minimum = 0;
};

}  // namespace

Editor::Editor(QWidget* parent) : QWidget(parent)
{
    m_scroll = new QScrollArea(this);
    m_scroll->setWidgetResizable(true);
    m_scroll->setFrameShape(QFrame::NoFrame);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    m_bar     = new QWidget;
    auto* bar = new QHBoxLayout(m_bar);
    bar->setContentsMargins(0, 0, 0, 0);
    m_import = new QPushButton(tr("Import…"));
    m_import->setObjectName(QStringLiteral("import"));
    m_import->setToolTip(tr("Reads a script written elsewhere. Into a script with text, it opens a diff first. The "
                            "file itself is left as it is."));
    m_export = new QPushButton(tr("Export a copy…"));
    m_export->setObjectName(QStringLiteral("export"));
    m_export->setToolTip(tr("Writes the script to a file of your choice, for another program or another person."));
    connect(m_import, &QPushButton::clicked, this, &Editor::importRequested);
    connect(m_export, &QPushButton::clicked, this, [this] {
        commit();   // what was just typed is in the copy
        emit exportRequested();
    });
    bar->addWidget(m_import);
    bar->addWidget(m_export);
    bar->addStretch();
    outer->addWidget(m_bar);
    outer->addWidget(m_scroll);
    // New widgets take their heights only once laid out at their width: as they do, what was in view is kept there.
    connect(m_scroll->verticalScrollBar(), &QScrollBar::rangeChanged, this, &Editor::keepPlace);

    m_idle = new QTimer(this);
    m_idle->setSingleShot(true);
    m_idle->setInterval(k_typingPauseMs);
    connect(m_idle, &QTimer::timeout, this, &Editor::commit);
    m_dragScroll = new QTimer(this);
    m_dragScroll->setInterval(k_dragScrollTickMs);
    connect(m_dragScroll, &QTimer::timeout, this, [this] {
        QScrollBar* bar = m_scroll->verticalScrollBar();
        bar->setValue(bar->value() + m_dragStep);
    });
    rebuild();
}

void Editor::setScript(const Script::Document& script, const Script::Strip& strip, const QStringList& fileNames,
                       bool exists)
{
    commit();
    m_exists    = exists;
    m_script    = script;
    m_strip     = strip;
    m_fileNames = fileNames;
    refresh();
}

void Editor::setMarks(const QList<QList<Mark>>& marks, const QList<Header>& headers, const QList<Absent>& absent)
{
    m_marks   = marks;
    m_headers = headers;
    m_absent  = absent;
    refresh();
}

void Editor::setReadOnly(bool readOnly)
{
    m_readOnly = readOnly;
    m_bar->setVisible(!m_readOnly && !m_inDiff);
    rebuild();
}

void Editor::setLevels(const Levels& levels)
{
    if (levels == m_levels)
        return;
    m_levels = levels;
    for (int p = 0; p < m_pages.size(); ++p)
        level(m_pages[p], p);
    placeRooms();
}

int Editor::naturalHeight(int page) const
{
    if (page < 0 || page >= m_pages.size())
        return 0;
    const QWidget* box = m_pages[page].box;
    return static_cast<const LevelLayout*>(box->layout())->natural(box->contentsRect().width());
}

void Editor::placeRooms()
{
    for (QSpacerItem* room : std::as_const(m_rooms)) {
        m_layout->removeItem(room);
        delete room;
    }
    m_rooms.clear();
    if (!m_paged)
        return;
    // A room stands where the other side's page-boxes do, each with the gap before the box after it.
    const int gap = m_layout->spacing();
    for (int p = 0; p <= m_pages.size(); ++p) {
        int height = 0;
        for (const int alone : m_levels.rooms.value(p))
            height += alone + gap;
        if (height == 0)
            continue;
        auto*     room = new QSpacerItem(0, height, QSizePolicy::Minimum, QSizePolicy::Fixed);
        // Before its page-box; the last one before the stretch, which ends the layout.
        const int at = p < m_pages.size() ? m_layout->indexOf(m_pages[p].box) : m_layout->count() - 1;
        m_layout->insertItem(at, room);
        m_rooms.append(room);
    }
}

void Editor::setInDiff(bool inDiff)
{
    m_inDiff = inDiff;
    m_bar->setVisible(!m_readOnly && !m_inDiff);
    fitMargins();
}

void Editor::fitMargins()
{
    if (!m_layout)
        return;
    // In a diff the page-boxes meet the gutter; alone, they keep the style's room from the dock's edges.
    QMargins margins = m_layout->contentsMargins();
    margins.setLeft(m_inDiff ? 0 : style()->pixelMetric(QStyle::PM_LayoutLeftMargin));
    margins.setRight(m_inDiff ? 0 : style()->pixelMetric(QStyle::PM_LayoutRightMargin));
    m_layout->setContentsMargins(margins);
}

std::pair<int, int> Editor::pageSpan(int page) const
{
    if (page < 0 || page >= m_pages.size())
        return {0, 0};
    const QWidget* box = m_pages[page].box;
    return {box->mapTo(m_content, QPoint()).y(), box->height()};
}

std::pair<int, int> Editor::textSpan(int page, int text) const
{
    if (page < 0 || page >= m_pages.size() || text < 0 || text >= m_pages[page].texts.size())
        return {0, 0};
    const QWidget* box = m_pages[page].texts[text].box;
    return {box->mapTo(m_content, QPoint()).y(), box->height()};
}

std::pair<int, int> Editor::absentSpan(int absent) const
{
    for (const PageView& page : m_pages)
        for (const auto& [index, box] : page.absent)
            if (index == absent)
                return {box->mapTo(m_content, QPoint()).y(), box->height()};
    return {0, 0};
}

bool Editor::editing() const
{
    if (m_idle->isActive())
        return true;
    for (const PageView& page : m_pages)
        for (const TextView& text : page.texts)
            if (text.edit && text.edit->hasFocus())
                return true;
    return false;
}

void Editor::commit()
{
    m_idle->stop();
    bool typed = false;
    for (int p = 0; p < m_pages.size(); ++p)
        for (int t = 0; t < m_pages[p].texts.size(); ++t) {
            const QTextEdit* edit = m_pages[p].texts[t].edit;
            if (!edit)
                continue;
            QString&      text = m_script.pages[p].texts[t].text;
            const QString now  = typedText(*edit->document());
            if (now != text) {
                text  = now;
                typed = true;
            }
        }
    if (typed)
        emit edited(m_script, tr("Edit script text"));
}

void Editor::changed(const QString& undoText)
{
    // Shown first: whoever is told may give the script back (setScript()), which says what was typed by the texts
    // shown, and they must be the script's.
    refresh();
    emit edited(m_script, undoText);
}

bool Editor::eventFilter(QObject* watched, QEvent* event)
{
    // A layout is about to run (the content's, or a page-box's, whose rows may move inside it at the same size):
    // once it has, what is drawn beside the boxes follows them.
    if (event->type() == QEvent::LayoutRequest && !std::exchange(m_laidOutDue, true))
        QTimer::singleShot(0, this, [this] {
            m_laidOutDue = false;
            emit laidOut();
        });
    if (auto* target = qobject_cast<QWidget*>(watched); target && dragEvent(target, event))
        return true;
    if (event->type() == QEvent::FocusOut) {
        commit();
        showSelected();   // no longer typed in
    }
    if (event->type() == QEvent::FocusIn) {
        showSelected();
        for (int p = 0; p < m_pages.size(); ++p)
            for (int t = 0; t < m_pages[p].texts.size(); ++t)
                if (m_pages[p].texts[t].edit == watched)
                    emit textFocused(p, t);
    }
    // Asked first whether a shortcut of the window may take the key (Esc stops a run): a text's own keys are its.
    if (event->type() == QEvent::ShortcutOverride && keyPressed(watched, static_cast<QKeyEvent*>(event), false)) {
        event->accept();
        return true;
    }
    if (event->type() == QEvent::KeyPress && keyPressed(watched, static_cast<QKeyEvent*>(event), true))
        return true;
    return QWidget::eventFilter(watched, event);
}

bool Editor::keyPressed(const QObject* watched, const QKeyEvent* key, bool act)
{
    int page = -1, text = -1;
    for (int p = 0; p < m_pages.size(); ++p)
        for (int t = 0; t < m_pages[p].texts.size(); ++t)
            if (m_pages[p].texts[t].edit == watched)
                std::tie(page, text) = std::pair{p, t};
    if (page < 0)
        return false;
    const bool enter = key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter;
    const auto held  = key->modifiers() & (Qt::ControlModifier | Qt::ShiftModifier | Qt::AltModifier);
    const auto ours = [act](const auto& run) {
        if (act)
            run();
        return true;
    };
    if (enter && held == Qt::ControlModifier)
        return ours([&] { addText(page, text + 1); });
    if (enter && held == Qt::AltModifier)
        return ours([&] { addPanel(page, text + 1); });
    if (enter && held == (Qt::ControlModifier | Qt::ShiftModifier))
        return ours([&] { addWritingPage(page + 1); });
    if (key->key() == Qt::Key_Tab || key->key() == Qt::Key_Backtab)   // a tab is never script text
        return ours([&] { typeNext(page, text, key->key() == Qt::Key_Tab); });
    if (key->key() == Qt::Key_Escape && held == Qt::NoModifier)   // disarmed: a press drags it again
        return ours([&] { m_pages[page].texts[text].edit->clearFocus(); });
    if (key->key() == Qt::Key_F2 && held == Qt::NoModifier && !m_script.pages[page].texts[text].panel)
        return ours([&] { editSpeaker(page, text); });
    return false;
}

void Editor::typeNext(int page, int text, bool forward)
{
    QList<QTextEdit*> edits;   // the texts that can be typed in, in order
    int               from = -1;
    for (int p = 0; p < m_pages.size(); ++p)
        for (int t = 0; t < m_pages[p].texts.size(); ++t)
            if (QTextEdit* edit = m_pages[p].texts[t].edit; edit && !m_pages[p].texts[t].box->isHidden()) {
                if (p == page && t == text)
                    from = int(edits.size());
                edits << edit;
            }
    const int to = from + (forward ? 1 : -1);
    if (from < 0 || to < 0 || to >= edits.size())
        return;   // the first or the last: it stays
    edits[to]->setFocus(forward ? Qt::TabFocusReason : Qt::BacktabFocusReason);
    m_scroll->ensureWidgetVisible(edits[to]);
}

void Editor::addWritingPage(int before)
{
    commit();
    Script::Page page;
    page.texts << Script::Text{};
    m_script.pages.insert(before, page);
    m_focusAfter = {before, 0};
    changed(tr("Add script page"));
}

void Editor::refresh()
{
    m_speakers = speakersOf(m_script);
    if (!m_paged || !m_exists || m_script.pages.isEmpty()
        || Script::commentsOf(m_script.chapter) != m_chapterComments) {
        rebuild();   // to or from page-boxes, *Create script* / *Add page*, or the chapter's comments: rare enough
        return;
    }
    holdPlace();
    settle(reconcile());
    showSelected();
}

void Editor::rebuild()
{
    m_speakers = speakersOf(m_script);
    holdPlace();
    m_pages.clear();
    m_rooms.clear();   // the old layout's, gone with it
    m_content = new QWidget;
    m_layout  = new QVBoxLayout(m_content);
    fitMargins();
    m_content->setAcceptDrops(true);
    m_content->installEventFilter(this);

    m_paged = m_exists && !m_script.pages.isEmpty();
    if (!m_exists) {
        m_layout->addWidget(new QLabel(tr("This project has no script yet.")));
        auto* create = new QPushButton(tr("Create script"));
        create->setObjectName(QStringLiteral("createScript"));
        create->setToolTip(m_strip.pages.isEmpty()
                               ? tr("The project has no pages yet: the script starts with one panel to describe.")
                               : tr("The script starts with one page-box for each page of the project."));
        connect(create, &QPushButton::clicked, this, &Editor::createRequested);
        m_layout->addWidget(create, 0, Qt::AlignLeft);
    } else if (!m_paged) {
        m_layout->addWidget(new QLabel(tr("This script has no pages.")));
        auto* add = new QPushButton(tr("Add page"));
        add->setObjectName(QStringLiteral("addFirstPage"));
        connect(add, &QPushButton::clicked, this, [this] {
            commit();
            m_script.pages.append(Script::Page{});
            changed(tr("Add script page"));
        });
        m_layout->addWidget(add, 0, Qt::AlignLeft);
    }
    m_chapterComments = Script::commentsOf(m_script.chapter);
    if (m_paged) {   // the chapter's comments above its page-boxes
        const CommentSetter set = commentSetter([this]() -> Script::Entries& { return m_script.chapter; });
        m_chapterNotes          = notes(m_chapterComments, set);
        m_layout->addWidget(m_chapterNotes);
        if (!m_readOnly) {
            auto* add = new QPushButton(tr("Add chapter comment"));
            add->setObjectName(QStringLiteral("addChapterComment"));
            add->setFlat(true);
            connect(add, &QPushButton::clicked, this,
                    [this, set] { addNote(m_chapterNotes, m_chapterComments.size(), set); });
            // In from the edge as a page-box's contents are: in a diff the layout has no margin of its own.
            auto* row = new QHBoxLayout;
            row->setContentsMargins(style()->pixelMetric(QStyle::PM_LayoutLeftMargin), 0, 0, 0);
            row->addWidget(add);
            row->addStretch();
            m_layout->addLayout(row);
        }
    }
    m_layout->addStretch();
    if (m_paged)
        reconcile();   // every page-box new, before the stretch

    m_export->setEnabled(m_exists);

    m_dropLine = new QWidget(m_content);   // outside the layout: laid over it while a box is dragged
    m_dropLine->setBackgroundRole(QPalette::Highlight);
    m_dropLine->setAutoFillBackground(true);
    m_dropLine->hide();

    // The old content goes later: this may run from a click on one of its buttons.
    {
        const QSignalBlocker quiet(m_scroll->verticalScrollBar());   // the swap is no scroll
        if (QWidget* old = m_scroll->takeWidget())
            old->deleteLater();
        m_scroll->setWidget(m_content);
    }
    settle(true);
    showSelected();
}

void Editor::flash(const QList<std::pair<int, int>>& texts, const QColor& colour, int frameMs)
{
    // After settle()'s turn: the boxes have their heights, and the view stands where it will stay.
    QTimer::singleShot(0, this, [this, texts, colour, frameMs] {
        bool first = true;
        for (const auto& [p, t] : texts) {
            if (p < 0 || p >= m_pages.size() || t < 0 || t >= m_pages[p].texts.size() || !m_pages[p].texts[t].box)
                continue;
            QWidget* box = m_pages[p].texts[t].box;
            if (std::exchange(first, false))
                m_scroll->ensureWidgetVisible(box);
            Flash::overWidget(box, colour, frameMs);
        }
    });
}

void Editor::reveal(int page, int text, bool type)
{
    // After settle()'s turn, as flash(): a box just added has its height then.
    QTimer::singleShot(0, this, [this, page, text, type] {
        if (page < 0 || page >= m_pages.size() || text < 0 || text >= m_pages[page].texts.size())
            return;
        const TextView& view = m_pages[page].texts[text];
        m_scroll->ensureWidgetVisible(view.box);
        if (type && view.edit)
            view.edit->setFocus(Qt::OtherFocusReason);
    });
}

void Editor::setSelected(const QList<std::pair<int, int>>& texts)
{
    m_selected = texts;
    showSelected();
}

void Editor::showSelected()
{
    for (int p = 0; p < m_pages.size(); ++p)
        for (int t = 0; t < m_pages[p].texts.size(); ++t) {
            const TextView& view = m_pages[p].texts[t];
            if (!view.box)
                continue;
            const bool selected = m_selected.contains(std::pair{p, t});
            const bool typing   = !m_readOnly && view.edit && view.edit->hasFocus();
            // A plain frame is drawn in the palette's WindowText, which its children would inherit: the colour is set
            // on the frame alone, by a style sheet, rounded as the style's frame is.
            const int frame = selected ? k_selectedFrameWidth : k_plainFrameWidth;
            view.box->setStyleSheet(
                QStringLiteral("#%1 { border: %2px solid %3; border-radius: %4px; padding: %5px; %6%7}")
                    .arg(view.box->objectName())
                    .arg(frame)
                    .arg(selected ? QStringLiteral("palette(accent)") : QStringLiteral("palette(window-text)"))
                    .arg(k_frameRadius)
                    .arg(k_selectedFrameWidth - frame)
                    .arg(typing ? QStringLiteral("border-left: %1px solid palette(accent); padding-left: 0px; ")
                                      .arg(k_typingEdgeWidth)
                                : QString(),
                         view.look.panel > 0 ? QStringLiteral("background-color: palette(alternate-base); ") : QString()));
        }
}

bool Editor::reconcile()
{
    // The text being typed in: kept, unless its page-box is made anew, when the new one takes the focus and cursor.
    Spot typing;
    int  cursor = -1;
    for (int p = 0; p < m_pages.size(); ++p)
        for (int t = 0; t < m_pages[p].texts.size(); ++t)
            if (const QTextEdit* edit = m_pages[p].texts[t].edit; edit && edit->hasFocus()) {
                typing = {p, t};
                cursor = edit->textCursor().position();
            }

    const QList<Script::PageState> states = Script::compare(m_script, m_strip).pages;
    QList<PageView>                pages;
    QList<QWidget*>                retired;
    bool                           changed = false;
    for (int p = 0; p < m_script.pages.size(); ++p) {
        const PageLook look = pageLook(p, states[p]);
        if (p < m_pages.size() && m_pages[p].look == look) {
            pages.append(m_pages[p]);
            continue;
        }
        PageView view = pageBox(p, look);
        if (p < m_pages.size()) {
            m_layout->insertWidget(m_layout->indexOf(m_pages[p].box), view.box);
            retired.append(m_pages[p].box);
        } else {
            m_layout->insertWidget(m_layout->count() - 1, view.box);   // before the stretch
        }
        // Shown now, not at the next turn of the event loop as a layout shows it: until then it takes no room, and
        // a gutter drawn meanwhile would find all its text-boxes at the top.
        view.box->show();
        pages.append(view);
        changed = true;
    }
    for (int p = int(m_script.pages.size()); p < m_pages.size(); ++p) {
        retired.append(m_pages[p].box);
        changed = true;
    }
    // All shown as given before the old go: a focus leaving them says what was typed, and only what was.
    m_pages = pages;
    for (int p = 0; p < m_pages.size(); ++p)
        changed |= updateTexts(p);
    for (QWidget* box : std::as_const(retired)) {
        m_layout->removeWidget(box);
        box->hide();
        box->deleteLater();   // this may run from a click on one of its buttons
    }
    placeRooms();   // among the page-boxes as they are now
    m_layout->activate();   // where the boxes stand is asked before the layout would run

    if (m_focusAfter.page < 0 && typing.page >= 0 && typing.page < m_pages.size()
        && typing.text < m_pages[typing.page].texts.size())
        if (QTextEdit* edit = m_pages[typing.page].texts[typing.text].edit; edit && !edit->hasFocus()) {
            edit->setFocus();
            QTextCursor at = edit->textCursor();
            at.setPosition(std::min(cursor, int(typedText(*edit->document()).size())));
            edit->setTextCursor(at);
        }
    if (m_focusAfter.page >= 0 && m_focusAfter.page < m_pages.size()
        && m_focusAfter.text < m_pages[m_focusAfter.page].texts.size())
        if (QTextEdit* edit = m_pages[m_focusAfter.page].texts[m_focusAfter.text].edit)
            edit->setFocus();
    return changed;
}

void Editor::renewBadges(int page, int text, const TextLook& look)
{
    TextView& view = m_pages[page].texts[text];
    QWidget*  row  = badgeRow(page, text, look);
    QWidget*  said = notes(look.comments, textComments(page, text));
    for (auto [old, now] : {std::pair{view.badges, row}, std::pair{view.notes, said}}) {
        delete view.box->layout()->replaceWidget(old, now);
        old->hide();
        old->deleteLater();   // this may run from a click on one of its arrows, or a note's focus leaving it
    }
    view.badges = row;
    view.notes  = said;
    view.look   = look;
}

void Editor::editSpeaker(int page, int text)
{
    if (m_readOnly || page >= m_pages.size() || text >= m_pages[page].texts.size())
        return;
    const TextView& view = m_pages[page].texts[text];
    if (QWidget* chip = view.badges->findChild<QWidget*>(QLatin1String(Script::k_speaker)))
        chip->hide();

    // The names the chapter already gives, so a name is typed once.
    auto* field = new QComboBox;
    field->setObjectName(QStringLiteral("speakerField"));
    field->setEditable(true);
    field->setInsertPolicy(QComboBox::NoInsert);
    field->addItems(m_speakers);
    field->setCurrentText(view.look.speaker);
    field->completer()->setCaseSensitivity(Qt::CaseInsensitive);
    field->setToolTip(tr("Who says it; emptied, no one"));
    field->setFixedHeight(chipHeight());
    static_cast<QHBoxLayout*>(view.badges->layout())->insertWidget(0, field);
    view.badges->show();
    field->setFocus();
    field->lineEdit()->selectAll();

    // Said once: Enter, a name picked, or the focus gone elsewhere; Esc leaves it as it was. Not editingFinished: its
    // line emits it as the list opens. The list is a window of its own, which isAncestorOf() does not reach into. The
    // list may open with the current name under the mouse, and the click's release picks it: that pick changes nothing,
    // so it does not close the field.
    auto       connections = std::make_shared<QList<QMetaObject::Connection>>();
    const auto done        = [this, page, text, field, connections](bool keep) {
        for (const QMetaObject::Connection& c : std::as_const(*connections))
            disconnect(c);
        connections->clear();
        const QString was = m_pages[page].texts[text].look.speaker;
        setSpeaker(page, text, keep ? field->currentText() : was);
    };
    *connections << connect(field->lineEdit(), &QLineEdit::returnPressed, this, [done] { done(true); })
                 << connect(field, &QComboBox::activated, this,
                            [done, field, was = view.look.speaker] {
                                if (field->currentText() != was)
                                    done(true);
                            })
                 << connect(qApp, &QApplication::focusChanged, this, [field, done](QWidget*, QWidget* now) {
                        for (QWidget* w = now; w; w = w->parentWidget())
                            if (w == field)
                                return;
                        if (!QApplication::activePopupWidget())
                            done(true);
                    });
    auto* escape = new QShortcut(QKeySequence(Qt::Key_Escape), field, nullptr, nullptr, Qt::WidgetWithChildrenShortcut);
    connect(escape, &QShortcut::activated, this, [done] { done(false); });
}

void Editor::setSpeaker(int page, int text, const QString& name)
{
    Script::Text& t   = m_script.pages[page].texts[text];
    const QString now = name.trimmed();
    if (now == Script::valueOf(t.meta, Script::k_speaker)) {
        renewBadges(page, text, textLook(page, text));   // the field goes, the chip comes back
        return;
    }
    commit();
    Script::setValue(t.meta, Script::k_speaker, now, t.meta.size());
    changed(now.isEmpty() ? tr("Remove speaker") : tr("Set speaker"));
}

bool Editor::updateTexts(int page)
{
    PageView&           view    = m_pages[page];
    const Script::Page& script  = m_script.pages[page];
    bool                changed = false;
    for (int t = 0; t < view.texts.size(); ++t) {
        TextView&      text = view.texts[t];
        const TextLook look = textLook(page, t);
        if (look != text.look) {
            renewBadges(page, t, look);
            changed = true;
        }
        if (text.box->isHidden() != hiddenBy(look)) {
            text.box->setHidden(hiddenBy(look));
            changed = true;
        }
        // Changed elsewhere: undone, taken.
        if (text.edit && typedText(*text.edit->document()) != script.texts[t].text) {
            const QSignalBlocker quiet(text.edit);   // not typed
            const int            cursor = text.edit->textCursor().position();
            text.edit->setPlainText(script.texts[t].text);
            QTextCursor at = text.edit->textCursor();
            at.setPosition(std::min(cursor, int(script.texts[t].text.size())));
            text.edit->setTextCursor(at);
            changed = true;
        }
        if (text.edit)   // after the text: the spans are of what the script says now
            highlightChanged(text.edit, look.mark.changed);
    }
    return changed;
}

void Editor::holdPlace()
{
    if (m_place.page >= 0 || m_pages.isEmpty())
        return;   // a change still settling holds the place from before it
    const QScrollBar* bar = m_scroll->verticalScrollBar();
    const int         top = bar->value();
    const auto        at  = [this](const QWidget* w) { return w->mapTo(m_content, QPoint()).y(); };
    // The text typed in, if it is in view; otherwise the page-box at the top of the view.
    for (int p = 0; p < m_pages.size(); ++p)
        for (int t = 0; t < m_pages[p].texts.size(); ++t) {
            const TextView& text = m_pages[p].texts[t];
            if (text.edit && text.edit->hasFocus() && at(text.box) + text.box->height() > top
                && at(text.box) < top + m_scroll->viewport()->height()) {
                m_place = {p, t, at(text.box) - top};
                return;
            }
        }
    const int page = pageAt(top);
    m_place        = {page, -1, at(m_pages[page].box) - top};
}

void Editor::keepPlace()
{
    if (m_place.page < 0 || m_place.page >= m_pages.size())
        return;
    const PageView& page = m_pages[m_place.page];
    const QWidget*  box  = m_place.text >= 0 && m_place.text < page.texts.size()
                               && !page.texts[m_place.text].box->isHidden()
                               ? page.texts[m_place.text].box
                               : page.box;
    QScrollBar* const bar = m_scroll->verticalScrollBar();
    {
        const QSignalBlocker quiet(bar);   // no scroll: whatever follows this side's scrolling stays
        bar->setValue(box->mapTo(m_content, QPoint()).y() - m_place.offset);
    }
    m_content->move(m_content->x(), -bar->value());   // what the scroll area does on a scroll, unsaid
}

void Editor::settle(bool repaint)
{
    keepPlace();
    if (repaint)
        m_content->setUpdatesEnabled(false);   // new widgets are seen once they have their heights
    QTimer::singleShot(0, this, [this] {
        keepPlace();
        m_place = {};
        if (!m_content->updatesEnabled())
            m_content->setUpdatesEnabled(true);
        if (m_focusAfter.page >= 0 && m_focusAfter.page < m_pages.size()
            && m_focusAfter.text < m_pages[m_focusAfter.page].texts.size())   // just added: brought into view
            m_scroll->ensureWidgetVisible(m_pages[m_focusAfter.page].texts[m_focusAfter.text].box);
        m_focusAfter = {};
    });
}

Editor::PageLook Editor::pageLook(int page, const Script::PageState& state) const
{
    PageLook   look;
    const bool bound  = state.binding == Script::PageState::Binding::Bound;
    const bool headed = m_headers.size() == m_script.pages.size();
    look.title        = headed ? m_headers[page].title : headerOf(state);
    if (headed)
        look.mark = m_headers[page].mark;
    look.dimmed       = !bound && !headed;
    look.grip         = !bound && !m_readOnly;   // a bound page-box stands where its strip page does
    look.comments = Script::commentsOf(m_script.pages[page].meta);
    for (const Script::Text& text : m_script.pages[page].texts) {
        look.excluded.append(keptOut(text));
        look.panels.append(text.panel);
    }
    for (int a = 0; a < m_absent.size(); ++a)
        if (m_absent[a].page == page)
            look.absent.append({a, m_absent[a]});
    return look;
}

Editor::TextLook Editor::textLook(int page, int text) const
{
    const Script::Text& t = m_script.pages[page].texts[text];
    TextLook            look;
    if (page < m_marks.size() && text < m_marks[page].size()) {
        look.mark   = m_marks[page][text];
        look.marked = true;
    }
    look.speaker = Script::valueOf(t.meta, Script::k_speaker);
    if (!look.speaker.isEmpty())
        look.colour = speakerColour(m_speakers.indexOf(look.speaker, 0, Qt::CaseInsensitive));
    look.comments = Script::commentsOf(t.meta);
    look.excluded = keptOut(t);
    if (t.panel)
        look.panel = panelNumber(m_script, page, text);
    return look;
}

bool Editor::hiddenBy(const TextLook& look) const
{
    return m_differencesOnly && look.marked && look.mark.badge.isEmpty();   // in step: kept, so every place has its box
}

QString Editor::headerOf(const Script::PageState& state) const
{
    using B             = Script::PageState::Binding;
    const QString file  = state.page >= 0 && state.page < m_fileNames.size() ? m_fileNames[state.page] : QString();
    const int     shown = state.page + 1;   // pages are counted from 1
    switch (state.binding) {
    case B::Bound:
        return tr("Page %1 — %2").arg(shown).arg(file);
    case B::Tentative:
        return tr("Free page, lined up with page %1 — %2").arg(shown).arg(file);
    case B::Waiting:
        return tr("Waiting: its page was removed from the strip");
    case B::Unplaced:
        break;
    }
    return tr("Free page, no page in the strip for it yet");
}

QMenu* Editor::pageMenu(int page, QWidget* parent)
{
    auto* menu = new QMenu(parent);
    menu->setToolTipsVisible(true);
    if (m_readOnly) {   // a file's page
        entry(menu, "mergeInto", tr("Merge into page…"), this, [this, page] { emit mergeRequested(page); });
        return menu;
    }
    entry(menu, "addText", tr("Add text"), this, [this, page] { addText(page, int(m_script.pages[page].texts.size())); });
    entry(menu, "addPanel", tr("Add panel"), this, [this, page] { addPanel(page, int(m_script.pages[page].texts.size())); });
    entry(menu, "addComment", tr("Add comment"), this, [this, page] {   // once the menu is gone, which takes the focus back
        QTimer::singleShot(0, this, [this, page] {
            addNote(m_pages[page].notes, Script::commentsOf(m_script.pages[page].meta).size(), pageComments(page));
        });
    });
    menu->addSeparator();
    entry(menu, "addPageBefore", tr("Add page before"), this, [this, page] { addPage(page); });
    entry(menu, "addPageAfter", tr("Add page after"), this, [this, page] { addPage(page + 1); });
    menu->addSeparator();
    QAction* remove = entry(menu, "deletePage", tr("Delete page"), this, [this, page] { deletePage(page); });
    const Script::PageState state = Script::compare(m_script, m_strip).pages[page];
    if (state.binding == Script::PageState::Binding::Bound) {
        remove->setEnabled(false);
        remove->setToolTip(tr("It stands for a page of the strip: it goes when that page is removed."));
    }

    // A free page-box is bound only by the author, from either side: to a strip page with no page-box or an empty
    // one, whose place it then takes. The page it lines up with comes first.
    const auto bindAs = [this](int box, int stripPage) {
        commit();
        if (Script::bind(m_script, m_strip, box, stripPage))
            changed(tr("Bind script page"));
    };
    if (const QList<int> pages = Script::pagesToBind(m_script, m_strip, page); !pages.isEmpty()) {
        menu->addSeparator();
        QMenu* to = named(menu->addMenu(tr("Bind to page")), "bindToPage");
        for (const int p : pages)
            to->addAction(tr("Page %1 — %2").arg(p + 1).arg(m_fileNames.value(p)), this,
                          [bindAs, page, p] { bindAs(page, p); });
    }
    if (state.binding == Script::PageState::Binding::Bound)
        if (const QList<int> boxes = Script::boxesToBind(m_script, m_strip, state.page); !boxes.isEmpty()) {
            menu->addSeparator();
            QMenu* from = named(menu->addMenu(tr("Bind a script page")), "bindScriptPage");
            for (const int box : boxes) {
                // Named by its place and its first line: a free page-box has no page to name it.
                const QList<Script::Text>& texts = m_script.pages[box].texts;
                QString first = texts.isEmpty() ? QString() : texts.first().text.section(QLatin1Char('\n'), 0, 0);
                if (first.size() > k_commentPreview)
                    first = first.left(k_commentPreview) + QChar(k_ellipsis);
                from->addAction(first.isEmpty() ? tr("Script page-box %1").arg(box + 1)
                                                : tr("Script page-box %1 — %2").arg(box + 1).arg(first),
                                this, [bindAs, box, state] { bindAs(box, state.page); });
            }
        }
    return menu;
}

QMenu* Editor::textMenu(int page, int text, QWidget* parent)
{
    auto* menu = new QMenu(parent);
    if (m_readOnly) {   // a file's text: only a copy of it goes anywhere
        entry(menu, "copyTo", tr("Copy to…"), this, [this, page, text] { emit copyRequested(page, text); });
        return menu;
    }
    const bool panel = m_script.pages[page].texts[text].panel;
    if (!panel)
        // Once the menu is gone: it would take the focus back from the speaker's field.
        entry(menu, "setSpeaker", tr("Set speaker…"), this, [this, page, text] {
                QTimer::singleShot(0, this, [this, page, text] { editSpeaker(page, text); });
            })->setShortcut(k_speakerKey);   // shown; the key itself is the text's (keyPressed())
    entry(menu, "addComment", tr("Add comment"), this, [this, page, text] {
        QTimer::singleShot(0, this, [this, page, text] {
            addNote(m_pages[page].texts[text].notes, m_pages[page].texts[text].look.comments.size(),
                    textComments(page, text));
        });
    });
    menu->addSeparator();
    if (panel) {
        entry(menu, "addTextAfter", tr("Add text"), this, [this, page, text] { addText(page, text + 1); })
            ->setShortcut(k_addTextKey);
        entry(menu, "addPanelBefore", tr("Add panel before"), this, [this, page, text] { addPanel(page, text); });
        entry(menu, "addPanelAfter", tr("Add panel after"), this, [this, page, text] {
            addPanel(page, text + Script::panelSize(m_script.pages[page], text));   // below its texts
        });
    } else {
        entry(menu, "addTextBefore", tr("Add text before"), this, [this, page, text] { addText(page, text); });
        entry(menu, "addTextAfter", tr("Add text after"), this, [this, page, text] { addText(page, text + 1); })
            ->setShortcut(k_addTextKey);
        entry(menu, "addPanelBefore", tr("Start a panel here"), this, [this, page, text] { addPanel(page, text); });
        entry(menu, "addPanelAfter", tr("Start a panel after it"), this, [this, page, text] { addPanel(page, text + 1); })
            ->setShortcut(k_addPanelKey);
    }
    menu->addSeparator();
    QAction* remove = entry(menu, "deleteText", panel ? tr("Delete panel") : tr("Delete text"), this,
                            [this, page, text] { deleteText(page, text); });
    if (panel) {
        remove->setToolTip(tr("Its texts stay, said in the panel above."));
        menu->setToolTipsVisible(true);
    }
    return menu;
}

Editor::CommentSetter Editor::commentSetter(std::function<Script::Entries&()> entries)
{
    return [this, entries = std::move(entries)](qsizetype nth, const QString& value) {
        commit();
        if (!Script::setComment(entries(), nth, value))
            return false;
        changed(value.trimmed().isEmpty() ? tr("Delete comment") : tr("Edit comment"));
        return true;
    };
}

Editor::CommentSetter Editor::pageComments(int page)
{
    return commentSetter([this, page]() -> Script::Entries& { return m_script.pages[page].meta; });
}

Editor::CommentSetter Editor::textComments(int page, int text)
{
    return commentSetter([this, page, text]() -> Script::Entries& { return m_script.pages[page].texts[text].meta; });
}

QWidget* Editor::notes(const QStringList& comments, const CommentSetter& set)
{
    auto* box = new QFrame;
    box->setObjectName(QStringLiteral("notes"));   // the bar its own, not its notes'
    box->setStyleSheet(QStringLiteral("#notes { border-left: %1px solid palette(mid); }").arg(k_quoteBarWidth));
    auto* layout = new QVBoxLayout(box);
    layout->setContentsMargins(k_quoteGap, 0, 0, 0);
    for (qsizetype n = 0; n < comments.size(); ++n)
        layout->addWidget(note(n, comments[n], set));
    box->setHidden(comments.isEmpty());
    return box;
}

QWidget* Editor::note(qsizetype nth, const QString& comment, const CommentSetter& set)
{
    std::function<void(NoteEdit*)> done;
    if (!m_readOnly)
        done = [set, nth](NoteEdit* edit) {
            const QString said = typedText(*edit->document());
            if (!set(nth, said) && said.trimmed().isEmpty()) {   // a new one left empty
                edit->hide();
                edit->deleteLater();
            }
        };
    auto* edit = new NoteEdit(comment, done);
    edit->setObjectName(QStringLiteral("note%1").arg(nth));
    edit->setReadOnly(m_readOnly);
    edit->setPlaceholderText(tr("A comment, for the script only; emptied, it goes"));
    return edit;
}

void Editor::addNote(QWidget* notes, qsizetype nth, const CommentSetter& set)
{
    QWidget* edit = note(nth, {}, set);
    notes->layout()->addWidget(edit);
    notes->show();
    edit->setFocus();
}

void Editor::deleteText(int page, int text)
{
    commit();
    const bool panel = m_script.pages[page].texts.takeAt(text).panel;
    changed(panel ? tr("Delete panel") : tr("Delete script text"));
}

void Editor::stepText(int page, int text, bool down)
{
    commit();
    const auto [toPage, toText] = Script::stepText(m_script, page, text, down);
    if (toPage < 0)
        return;
    m_focusAfter = {toPage, toText};
    changed(m_script.pages[toPage].texts[toText].panel ? tr("Move panel") : tr("Move script text"));
}

void Editor::addPage(int before)
{
    commit();
    m_script.pages.insert(before, Script::Page{});
    changed(tr("Add script page"));
}

void Editor::deletePage(int page)
{
    commit();
    m_script.pages.removeAt(page);
    changed(tr("Delete script page"));
}

void Editor::stepPage(int page, bool down)
{
    commit();
    if (Script::movePage(m_script, page, down ? page + 2 : page - 1))
        changed(tr("Move script page"));
}

void Editor::addText(int page, int before)
{
    commit();
    m_script.pages[page].texts.insert(before, Script::Text{});
    m_focusAfter = {page, before};
    changed(tr("Add script text"));
}

void Editor::addPanel(int page, int before)
{
    commit();
    m_script.pages[page].texts.insert(before, Script::Text{{}, {}, true});
    m_focusAfter = {page, before};
    changed(tr("Add panel"));
}

Editor::PageView Editor::pageBox(int page, const PageLook& look)
{
    PageView view;
    auto*    box = new QFrame;
    box->setObjectName(QStringLiteral("page%1").arg(page));
    box->setAccessibleName(look.title);
    box->setFrameShape(QFrame::StyledPanel);
    box->installEventFilter(this);   // its layout runs: laidOut()
    auto*           layout = new LevelLayout(box);
    const MenuMaker menu   = [this, page](QWidget* parent) { return pageMenu(page, parent); };
    if (!m_readOnly || look.mark.drag)
        openOnRightClick(box, menu);

    if (look.grip)
        new DragStart(box, [this, page, box] { startDrag({page, -1}, box); });
    else if (look.mark.drag)
        new DragStart(box, [this, page, box] { startTake(page, -1, box); });

    auto* top    = new QHBoxLayout;
    auto* header = new QLabel(look.title);
    QFont bold   = header->font();
    bold.setBold(true);
    header->setFont(bold);
    if (look.dimmed)
        header->setForegroundRole(QPalette::PlaceholderText);
    addMark(top, look.mark, page, -1);
    top->addWidget(header);
    top->addStretch();
    if (!m_readOnly) {
        QList<Button> buttons;
        if (look.grip)   // free: a bound one stands where its strip page does
            buttons << Button{QStringLiteral("up"), {}, QChar(k_upGlyph), tr("Move this page up"), [this, page] { stepPage(page, false); }}
                    << Button{QStringLiteral("down"), {}, QChar(k_downGlyph), tr("Move this page down"),
                              [this, page] { stepPage(page, true); }};
        buttons << Button{QStringLiteral("addText"), QStringLiteral("add-text.svg"), {}, tr("Add text"),
                          [this, page] { addText(page, int(m_script.pages[page].texts.size())); }}
                << Button{QStringLiteral("addPanel"), QStringLiteral("add-panel.svg"), {}, tr("Add panel"),
                          [this, page] { addPanel(page, int(m_script.pages[page].texts.size())); }}
                << Button{QStringLiteral("addPage"), QStringLiteral("add-page.svg"), {}, tr("Add page after"), [this, page] { addPage(page + 1); }}
                << Button{QStringLiteral("delete"), QStringLiteral("delete.svg"), {},
                          look.grip ? tr("Delete page")
                                    : tr("It stands for a page of the strip: it goes when that page is removed."),
                          [this, page] { deletePage(page); }, look.grip};
        top->addWidget(new Buttons(box, buttons, false));   // a page's few buttons: always there
    }
    if (!m_readOnly || look.mark.drag)
        top->addWidget(menuButton(tr("Page actions"), menu));
    layout->addRow(top);
    view.notes = notes(look.comments, pageComments(page));
    layout->addWidget(view.notes);

    const qsizetype texts = look.excluded.size();
    // What the other side has alone stands where it would come: before the text-box it names, or last.
    const auto absentBefore = [&](int t, bool last) {
        for (const auto& [index, absent] : look.absent)
            if (absent.before == t || (last && absent.before > t)) {
                QWidget* row = absentBox(index);
                layout->addWidget(row);
                view.absent.append({index, row});
            }
    };
    for (int t = 0; t < texts; ++t) {
        absentBefore(t, false);
        view.texts.append(textBox(page, t));
        layout->addWidget(view.texts.last().box);
    }
    absentBefore(int(texts), true);

    auto* end    = new QWidget;
    auto* endRow = new QHBoxLayout(end);
    endRow->setContentsMargins(0, 0, 0, 0);
    if (texts == 0)
        endRow->addWidget(badge(tr("Nothing on this page yet.")));
    if (!m_readOnly) {
        auto* add = new QPushButton(tr("Add text"));
        add->setObjectName(QStringLiteral("addTextLast"));
        add->setFlat(true);
        connect(add, &QPushButton::clicked, this,
                [this, page] { addText(page, int(m_script.pages[page].texts.size())); });
        endRow->addWidget(add);
        auto* panel = new QPushButton(tr("Add panel"));
        panel->setObjectName(QStringLiteral("addPanelLast"));
        panel->setFlat(true);
        panel->setToolTip(tr("What the comic's next panel shows; the texts after it are said in it."));
        connect(panel, &QPushButton::clicked, this,
                [this, page] { addPanel(page, int(m_script.pages[page].texts.size())); });
        endRow->addWidget(panel);
    }
    endRow->addStretch();
    layout->addWidget(end);

    view.box  = box;
    view.end  = end;
    view.look = look;
    level(view, page);
    return view;
}

void Editor::level(const PageView& view, int page) const
{
    auto* layout = static_cast<LevelLayout*>(view.box->layout());
    layout->setMinimumHeight(m_levels.pages.value(page, 0));
    for (int t = 0; t < view.texts.size(); ++t)
        layout->setTarget(view.texts[t].box, m_levels.texts.value(page).value(t, -1));
    for (const auto& [index, row] : view.absent)
        layout->setTarget(row, m_levels.absent.value(index, -1));
}

QWidget* Editor::absentBox(int absent)
{
    auto* box = new QFrame;
    box->setObjectName(QStringLiteral("absent%1").arg(absent));
    box->setAccessibleName(m_absent[absent].text);
    box->setFrameShape(QFrame::StyledPanel);
    auto* layout = new QVBoxLayout(box);
    auto* row    = new QHBoxLayout;
    auto* take   = new QToolButton;
    take->setObjectName(QStringLiteral("take"));
    take->setText(QString(QChar(k_rightArrow)));
    take->setToolTip(tr("Add it to the script"));
    connect(take, &QToolButton::clicked, this, [this, absent] {
        commit();
        emit absentClicked(absent, false);
    });
    row->addWidget(take);
    QLabel* state = badge(tr("only on the strip"));
    state->setForegroundRole(QPalette::Link);
    row->addWidget(state);
    row->addStretch();
    // Kept out on purpose, in its menu: a click away from → would be too easy to make. *Put back* undoes it.
    const MenuMaker menu = [this, absent](QWidget* parent) {
        auto* m    = new QMenu(parent);
        QAction* a = entry(m, "keepOutOfTheScript", tr("Keep out of the script"), this, [this, absent] {
            commit();
            emit absentClicked(absent, true);
        });
        a->setToolTip(tr("Says the script leaves these words out on purpose: a credit, a translator's note. "
                         "Put back undoes it."));
        m->setToolTipsVisible(true);
        return m;
    };
    row->addWidget(menuButton(tr("Text actions"), menu));
    openOnRightClick(box, menu);
    new Hover(box, [this, absent](bool on) { emit absentHovered(on ? absent : -1); });
    layout->addLayout(row);
    auto* text = new QLabel(m_absent[absent].text);
    text->setTextFormat(Qt::PlainText);
    text->setWordWrap(true);
    text->setForegroundRole(QPalette::PlaceholderText);
    layout->addWidget(text);
    return box;
}

Editor::TextView Editor::textBox(int page, int text)
{
    TextView view;
    view.look = textLook(page, text);
    auto* box = new QFrame;
    box->setObjectName(QStringLiteral("text%1").arg(text));   // what showSelected() frames, and none of its children
    box->setAccessibleName(m_script.pages[page].texts[text].text);
    box->setFrameShape(QFrame::Box);
    box->setFrameShadow(QFrame::Plain);
    // Its badges above its text, ⋮ at the right of the first of them shown.
    auto* outer = new QHBoxLayout(box);
    outer->setContentsMargins(k_textBoxPadding, k_textBoxPadding, k_textBoxPadding, k_textBoxPadding);
    outer->setSpacing(k_textBoxPadding);
    auto* layout = new QVBoxLayout;
    layout->setSpacing(k_textBoxPadding);
    outer->addLayout(layout, 1);
    const MenuMaker menu    = [this, page, text](QWidget* parent) { return textMenu(page, text, parent); };
    Buttons*        buttons = nullptr;
    if (!m_readOnly) {
        const bool panel = view.look.panel > 0;
        buttons = new Buttons(
            box, {{QStringLiteral("up"), {}, QChar(k_upGlyph),
                   panel ? tr("Move this panel up, its texts with it") : tr("Move this text up"),
                   [this, page, text] { stepText(page, text, false); }},
                  {QStringLiteral("down"), {}, QChar(k_downGlyph),
                   panel ? tr("Move this panel down, its texts with it") : tr("Move this text down"),
                   [this, page, text] { stepText(page, text, true); }},
                  {QStringLiteral("addText"), QStringLiteral("add-text.svg"), {},
                   withKey(panel ? tr("Add text in this panel") : tr("Add text after"), k_addTextKey),
                   [this, page, text] { addText(page, text + 1); }},
                  {QStringLiteral("delete"), QStringLiteral("delete.svg"), {},
                   panel ? tr("Delete panel; its texts stay, said in the panel above") : tr("Delete text"),
                   [this, page, text] { deleteText(page, text); }}},
            true);
        outer->addWidget(buttons, 0, Qt::AlignTop);
    }
    outer->addWidget(menuButton(view.look.panel > 0 ? tr("Panel actions") : tr("Text actions"), menu), 0, Qt::AlignTop);
    openOnRightClick(box, menu);
    new Hover(box, [this, page, text](bool on) { emit textHovered(on ? page : -1, on ? text : -1); });
    // On the file's side of a diff, a text it may take is dragged onto the script; on the script, it is moved.
    DragStart* drag = nullptr;
    if (view.look.marked && view.look.mark.drag)
        drag = new DragStart(box, [this, page, text, box] { startTake(page, text, box); });
    else if (!m_readOnly)
        drag = new DragStart(box, [this, page, text, box] { startDrag({page, text}, box); });
    view.box    = box;
    view.badges = badgeRow(page, text, view.look);
    layout->addWidget(view.badges);
    view.notes  = notes(view.look.comments, textComments(page, text));
    if (hiddenBy(view.look))
        box->hide();   // never shown here: with no parent yet, it would be a window of its own
    if (view.look.excluded) {
        layout->addWidget(view.notes);
        return view;   // its words are not in the script: no text to edit
    }

    auto* edit = new QTextEdit;
    edit->setObjectName(QStringLiteral("words"));
    makeFlat(edit, m_script.pages[page].texts[text].text);
    if (view.look.panel > 0)
        edit->setPlaceholderText(tr("What this panel shows"));
    layout->addWidget(edit);
    layout->addWidget(view.notes);   // under the text
    view.edit = edit;
    if (drag)
        drag->watchText(edit);
    if (buttons)
        buttons->watchText(edit);
    highlightChanged(edit, view.look.mark.changed);
    if (m_readOnly) {
        edit->setReadOnly(true);
        return view;   // nothing typed, nothing dropped
    }
    connect(edit, &QTextEdit::textChanged, m_idle, qOverload<>(&QTimer::start));
    edit->installEventFilter(this);
    edit->viewport()->installEventFilter(this);   // a box dragged over a text lands as over its text-box
    return view;
}

QWidget* Editor::badgeRow(int page, int text, const TextLook& look)
{
    // Badges: what a diff says of it and who speaks; its comments are under its text. The id binds the text to its
    // words, and means nothing to the author.
    auto* row    = new QWidget;
    auto* badges = new QHBoxLayout(row);
    badges->setContentsMargins(0, 0, 0, 0);
    if (look.panel > 0) {
        auto* number = new QLabel(tr("Panel %1").arg(look.panel));
        number->setObjectName(QStringLiteral("panelNumber"));
        QFont bold = number->font();
        bold.setBold(true);
        number->setFont(bold);
        badges->addWidget(number);
    }
    if (!look.speaker.isEmpty()) {
        QWidget* chip = nullptr;
        if (m_readOnly) {
            chip = new QLabel(look.speaker);
        } else {
            auto* button = new QPushButton(look.speaker);
            button->setToolTip(tr("Who says it: click to change"));
            button->setCursor(Qt::PointingHandCursor);
            connect(button, &QPushButton::clicked, this, [this, page, text] { editSpeaker(page, text); });
            chip = button;
        }
        chip->setObjectName(QLatin1String(Script::k_speaker));   // what editSpeaker() puts its field in place of
        chip->setStyleSheet(chipStyle(look.colour));
        chip->setFixedHeight(chipHeight());
        badges->addWidget(chip);
    }
    if (look.marked)
        addMark(badges, look.mark, page, text);
    if (look.excluded) {
        badges->addWidget(badge(tr("kept out of the script")));
        if (!m_readOnly) {
            auto* back = new QPushButton(tr("Put back"));
            back->setObjectName(QStringLiteral("putBack"));
            back->setFlat(true);
            back->setToolTip(tr("The words are the strip's alone again, a difference to take or keep out."));
            connect(back, &QPushButton::clicked, this, [this, page, text] { deleteText(page, text); });
            badges->addWidget(back);
        }
    }
    if (badges->isEmpty())
        row->hide();   // nothing to say: the text stands at the top
    badges->addStretch();
    return row;
}

void Editor::addMark(QHBoxLayout* row, const Mark& mark, int page, int text)
{
    for (const bool right : {false, true}) {
        const QString& tip = right ? mark.right : mark.left;
        if (tip.isEmpty())
            continue;
        auto* arrow = new QToolButton;
        arrow->setObjectName(right ? QStringLiteral("arrowRight") : QStringLiteral("arrowLeft"));
        arrow->setText(QString(QChar(right ? k_rightArrow : k_leftArrow)));
        arrow->setToolTip(tip);
        connect(arrow, &QToolButton::clicked, this, [this, page, text, right] {
            commit();   // what was typed is said before the arrow changes the script
            emit arrowClicked(page, text, right);
        });
        row->addWidget(arrow);
    }
    if (!mark.badge.isEmpty()) {
        QLabel* state = badge(mark.badge);
        state->setForegroundRole(QPalette::Link);   // what the diff says stands out from what the text says
        row->addWidget(state);
    }
}

void Editor::pressArrow(int page, int text, bool right)
{
    const Mark mark = m_marks.value(page).value(text);
    if ((right ? mark.right : mark.left).isEmpty())
        return;   // no such arrow: nothing to take
    commit();     // what was typed is said before the arrow changes the script, as a click on it does
    emit arrowClicked(page, text, right);
}

std::pair<int, int> Editor::draggedBox(const QMimeData* data)
{
    const QList<QByteArray> said = data ? data->data(QString(k_boxMime)).split(' ') : QList<QByteArray>();
    bool                    page = false, text = true;
    const int at   = said.value(0).toInt(&page);
    const int whom = said.size() == 2 ? said[1].toInt(&text) : -1;
    return page && text && said.size() <= 2 ? std::pair{at, whom} : std::pair{-1, -1};
}

int Editor::middleAt(int y) const
{
    const int      page = pageAt(y);
    const QWidget* box  = m_pages[page].box;
    const int      top  = box->mapTo(m_content, QPoint()).y();
    return y < top + box->height() / k_bindMiddleOf || y > top + box->height() - box->height() / k_bindMiddleOf ? -1 : page;
}

void Editor::markInto(int page)
{
    const QWidget* box = m_pages[page].box;
    const QPoint   at  = box->mapTo(m_content, QPoint());
    m_dropLine->setGeometry(at.x(), at.y(), k_dropLineWidth, box->height());
    m_dropLine->raise();
    m_dropLine->show();
}

int Editor::bindTarget(int y) const
{
    if (m_dragged.page < 0 || m_dragged.text >= 0 || m_pages.isEmpty())
        return -1;
    const int page = middleAt(y);
    if (page < 0)
        return -1;
    const Script::PageState state = Script::compare(m_script, m_strip).pages[page];
    const bool empty = state.binding == Script::PageState::Binding::Bound && m_script.pages[page].texts.isEmpty();
    return empty && Script::pagesToBind(m_script, m_strip, m_dragged.page).contains(state.page) ? page : -1;
}

void Editor::startDrag(const Spot& dragged, QWidget* box)
{
    commit();
    m_dragged  = dragged;
    auto* drag = new QDrag(this);
    auto* data = new QMimeData;
    // It says which (draggedBox()): dropped on the strip beside it, a page-box may be bound to a page, a text-box
    // made a balloon.
    data->setData(QString(k_boxMime), dragged.text < 0
                                          ? QByteArray::number(dragged.page)
                                          : QByteArray::number(dragged.page) + ' ' + QByteArray::number(dragged.text));
    drag->setMimeData(data);
    drag->setPixmap(box->grab());
    drag->exec(Qt::MoveAction);
    m_dragged = {};
    m_dropLine->hide();
}

void Editor::startTake(int page, int text, QWidget* box)
{
    auto* drag = new QDrag(this);
    auto* data = new QMimeData;
    data->setData(QString(k_takeMime), QStringLiteral("%1 %2").arg(page).arg(text).toUtf8());
    drag->setMimeData(data);
    drag->setPixmap(box->grab());
    drag->exec(Qt::CopyAction);   // the file keeps it
}

int Editor::pageAt(int y) const
{
    int page = 0;
    while (page + 1 < m_pages.size() && m_pages[page + 1].box->mapTo(m_content, QPoint()).y() <= y)
        ++page;
    return page;
}

Editor::Spot Editor::dropAt(int y, QRect* line, bool pageBox) const
{
    const auto at     = [this](const QWidget* w) { return w->mapTo(m_content, QPoint()); };
    const auto lineAt = [&](const QWidget* across, int lineY) {
        *line = QRect(at(across).x(), lineY - k_dropLineWidth / 2, across->width(), k_dropLineWidth);
    };
    const auto middle = [&](const QWidget* w) { return at(w).y() + w->height() / 2; };
    const int  pages  = int(m_pages.size());

    if (pageBox) {   // before the first page-box whose middle is below
        int before = 0;
        while (before < pages && middle(m_pages[before].box) < y)
            ++before;
        const int      gap  = m_layout->spacing() / 2;
        const QWidget* last = m_pages.last().box;
        if (before < pages)
            lineAt(m_pages[before].box, at(m_pages[before].box).y() - gap);
        else
            lineAt(last, at(last).y() + last->height() + gap);
        return {before, -1};
    }

    // A text-box: into the page-box under it (the last one starting above it), before the first text-box whose
    // middle is below.
    const int              page   = pageAt(y);
    const QList<TextView>& texts  = m_pages[page].texts;
    int                    before = 0;
    while (before < texts.size() && (texts[before].box->isHidden() || middle(texts[before].box) < y))
        ++before;   // a hidden one (differences only) has no place to show: the drop goes past it
    if (m_dragged.page >= 0 && m_script.pages[m_dragged.page].texts.value(m_dragged.text).panel)
        before = Script::panelPlace(m_script.pages[page], before);
    const QWidget* below = before < texts.size() ? texts[before].box : m_pages[page].end;
    lineAt(below, at(below).y());
    return {page, before};
}

bool Editor::dragEvent(QWidget* target, QEvent* event)
{
    const QEvent::Type type    = event->type();
    const bool         content = target == m_content;
    if (type == QEvent::DragLeave) {
        m_dropLine->hide();
        scrollWhileDragging(target, nullptr);
        return content;   // a text's own drag of its words is the text's
    }
    if (type != QEvent::DragEnter && type != QEvent::DragMove && type != QEvent::Drop)
        return false;
    auto* drop = static_cast<QDropEvent*>(event);
    if (drop->mimeData()->hasFormat(QString(k_takeMime)) || drop->mimeData()->hasFormat(QString(k_boxMime)))
        scrollWhileDragging(target, type == QEvent::Drop ? nullptr : drop);
    if (drop->mimeData()->hasFormat(QString(k_takeMime)))
        return takeEvent(target, drop);
    if (!drop->mimeData()->hasFormat(QString(k_boxMime)))
        return false;   // words dragged into a text: the text's
    if (m_dragged.page < 0 || m_pages.isEmpty()) {
        drop->ignore();
        return true;
    }

    const int y = target->mapTo(m_content, drop->position().toPoint()).y();
    // A free page-box on the middle of an empty one it may be bound to: bound (C58), the target marked by a bar.
    if (const int onto = bindTarget(y); onto >= 0) {
        drop->acceptProposedAction();
        if (type != QEvent::Drop) {
            markInto(onto);
            return true;
        }
        m_dropLine->hide();
        const int from = std::exchange(m_dragged, Spot{}).page;
        QTimer::singleShot(0, this, [this, from, onto] {
            if (Script::bind(m_script, m_strip, from, Script::compare(m_script, m_strip).pages[onto].page))
                changed(tr("Bind script page"));
        });
        return true;
    }
    QRect      line;
    const Spot to = dropAt(y, &line, m_dragged.text < 0);
    drop->acceptProposedAction();
    if (type != QEvent::Drop) {
        m_dropLine->setGeometry(line);
        m_dropLine->raise();
        m_dropLine->show();
        return true;
    }

    m_dropLine->hide();
    const Spot from = std::exchange(m_dragged, Spot{});
    // Changed once the drag is over: the box dragged is part of the content rebuilt.
    QTimer::singleShot(0, this, [this, from, to] {
        const bool panel = from.text >= 0 && m_script.pages[from.page].texts[from.text].panel;
        if (from.text < 0 ? Script::movePage(m_script, from.page, to.page)
                          : Script::moveText(m_script, from.page, from.text, to.page, to.text))
            changed(from.text < 0 ? tr("Move script page") : panel ? tr("Move panel") : tr("Move script text"));
    });
    return true;
}

void Editor::scrollWhileDragging(const QWidget* target, const QDropEvent* drop)
{
    const QWidget* view = m_scroll->viewport();
    m_dragStep          = drop ? Diff::edgeScroll(target->mapTo(view, drop->position().toPoint()).y(), view->height(),
                                                  k_dragScrollEdge, k_dragScrollFastest)
                               : 0;
    if (m_dragStep == 0)
        m_dragScroll->stop();
    else if (!m_dragScroll->isActive())
        m_dragScroll->start();
}

bool Editor::takeEvent(QWidget* target, QDropEvent* drop)
{
    if (m_readOnly || m_pages.isEmpty()) {
        drop->ignore();
        return true;
    }
    const QStringList from = QString::fromUtf8(drop->mimeData()->data(QString(k_takeMime))).split(QLatin1Char(' '));
    if (from.size() != 2) {
        drop->ignore();
        return true;
    }
    const int page = from[0].toInt(), text = from[1].toInt();
    const int y = target->mapTo(m_content, drop->position().toPoint()).y();
    // A page-box on the middle of one here: the two are to be one.
    if (const int onto = text < 0 ? middleAt(y) : -1; onto >= 0) {
        drop->acceptProposedAction();
        if (drop->type() != QEvent::Drop) {
            markInto(onto);
            return true;
        }
        m_dropLine->hide();
        QTimer::singleShot(0, this, [this, page, onto] { emit pageDropped(page, onto); });
        return true;
    }
    // Where it would land, marked by a line across: a text-box between two text-boxes (the owner moves it as little
    // as the order needs), a page-box between two page-boxes.
    QRect      line;
    const Spot to = dropAt(y, &line, text < 0);
    drop->acceptProposedAction();
    if (drop->type() != QEvent::Drop) {
        m_dropLine->setGeometry(line);
        m_dropLine->raise();
        m_dropLine->show();
        return true;
    }
    m_dropLine->hide();
    // Said once the drag is over: what it changes rebuilds the content it was dropped on.
    QTimer::singleShot(0, this, [this, page, text, to] { emit textDropped(page, text, to.page, to.text); });
    return true;
}

}  // namespace ScriptEdit
