#include "storyboardpage.hpp"

#include "storyboard.hpp"
#include "storyboardstrip.hpp"
#include "cutdialog.hpp"
#include "scripteditor.hpp"

#include <QCheckBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QSplitter>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

namespace {

constexpr double k_percent      = 100.0;
constexpr int    k_farthest     = 99999;   //!< The boxes' range, in drawing pixels: past any measure in use.
constexpr int    k_measureStep  = 10;
constexpr int    k_zoomStep     = 5;

}  // namespace

StoryboardPage::StoryboardPage(QWidget* parent) : QWidget(parent), m_strip(new StoryboardStrip), m_editor(new ScriptEdit::Editor)
{
    m_editor->setInDiff(true);   // no Import… or Export… here: they are the Script page's

    const auto box = [this](const char* name, const QString& tip, int low, int high, int step) {
        auto* b = new QSpinBox;
        b->setObjectName(QLatin1StringView(name));
        b->setRange(low, high);
        b->setSingleStep(step);
        b->setKeyboardTracking(false);   // typed, it applies on Enter
        b->setToolTip(tip);
        return b;
    };
    m_zoom = box("storyboardZoom", tr("How large the strip is shown: 100 % is one pixel of your drawing per screen pixel."), 5, 200, k_zoomStep);
    m_zoom->setSuffix(tr(" %"));
    auto* fit = new QPushButton(tr("Fit"));
    fit->setObjectName(QStringLiteral("storyboardFit"));
    fit->setToolTip(tr("The strip as wide as the view"));
    m_add = new QPushButton(tr("Add panel"));
    m_add->setObjectName(QStringLiteral("storyboardAddPanel"));
    m_cut = new QPushButton(tr("Cut into pages…"));
    m_cut->setObjectName(QStringLiteral("storyboardCut"));
    m_cut->setToolTip(tr("Parts the strip into the pages you will draw, between the panels"));
    m_length = new QLabel;
    m_length->setEnabled(false);   // muted

    const QString px = tr("In pixels of your drawing. Alt while dragging leaves what is below in place.");
    m_gap    = box("storyboardGap", tr("From the lowest edge above it; below zero, beside or over it.") + u' ' + px, -k_farthest, k_farthest, k_measureStep);
    m_left   = box("storyboardLeft", tr("From the strip's left edge.") + u' ' + px, -k_farthest, k_farthest, k_measureStep);
    m_width  = box("storyboardWidth", px, 1, k_farthest, k_measureStep);
    m_height = box("storyboardHeight", px, 1, k_farthest, k_measureStep);
    m_border = new QCheckBox(tr("Border"));
    m_border->setObjectName(QStringLiteral("storyboardBorder"));
    m_border->setToolTip(tr("A line drawn round the panel. Without it the panel still ends there."));

    auto* view = new QHBoxLayout;
    view->addWidget(m_zoom);
    view->addWidget(fit);
    view->addWidget(m_add);
    view->addWidget(m_cut);
    view->addStretch();
    view->addWidget(m_length);
    auto* measures = new QHBoxLayout;
    for (const auto& [text, b] : {std::pair{tr("Gap"), m_gap}, {tr("Left"), m_left}, {tr("Width"), m_width}, {tr("Height"), m_height}}) {
        measures->addWidget(new QLabel(text));
        measures->addWidget(b);
    }
    measures->addWidget(m_border);
    measures->addStretch();

    auto* side  = new QWidget;
    auto* sides = new QVBoxLayout(side);
    sides->setContentsMargins(0, 0, 0, 0);
    sides->addWidget(m_strip, 1);
    sides->addLayout(view);
    sides->addLayout(measures);
    auto* split = new QSplitter;
    split->addWidget(side);
    split->addWidget(m_editor);
    split->setSizes({QWIDGETSIZE_MAX, QWIDGETSIZE_MAX});   // halves, until the author moves the line between
    split->setStretchFactor(0, 1);
    split->setStretchFactor(1, 1);
    split->setChildrenCollapsible(false);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(split);

    connect(m_strip, &StoryboardStrip::edited, this, &StoryboardPage::edited);
    connect(m_strip, &StoryboardStrip::pickedByHand, this, [this](int panel) { pick(panel, false); });
    connect(m_strip, &StoryboardStrip::describeRequested, this, [this](int panel) {
        if (const auto [page, text] = placeOf(panel); page >= 0)
            m_editor->reveal(page, text, true);
    });
    connect(m_strip, &StoryboardStrip::zoomChanged, this, [this] {
        const QSignalBlocker quiet(m_zoom);
        m_zoom->setValue(int(std::lround(m_strip->zoom() * k_percent)));
    });
    connect(m_zoom, &QSpinBox::valueChanged, this, [this](int percent) { m_strip->setZoom(percent / k_percent); });
    connect(fit, &QPushButton::clicked, m_strip, &StoryboardStrip::fit);
    connect(m_add, &QPushButton::clicked, this, &StoryboardPage::addPanel);
    connect(m_cut, &QPushButton::clicked, this, &StoryboardPage::cutPages);
    for (const QSpinBox* b : {m_gap, m_left, m_width, m_height})
        connect(b, &QSpinBox::valueChanged, this, &StoryboardPage::setMeasures);
    connect(m_border, &QCheckBox::toggled, this, &StoryboardPage::setMeasures);

    connect(m_editor, &ScriptEdit::Editor::edited, this, &StoryboardPage::edited);
    connect(m_editor, &ScriptEdit::Editor::createRequested, this, &StoryboardPage::createRequested);
    connect(m_editor, &ScriptEdit::Editor::textFocused, this,
            [this](int page, int text) { pick(Storyboard::panelAt(m_strip->panels(), page, text), true); });
    showMeasures();
}

void StoryboardPage::setScript(const Script::Document& script, const Script::Strip& strip, const QStringList& fileNames,
                        bool exists, const Storyboard::Drawing& drawing)
{
    m_script       = script;
    m_exists       = exists;
    m_drawing      = drawing;
    m_editor->setScript(script, strip, fileNames, exists);
    m_strip->setScript(script, drawing);
    m_strip->setTallest(CutDialog::savedRules(drawing).tallest());
    m_add->setEnabled(exists);
    m_add->setToolTip(exists ? tr("After the picked panel, or the last") : tr("Make the script first, beside."));
    m_cut->setEnabled(!m_strip->panels().isEmpty());
    const auto pages = Storyboard::pagesOf(script);
    const auto cut   = std::count_if(pages.cbegin(), pages.cend(), [](const Storyboard::Page& p) { return p.bottom.has_value(); });
    m_length->setText(m_strip->panels().isEmpty()
                          ? tr("No panels yet")
                          : (cut > 0 ? tr("%n page(s), ", nullptr, int(cut)) : QString())
                                + tr("%n panel(s), %1 px", nullptr, int(m_strip->panels().size()))
                                .arg(QLocale().toString(qlonglong(std::llround(Storyboard::lengthOf(m_strip->panels()) * drawing.width)))));
    showMeasures();
}

void StoryboardPage::showEvent(QShowEvent* event)
{
    QWidget::showEvent(event);
    emit shown();
    if (!m_fitted)   // once laid out: the view has its width then
        QTimer::singleShot(0, this, [this] {
            if (!std::exchange(m_fitted, true))
                m_strip->fitPanels();
        });
}

std::pair<int, int> StoryboardPage::placeOf(int panel) const
{
    const auto& panels = m_strip->panels();
    return panel >= 0 && panel < panels.size() ? std::pair{panels[panel].page, panels[panel].text} : std::pair{-1, -1};
}

void StoryboardPage::pick(int panel, bool fromScript)
{
    if (fromScript)
        m_strip->pick(panel, true);
    const auto [page, text] = placeOf(panel);
    m_editor->setSelected(page < 0 ? QList<std::pair<int, int>>{} : QList<std::pair<int, int>>{{page, text}});
    if (!fromScript && page >= 0)
        m_editor->reveal(page, text, false);
    showMeasures();
}

void StoryboardPage::showMeasures()
{
    const auto& panels = m_strip->panels();
    const int   panel  = m_strip->picked();
    const bool  any    = panel >= 0 && panel < panels.size();
    const auto  frame  = any ? panels[panel].frame : Storyboard::Frame{};
    for (const auto& [b, v] : {std::pair{m_gap, frame.gap}, {m_left, frame.left}, {m_width, frame.width}, {m_height, frame.height}}) {
        const QSignalBlocker quiet(b);
        b->setValue(int(std::lround(v * m_drawing.width)));
        b->setEnabled(any);
    }
    const QSignalBlocker quiet(m_border);
    m_border->setChecked(frame.border);
    m_border->setEnabled(any);
}

void StoryboardPage::setMeasures()
{
    const auto& panels = m_strip->panels();
    const int   panel  = m_strip->picked();
    if (panel < 0 || panel >= panels.size() || m_drawing.width <= 0)
        return;
    // Only what was changed: the others keep the hundredths of a per cent a pixel does not show.
    Storyboard::Frame       frame = panels[panel].frame;
    const Storyboard::Frame was   = frame;
    const auto        take  = [this](const QSpinBox* b, double& into) {
        if (b->value() != int(std::lround(into * m_drawing.width)))
            into = double(b->value()) / m_drawing.width;
    };
    take(m_gap, frame.gap);
    take(m_left, frame.left);
    take(m_width, frame.width);
    take(m_height, frame.height);
    frame.width            = std::max(frame.width, Storyboard::k_minSide);
    frame.height           = std::max(frame.height, Storyboard::k_minSide);
    const bool border      = m_border->isChecked();
    const bool borderAlone = border != was.border;
    frame.border           = border;
    Script::Document script = m_script;
    Storyboard::setFrame(script, panel, frame);
    if (!(script == m_script))
        emit edited(script, borderAlone ? (border ? tr("Draw the border of panel %1") : tr("Leave out the border of panel %1")).arg(panel + 1)
                                        : tr("Change the frame of panel %1").arg(panel + 1));
}

void StoryboardPage::addPanel()
{
    Script::Document script = m_script;
    const auto [page, text] = Storyboard::addPanel(script, m_strip->picked());
    emit edited(script, tr("Add panel"));
    // Given back with it (setScript()): picked, and typed in.
    m_strip->pick(Storyboard::panelAt(m_strip->panels(), page, text), true);
    showMeasures();
    m_editor->reveal(page, text, true);
}

void StoryboardPage::cutPages()
{
    CutDialog ask(m_script, m_drawing, this);
    if (ask.exec() == QDialog::Accepted && !(ask.script() == m_script))
        emit edited(ask.script(), ask.removed() ? tr("Remove the cuts") : tr("Cut into pages"));
    m_strip->setTallest(CutDialog::savedRules(m_drawing).tallest());
}
