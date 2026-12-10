#include "scripteditor.hpp"

#include <QAbstractTextDocumentLayout>
#include <QApplication>
#include <QDrag>
#include <QDropEvent>
#include <QEvent>
#include <QFrame>
#include <QHBoxLayout>
#include <QIcon>
#include <QLabel>
#include <QMenu>
#include <QMimeData>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollArea>
#include <QScrollBar>
#include <QTextEdit>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>

#include <functional>
#include <utility>

namespace ScriptEdit {

namespace {

//! A pause this long in typing says what was typed, so an undo step is a train of thought, not a keystroke.
constexpr int k_typingPauseMs = 800;

//! How much of a comment a text-box's badge shows; the whole is in its tooltip.
constexpr int k_commentPreview = 40;

//! The drag's own data: a box of this editor, which nothing else accepts.
constexpr QLatin1StringView k_boxMime{"application/x-platemaker-script-box"};

//! A text-box of a diff's other side dragged out to be taken: its page-box and place, as "page text".
constexpr QLatin1StringView k_takeMime{"application/x-platemaker-script-take"};

//! How thick the line showing where a dragged box would land is.
constexpr int k_dropLineWidth = 2;

//! The grip a box is dragged by (≡).
constexpr char16_t k_gripGlyph = 0x2261;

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

//! A handle that starts a drag once the mouse pressed on it has moved far enough.
class Grip : public QLabel
{
public:
    Grip(const QString& tooltip, std::function<void()> start)
        : QLabel(QString(QChar(k_gripGlyph))), m_start(std::move(start))
    {
        setToolTip(tooltip);
        setCursor(Qt::OpenHandCursor);
        setForegroundRole(QPalette::PlaceholderText);
    }

protected:
    void mousePressEvent(QMouseEvent* event) override { m_pressed = event->position().toPoint(); }
    void mouseMoveEvent(QMouseEvent* event) override
    {
        if ((event->buttons() & Qt::LeftButton)
            && (event->position().toPoint() - m_pressed).manhattanLength() >= QApplication::startDragDistance())
            m_start();
    }

private:
    std::function<void()> m_start;
    QPoint                m_pressed;
};

using MenuMaker = std::function<QMenu*(QWidget*)>;

//! The ⋮ button that opens the menu @p make makes, when clicked: so it shows the script as it is then.
QToolButton* menuButton(const QString& tooltip, const MenuMaker& make)
{
    auto* button = new QToolButton;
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
    m_import->setToolTip(tr("Reads a script written elsewhere. Into a script with text, it opens a diff first. The "
                            "file itself is left as it is."));
    m_export = new QPushButton(tr("Export a copy…"));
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

    m_idle = new QTimer(this);
    m_idle->setSingleShot(true);
    m_idle->setInterval(k_typingPauseMs);
    connect(m_idle, &QTimer::timeout, this, &Editor::commit);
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
    m_marks.clear();
    m_headers.clear();
    m_absent.clear();
    rebuild();
}

void Editor::setMarks(const QList<QList<Mark>>& marks, const QStringList& headers, const QList<Absent>& absent)
{
    m_marks   = marks;
    m_headers = headers;
    m_absent  = absent;
    rebuild();
}

void Editor::setReadOnly(bool readOnly)
{
    m_readOnly = readOnly;
    m_bar->setVisible(!m_readOnly && !m_inDiff);
    rebuild();
}

void Editor::setInDiff(bool inDiff)
{
    m_inDiff = inDiff;
    m_bar->setVisible(!m_readOnly && !m_inDiff);
}

std::pair<int, int> Editor::pageSpan(int page) const
{
    if (page < 0 || page >= m_pageBoxes.size())
        return {0, 0};
    const QWidget* box = m_pageBoxes[page];
    return {box->mapTo(m_content, QPoint()).y(), box->height()};
}

std::pair<int, int> Editor::textSpan(int page, int text) const
{
    if (page < 0 || page >= m_textBoxes.size() || text < 0 || text >= m_textBoxes[page].size())
        return {0, 0};
    const QWidget* box = m_textBoxes[page][text];
    return {box->mapTo(m_content, QPoint()).y(), box->height()};
}

std::pair<int, int> Editor::absentSpan(int absent) const
{
    const QWidget* box = m_absentBoxes.value(absent);
    if (!box)
        return {0, 0};
    return {box->mapTo(m_content, QPoint()).y(), box->height()};
}

bool Editor::editing() const
{
    if (m_idle->isActive())
        return true;
    for (const Field& f : m_fields)
        if (f.edit->hasFocus())
            return true;
    return false;
}

void Editor::commit()
{
    m_idle->stop();
    bool typed = false;
    for (const Field& f : std::as_const(m_fields)) {
        QString&      text = m_script.pages[f.page].texts[f.text].text;
        const QString now  = f.edit->toPlainText();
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
    emit edited(m_script, undoText);
    rebuild();
}

bool Editor::eventFilter(QObject* watched, QEvent* event)
{
    if (auto* target = qobject_cast<QWidget*>(watched); target && dragEvent(target, event))
        return true;
    if (event->type() == QEvent::FocusOut)
        commit();
    return QWidget::eventFilter(watched, event);
}

void Editor::rebuild()
{
    const int scrolled = m_scroll->verticalScrollBar()->value();
    m_fields.clear();
    m_pageBoxes.clear();
    m_textBoxes.clear();
    m_pageEnds.clear();
    m_pageTitles.clear();
    m_absentBoxes = QList<QWidget*>(m_absent.size(), nullptr);
    m_content = new QWidget;
    m_content->setLayoutDirection(Qt::LeftToRight);   // read left to right, wherever a diff puts the scroll bar
    m_layout  = new QVBoxLayout(m_content);
    m_content->setAcceptDrops(true);
    m_content->installEventFilter(this);

    if (!m_exists) {
        m_layout->addWidget(new QLabel(tr("This project has no script yet.")));
        auto* create = new QPushButton(tr("Create script"));
        create->setEnabled(!m_strip.pages.isEmpty());
        if (m_strip.pages.isEmpty())
            create->setToolTip(tr("Add pages to the project first: the script starts with one page-box per page."));
        connect(create, &QPushButton::clicked, this, &Editor::createRequested);
        m_layout->addWidget(create, 0, Qt::AlignLeft);
    } else {
        const QList<Script::PageState> pages = Script::compare(m_script, m_strip).pages;
        for (int p = 0; p < m_script.pages.size(); ++p)
            m_layout->addWidget(pageBox(p, pages[p]));
        if (m_script.pages.isEmpty()) {
            m_layout->addWidget(new QLabel(tr("This script has no pages.")));
            auto* add = new QPushButton(tr("Add page"));
            connect(add, &QPushButton::clicked, this, [this] {
                commit();
                m_script.pages.append(Script::Page{});
                changed(tr("Add script page"));
            });
            m_layout->addWidget(add, 0, Qt::AlignLeft);
        }
    }
    m_layout->addStretch();

    m_export->setEnabled(m_exists);

    m_dropLine = new QWidget(m_content);   // outside the layout: laid over it while a box is dragged
    m_dropLine->setBackgroundRole(QPalette::Highlight);
    m_dropLine->setAutoFillBackground(true);
    m_dropLine->hide();

    // The old content goes later: this may run from a click on one of its buttons.
    if (QWidget* old = m_scroll->takeWidget())
        old->deleteLater();
    m_scroll->setWidget(m_content);
    m_scroll->verticalScrollBar()->setValue(scrolled);

    for (const Field& f : std::as_const(m_fields))
        if (f.page == m_focusAfter.page && f.text == m_focusAfter.text) {
            f.edit->setFocus();
            m_scroll->ensureWidgetVisible(f.edit);
        }
    m_focusAfter = {};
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
    menu->addAction(tr("Add text"), this, [this, page] { addText(page, int(m_script.pages[page].texts.size())); });
    menu->addSeparator();
    menu->addAction(tr("Add page before"), this, [this, page] {
        commit();
        m_script.pages.insert(page, Script::Page{});
        changed(tr("Add script page"));
    });
    menu->addAction(tr("Add page after"), this, [this, page] {
        commit();
        m_script.pages.insert(page + 1, Script::Page{});
        changed(tr("Add script page"));
    });
    menu->addSeparator();
    QAction* remove = menu->addAction(tr("Delete page"), this, [this, page] {
        commit();
        m_script.pages.removeAt(page);
        changed(tr("Delete script page"));
    });
    if (Script::compare(m_script, m_strip).pages[page].binding == Script::PageState::Binding::Bound) {
        remove->setEnabled(false);
        remove->setToolTip(tr("It stands for a page of the strip: it goes when that page is removed."));
    }
    return menu;
}

QMenu* Editor::textMenu(int page, int text, QWidget* parent)
{
    auto* menu = new QMenu(parent);
    if (m_readOnly) {   // a file's text: only a copy of it goes anywhere
        menu->addAction(tr("Copy to…"), this, [this, page, text] { emit copyRequested(page, text); });
        return menu;
    }
    menu->addAction(tr("Add text before"), this, [this, page, text] { addText(page, text); });
    menu->addAction(tr("Add text after"), this, [this, page, text] { addText(page, text + 1); });
    menu->addSeparator();
    menu->addAction(tr("Delete text"), this, [this, page, text] {
        commit();
        m_script.pages[page].texts.removeAt(text);
        changed(tr("Delete script text"));
    });
    return menu;
}

void Editor::addText(int page, int before)
{
    commit();
    m_script.pages[page].texts.insert(before, Script::Text{});
    m_focusAfter = {page, before};
    changed(tr("Add script text"));
}

QWidget* Editor::pageBox(int page, const Script::PageState& state)
{
    auto* box = new QFrame;
    box->setFrameShape(QFrame::StyledPanel);
    auto*           layout = new QVBoxLayout(box);
    const MenuMaker menu   = [this, page](QWidget* parent) { return pageMenu(page, parent); };
    if (!m_readOnly)
        openOnRightClick(box, menu);

    auto*      top   = new QHBoxLayout;
    const bool bound = state.binding == Script::PageState::Binding::Bound;
    if (!bound && !m_readOnly)   // a bound page-box stands where its strip page does
        top->addWidget(new Grip(tr("Drag to move this page"), [this, page, box] { startDrag({page, -1}, box); }));
    const bool headed = m_headers.size() == m_script.pages.size();
    m_pageTitles.append(headed ? m_headers[page] : headerOf(state));
    auto* header = new QLabel(m_pageTitles.last());
    QFont      bold   = header->font();
    bold.setBold(true);
    header->setFont(bold);
    if (!bound && !headed)
        header->setForegroundRole(QPalette::PlaceholderText);
    top->addWidget(header);
    top->addStretch();
    if (!m_readOnly)
        top->addWidget(menuButton(tr("Page actions"), menu));
    layout->addLayout(top);

    m_textBoxes.append(QList<QWidget*>());
    const Script::Page& p = m_script.pages[page];
    // What the other side has alone stands where it would come: before the text-box it names, or last.
    const auto absentBefore = [&](int t, bool last) {
        for (int a = 0; a < m_absent.size(); ++a)
            if (m_absent[a].page == page && (m_absent[a].before == t || (last && m_absent[a].before > t)))
                layout->addWidget(absentBox(a));
    };
    for (int t = 0; t < p.texts.size(); ++t) {
        absentBefore(t, false);
        layout->addWidget(textBox(page, t));
    }
    absentBefore(int(p.texts.size()), true);

    auto* end    = new QWidget;
    auto* endRow = new QHBoxLayout(end);
    endRow->setContentsMargins(0, 0, 0, 0);
    if (p.texts.isEmpty())
        endRow->addWidget(badge(tr("No text on this page yet.")));
    if (!m_readOnly) {
        auto* add = new QPushButton(tr("Add text"));
        add->setFlat(true);
        connect(add, &QPushButton::clicked, this,
                [this, page] { addText(page, int(m_script.pages[page].texts.size())); });
        endRow->addWidget(add);
    }
    endRow->addStretch();
    layout->addWidget(end);

    m_pageBoxes.append(box);
    m_pageEnds.append(end);
    return box;
}

QWidget* Editor::absentBox(int absent)
{
    auto* box = new QFrame;
    box->setFrameShape(QFrame::StyledPanel);
    auto* layout = new QVBoxLayout(box);
    auto* row    = new QHBoxLayout;
    auto* take   = new QToolButton;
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
    auto* keep = new QPushButton(tr("Keep out of the script"));
    keep->setFlat(true);
    keep->setToolTip(tr("Says the script leaves these words out: a sign in the art, a sound effect."));
    connect(keep, &QPushButton::clicked, this, [this, absent] {
        commit();
        emit absentClicked(absent, true);
    });
    row->addWidget(keep);
    layout->addLayout(row);
    auto* text = new QLabel(m_absent[absent].text);
    text->setTextFormat(Qt::PlainText);
    text->setWordWrap(true);
    text->setForegroundRole(QPalette::PlaceholderText);
    layout->addWidget(text);
    m_absentBoxes[absent] = box;
    return box;
}

QWidget* Editor::textBox(int page, int text)
{
    const Script::Text& t = m_script.pages[page].texts[text];
    auto*               box = new QFrame;
    box->setFrameShape(QFrame::Box);
    box->setFrameShadow(QFrame::Plain);
    auto*           layout = new QVBoxLayout(box);
    const MenuMaker menu   = [this, page, text](QWidget* parent) { return textMenu(page, text, parent); };
    openOnRightClick(box, menu);

    // Badges: what a diff says of it, who speaks and whether there is a comment. The id binds the text to its
    // words, and means nothing to the author.
    auto* badges = new QHBoxLayout;
    if (page < m_marks.size() && text < m_marks[page].size()) {
        const Mark& mark = m_marks[page][text];
        if (m_differencesOnly && mark.badge.isEmpty())
            box->hide();   // in step: kept, so every place still has its box, and not shown
        if (mark.drag)
            badges->addWidget(new Grip(tr("Drag onto a page-box of the script to take it there"),
                                       [this, page, text, box] { startTake(page, text, box); }));
        for (const bool right : {false, true}) {
            const QString& tip = right ? mark.right : mark.left;
            if (tip.isEmpty())
                continue;
            auto* arrow = new QToolButton;
            arrow->setText(QString(QChar(right ? k_rightArrow : k_leftArrow)));
            arrow->setToolTip(tip);
            connect(arrow, &QToolButton::clicked, this, [this, page, text, right] {
                commit();   // what was typed is said before the arrow changes the script
                emit arrowClicked(page, text, right);
            });
            badges->addWidget(arrow);
        }
        if (!mark.badge.isEmpty()) {
            QLabel* state = badge(mark.badge);
            state->setForegroundRole(QPalette::Link);   // what the diff says stands out from what the text says
            badges->addWidget(state);
        }
    }
    if (!m_readOnly)
        badges->addWidget(
            new Grip(tr("Drag to move this text"), [this, page, text, box] { startDrag({page, text}, box); }));
    const QString speaker = Script::valueOf(t.meta, Script::k_speaker);
    if (!speaker.isEmpty())
        badges->addWidget(badge(speaker));
    QStringList comments;
    for (const Script::Entry& e : t.meta)
        if (e.kind == Script::Entry::Kind::Comment)
            comments << e.value;
    if (!comments.isEmpty()) {
        const QString all   = comments.join(QLatin1Char('\n'));
        QString       shown = all.section(QLatin1Char('\n'), 0, 0);
        if (shown.size() > k_commentPreview || all.contains(QLatin1Char('\n')))
            shown = shown.left(k_commentPreview) + QChar(k_ellipsis);
        badges->addWidget(badge(QStringLiteral("[[") + shown + QStringLiteral("]]"), all));
    }
    const bool excluded = Script::valueOf(t.meta, Script::k_script).compare(Script::k_no, Qt::CaseInsensitive) == 0;
    if (excluded)
        badges->addWidget(badge(tr("kept out of the script")));
    badges->addStretch();
    badges->addWidget(menuButton(tr("Text actions"), menu));
    layout->addLayout(badges);
    m_textBoxes.last().append(box);

    if (excluded)
        return box;   // its words are not in the script: no text to edit

    auto* edit = new QTextEdit;
    edit->setAcceptRichText(false);
    edit->setPlainText(t.text);
    edit->setFrameShape(QFrame::NoFrame);
    edit->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    edit->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    // As tall as its text: the page-box, not each text, scrolls. A fixed height alone still lets the edit's Expanding
    // policy make its text-box and page-box take a share of a short side's spare height; Fixed keeps them as tall as
    // their content.
    edit->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
    const auto fit = [edit] {
        edit->setFixedHeight(int(edit->document()->size().height()) + 2 * edit->frameWidth());
    };
    connect(edit->document()->documentLayout(), &QAbstractTextDocumentLayout::documentSizeChanged, edit, fit);
    fit();
    if (m_readOnly) {
        edit->setReadOnly(true);
        layout->addWidget(edit);
        return box;   // nothing typed, nothing dropped
    }
    connect(edit, &QTextEdit::textChanged, m_idle, qOverload<>(&QTimer::start));
    edit->installEventFilter(this);
    edit->viewport()->installEventFilter(this);   // a box dragged over a text lands as over its text-box
    layout->addWidget(edit);
    m_fields.append({page, text, edit});
    return box;
}

void Editor::startDrag(const Spot& dragged, QWidget* box)
{
    commit();
    m_dragged  = dragged;
    auto* drag = new QDrag(this);
    auto* data = new QMimeData;
    data->setData(QString(k_boxMime), {});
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
    while (page + 1 < m_pageBoxes.size() && m_pageBoxes[page + 1]->mapTo(m_content, QPoint()).y() <= y)
        ++page;
    return page;
}

Editor::Spot Editor::dropAt(int y, QRect* line) const
{
    const auto at     = [this](const QWidget* w) { return w->mapTo(m_content, QPoint()); };
    const auto lineAt = [&](const QWidget* across, int lineY) {
        *line = QRect(at(across).x(), lineY - k_dropLineWidth / 2, across->width(), k_dropLineWidth);
    };
    const auto middle = [&](const QWidget* w) { return at(w).y() + w->height() / 2; };
    const int  pages  = int(m_pageBoxes.size());

    if (m_dragged.text < 0) {   // a page-box: before the first page-box whose middle is below
        int before = 0;
        while (before < pages && middle(m_pageBoxes[before]) < y)
            ++before;
        const int gap = m_layout->spacing() / 2;
        if (before < pages)
            lineAt(m_pageBoxes[before], at(m_pageBoxes[before]).y() - gap);
        else
            lineAt(m_pageBoxes.last(), at(m_pageBoxes.last()).y() + m_pageBoxes.last()->height() + gap);
        return {before, -1};
    }

    // A text-box: into the page-box under it (the last one starting above it), before the first text-box whose
    // middle is below.
    const int              page   = pageAt(y);
    const QList<QWidget*>& texts  = m_textBoxes[page];
    int                    before = 0;
    while (before < texts.size() && (texts[before]->isHidden() || middle(texts[before]) < y))
        ++before;   // a hidden one (differences only) has no place to show: the drop goes past it
    const QWidget* below = before < texts.size() ? texts[before] : m_pageEnds[page];
    lineAt(below, at(below).y());
    return {page, before};
}

bool Editor::dragEvent(QWidget* target, QEvent* event)
{
    const QEvent::Type type    = event->type();
    const bool         content = target == m_content;
    if (type == QEvent::DragLeave) {
        m_dropLine->hide();
        return content;   // a text's own drag of its words is the text's
    }
    if (type != QEvent::DragEnter && type != QEvent::DragMove && type != QEvent::Drop)
        return false;
    auto* drop = static_cast<QDropEvent*>(event);
    if (drop->mimeData()->hasFormat(QString(k_takeMime)))
        return takeEvent(target, drop);
    if (!drop->mimeData()->hasFormat(QString(k_boxMime)))
        return false;   // words dragged into a text: the text's
    if (m_dragged.page < 0 || m_pageBoxes.isEmpty()) {
        drop->ignore();
        return true;
    }

    QRect      line;
    const Spot to = dropAt(target->mapTo(m_content, drop->position().toPoint()).y(), &line);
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
        if (from.text < 0 ? Script::movePage(m_script, from.page, to.page)
                          : Script::moveText(m_script, from.page, from.text, to.page, to.text))
            changed(from.text < 0 ? tr("Move script page") : tr("Move script text"));
    });
    return true;
}

bool Editor::takeEvent(QWidget* target, QDropEvent* drop)
{
    if (m_readOnly || m_pageBoxes.isEmpty()) {
        drop->ignore();
        return true;
    }
    // The page-box under it, marked by a bar down its side: where in it, the order says (the owner's).
    const int      onto = pageAt(target->mapTo(m_content, drop->position().toPoint()).y());
    const QWidget* box  = m_pageBoxes[onto];
    const QPoint   at   = box->mapTo(m_content, QPoint());
    drop->acceptProposedAction();
    if (drop->type() != QEvent::Drop) {
        m_dropLine->setGeometry(at.x(), at.y(), k_dropLineWidth, box->height());
        m_dropLine->raise();
        m_dropLine->show();
        return true;
    }
    m_dropLine->hide();
    const QStringList from = QString::fromUtf8(drop->mimeData()->data(QString(k_takeMime))).split(QLatin1Char(' '));
    if (from.size() != 2)
        return true;
    const int page = from[0].toInt(), text = from[1].toInt();
    // Said once the drag is over: what it changes rebuilds the content it was dropped on.
    QTimer::singleShot(0, this, [this, page, text, onto] { emit textDropped(page, text, onto); });
    return true;
}

}  // namespace ScriptEdit
