#include "storyboardcolumn.hpp"

#include "barbutton.hpp"
#include "collapsiblesection.hpp"
#include "numberbox.hpp"
#include "scenestore.hpp"
#include "scrolledpage.hpp"
#include "splitterhandles.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QGridLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLocale>
#include <QPushButton>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTreeWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <array>
#include <cmath>

namespace {

constexpr double k_percent       = 100.0;
constexpr int    k_farthest      = 99999;   //!< The boxes' range, in pixels: past any measure in use.
constexpr int    k_measureStep   = 10;
constexpr int    k_heightStep    = 160;     //!< Of a page's height.
constexpr int    k_shortestSide  = 100;     //!< Of a page, and the drawing program's limits.
constexpr int    k_mostGapChange = 25;      //!< Per cent: past it the author's rhythm is not theirs any more.
constexpr double k_sameShare     = 1e-6;    //!< Of a per cent: rounding does not make 5 % read as 6.
constexpr int    k_likeLetters   = 12;      //!< How much of a profile's name the column must have room for.
constexpr int    k_previewDelay  = 150;     //!< In ms: a held arrow or typing is over by then.

// The zoom, in per cent of the drawing's pixels: its bounds, where its box's bar ends, and what its buttons add.
constexpr int k_minZoom = 5, k_maxZoom = 200, k_zoomBarMax = 100, k_zoomStep = 5;

// Where the author's choices are remembered.
const QString k_gapsKey(QStringLiteral("storyboard/gapChange")), k_sideKey(QStringLiteral("storyboard/longestSide")),
    k_megapixelsKey(QStringLiteral("storyboard/megapixels")), k_openKey(QStringLiteral("storyboard/open/"));

QString pixels(int n)
{
    return QLocale().toString(n);
}

QSpinBox* box(const char* name, const QString& unit, const QString& tip, int low, int high, int step)
{
    auto* b = new QSpinBox;
    b->setObjectName(QLatin1StringView(name));
    b->setRange(low, high);
    b->setSingleStep(step);
    b->setSuffix(unit);
    b->setKeyboardTracking(false);   // typed, it applies on Enter
    b->setToolTip(tip);
    return b;
}

//! A form of boxes with their names: two to a row (in pixels, their tips say, so that the column stays narrow), or one
//! with the box at the right.
class Form
{
public:
    Form() : widget(new QWidget), m_grid(new QGridLayout(widget))
    {
        m_grid->setContentsMargins(0, 0, 0, 0);
        m_grid->setColumnStretch(1, 1);
        m_grid->setColumnStretch(3, 1);
    }

    void pair(const QString& a, QWidget* first, const QString& b, QWidget* second)
    {
        const int row = m_grid->rowCount();
        m_grid->addWidget(new QLabel(a), row, 0);
        m_grid->addWidget(first, row, 1);
        m_grid->addWidget(new QLabel(b), row, 2);
        m_grid->addWidget(second, row, 3);
    }
    void one(const QString& name, QWidget* control)
    {
        const int row = m_grid->rowCount();
        m_grid->addWidget(new QLabel(name), row, 0, 1, 2);
        m_grid->addWidget(control, row, 2, 1, 2);
    }
    void whole(QWidget* line) { m_grid->addWidget(line, m_grid->rowCount(), 0, 1, 4); }

    QWidget* const widget;

private:
    QGridLayout* const m_grid;
};

//! How a page's file stands, in a few words and their colour: the templates' own (TemplatesDialog).
const QColor k_good(0x7a, 0xba, 0x7a), k_old(0xe0, 0xa0, 0x60), k_bad(0xe0, 0x60, 0x60), k_plain(0x88, 0x88, 0x88);
std::pair<QString, QColor> told(const Storyboard::PageFile& file)
{
    using State = Storyboard::PageFile::State;
    switch (file.state) {
    case State::NotMade: break;
    case State::UpToDate: return {StoryboardColumn::tr("up to date"), k_good};
    case State::Outdated: return {StoryboardColumn::tr("outdated: %1").arg(file.why), k_old};
    case State::Missing: return {StoryboardColumn::tr("file missing"), k_bad};
    case State::Drawn: return {StoryboardColumn::tr("drawn"), k_plain};
    }
    return {StoryboardColumn::tr("not made"), k_plain};
}

QLabel* muted(const QString& text = {})
{
    auto* label = new QLabel(text);
    label->setWordWrap(true);
    label->setEnabled(false);
    return label;
}

}  // namespace

StoryboardColumn::StoryboardColumn(SceneStore* scenes, QWidget* parent) : QWidget(parent), m_scenes(scenes)
{
    connect(scenes, &SceneStore::changed, this, &StoryboardColumn::showScene);

    m_later.setSingleShot(true);
    m_later.setInterval(k_previewDelay);
    connect(&m_later, &QTimer::timeout, this, &StoryboardColumn::preview);

    m_add = new QPushButton(tr("Add panel"));
    m_add->setObjectName(QStringLiteral("storyboardAddPanel"));
    connect(m_add, &QPushButton::clicked, this, &StoryboardColumn::addPanelRequested);

    auto* forms = new QWidget;
    auto* rows  = new QVBoxLayout(forms);
    rows->addWidget(zoomControl());
    rows->addWidget(m_add);
    const auto section = [&](const QString& title, QWidget* form, const QString& name) {
        auto* s = new CollapsibleSection(title);
        s->setObjectName(name + QStringLiteral("Section"));
        s->setContent(form);
        s->setExpanded(QSettings().value(k_openKey + name, true).toBool());
        connect(s, &CollapsibleSection::expandedChanged, this, [name](bool on) { QSettings().setValue(k_openKey + name, on); });
        rows->addWidget(s);
        return s;
    };
    m_panelSection = section(tr("Panel"), panelForm(), QStringLiteral("panel"));
    m_sceneSection = section(tr("Scene"), sceneForm(), QStringLiteral("scene"));
    m_pageSection  = section(tr("Page to draw on"), pageForm(), QStringLiteral("page"));
    section(tr("Cutting"), cuttingForm(), QStringLiteral("cutting"));
    rows->addStretch();

    auto* scrolled = new StripEdit::SteadyScrollArea(nullptr);
    scrolled->setFrameShape(QFrame::NoFrame);
    scrolled->setWidgetResizable(true);
    scrolled->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scrolled->setWidget(forms);
    scrolled->setMinimumWidth(forms->minimumSizeHint().width() + scrolled->verticalScrollBar()->sizeHint().width());

    auto* parts = new QSplitter(Qt::Vertical);
    parts->addWidget(scrolled);
    parts->addWidget(pagesPart());
    parts->setStretchFactor(0, 2);
    parts->setStretchFactor(1, 1);
    parts->setChildrenCollapsible(false);
    parts->setSizes({2 * k_farthest, k_farthest});   // two to one: past any height, or they are taken as they are
    showHandles(parts);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(parts);
}

QWidget* StoryboardColumn::zoomControl()
{
    m_zoom = box("storyboardZoom", tr(" %"), tr("How large the strip is shown: 100 % is one pixel of your drawing per screen pixel."),
                 k_minZoom, k_maxZoom, k_zoomStep);
    m_zoom->setProperty(NumberBox::k_barMaxProperty, k_zoomBarMax);
    connect(m_zoom, &QSpinBox::valueChanged, this, [this](int percent) { emit zoomPicked(percent / k_percent); });
    const auto button = [](const char* name, const QString& text, const QString& tip) {
        auto* b = new QToolButton;
        b->setObjectName(QLatin1StringView(name));
        b->setText(text);
        b->setToolTip(tip);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        return b;
    };
    QToolButton* fit = button("storyboardFit", tr("Fit"), tr("Shows the strip as wide as the view."));
    connect(fit, &QToolButton::clicked, this, &StoryboardColumn::fitRequested);
    QToolButton* actual = button("storyboardActualSize", tr("100 %"), tr("One pixel of your drawing per screen pixel."));
    connect(actual, &QToolButton::clicked, this, [this] { emit zoomPicked(1.0); });

    // As the strip editor's: the box with a bar, its two buttons joined under it.
    auto* control = new QWidget;
    control->setProperty(NumberBox::k_scopeProperty, true);
    auto* lines = new QVBoxLayout(control);
    lines->setContentsMargins(0, 0, 0, 0);
    lines->setSpacing(0);
    lines->addWidget(m_zoom);
    lines->addWidget(joinButtons({fit, actual}, "under"));
    return control;
}

QWidget* StoryboardColumn::panelForm()
{
    const QString px = tr("In pixels of your drawing.");
    m_gap    = box("storyboardGap", {}, tr("From the lowest edge above it; below zero, beside or over it.") + u' ' + px, -k_farthest, k_farthest, k_measureStep);
    m_left   = box("storyboardLeft", {}, tr("From the strip's left edge.") + u' ' + px, -k_farthest, k_farthest, k_measureStep);
    m_width  = box("storyboardWidth", {}, px, 1, k_farthest, k_measureStep);
    m_height = box("storyboardHeight", {}, px, 1, k_farthest, k_measureStep);
    m_border = new QCheckBox(tr("Border"));
    m_border->setObjectName(QStringLiteral("storyboardBorder"));
    m_border->setToolTip(tr("A line drawn round the panel. Without it the panel still ends there."));
    for (const QSpinBox* b : {m_gap, m_left, m_width, m_height})
        connect(b, &QSpinBox::valueChanged, this, &StoryboardColumn::setFrame);
    connect(m_border, &QCheckBox::toggled, this, &StoryboardColumn::setFrame);

    Form form;
    form.pair(tr("Gap"), m_gap, tr("Left"), m_left);
    form.pair(tr("Width"), m_width, tr("Height"), m_height);
    form.whole(m_border);
    return form.widget;
}

QWidget* StoryboardColumn::sceneForm()
{
    m_scene = new QComboBox;
    m_scene->setObjectName(QStringLiteral("storyboardScene"));
    m_scene->setToolTip(tr("A 3D scene to draw over: a GLB file in the scenes folder beside the workspace. Exported there again, it is "
                           "drawn again."));
    m_scene->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_scene->setMinimumContentsLength(k_likeLetters);
    connect(m_scene, &QComboBox::activated, this, &StoryboardColumn::pickScene);

    const std::array<std::pair<QString, QString>, Script::k_starts.size()> starts{{
        {tr("Whole"), tr("The whole scene from outside, the wall in front left out.")},
        {tr("Eye level"), tr("Somebody in the scene, as one standing by sees them.")},
        {tr("Low"), tr("From near the floor, looking up.")},
        {tr("From above"), tr("From over a head, looking down.")},
        {tr("Close"), tr("Their face.")},
    }};
    for (std::size_t i = 0; i < starts.size(); ++i) {
        auto* b = new QToolButton;
        b->setObjectName(QStringLiteral("sceneStart-") + Script::k_starts[i]);
        b->setText(starts[i].first);
        b->setToolTip(starts[i].second);
        b->setCheckable(true);
        b->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
        connect(b, &QToolButton::clicked, this, [this, i] {
            editScene([&](Script::Document& script) { Storyboard::startScene(script, m_picked, Script::k_starts[i]); },
                      tr("Change the view of panel %1").arg(m_picked + 1));
        });
        m_starts.append(b);
    }
    m_fitScene = new QPushButton(tr("Fit to frame"));
    m_fitScene->setObjectName(QStringLiteral("storyboardFitScene"));
    m_fitScene->setToolTip(tr("A frame made larger shows more of its scene. This makes the scene as large as the frame again."));
    connect(m_fitScene, &QPushButton::clicked, this, [this] {
        editScene([this](Script::Document& script) {
            Script::Text& panel = script.pages[m_panels[m_picked].page].texts[m_panels[m_picked].text];
            Storyboard::setArea(panel, {0.0, 0.0, m_panels[m_picked].frame.width, m_panels[m_picked].frame.height});
        }, tr("Fit the scene of panel %1 to its frame").arg(m_picked + 1));
    });
    m_takeScene = new QPushButton;
    m_takeScene->setObjectName(QStringLiteral("storyboardTakeScene"));
    m_takeScene->setToolTip(tr("The scene of the nearest panel above that has one, seen from the same place and in the same light."));
    connect(m_takeScene, &QPushButton::clicked, this, [this] {
        const int above = Storyboard::sceneAbove(m_script, m_picked);
        editScene([&](Script::Document& script) { Storyboard::takeScene(script, m_picked, above); },
                  tr("Take the scene of panel %1 from panel %2").arg(m_picked + 1).arg(above + 1));
    });
    m_sceneSays = muted();
    m_sceneSays->setObjectName(QStringLiteral("sceneSays"));

    Form form;
    form.whole(m_scene);
    form.whole(muted(tr("Seen from")));
    form.whole(joinButtons(m_starts.first(3), "row"));
    form.whole(joinButtons(m_starts.sliced(3), "row"));
    auto* both = new QWidget;
    auto* row  = new QHBoxLayout(both);
    row->setContentsMargins(0, 0, 0, 0);
    row->addWidget(m_fitScene, 1);
    row->addWidget(m_takeScene, 1);
    form.whole(both);
    form.whole(m_sceneSays);
    return form.widget;
}

QWidget* StoryboardColumn::pageForm()
{
    m_like = new QComboBox;
    m_like->setObjectName(QStringLiteral("pageLike"));
    m_like->setToolTip(tr("Takes the size, the margins and the resolution from a canvas profile."));
    m_like->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_like->setMinimumContentsLength(k_likeLetters);
    connect(m_like, &QComboBox::activated, this, [this](int i) {
        if (i >= 0 && i < m_canvases.size())
            setShape(m_canvases[i].shape);
        else
            showShape();   // *Own size* is what the boxes say, not a choice of its own
    });
    const QString margin = tr("In pixels. Kept clear round the drawing, and cut off when the chapter is rendered.");
    m_pageWidth    = box("pageWidth", {}, tr("In pixels, without the margins."), k_shortestSide, k_farthest, k_measureStep);
    m_pageHeight   = box("pageHeight", {}, tr("In pixels, without the margins. Pages come as near this height as the gaps between the panels allow."),
                         k_shortestSide, k_farthest, k_heightStep);
    m_marginTop    = box("pageMarginTop", {}, margin, 0, k_farthest, k_measureStep);
    m_marginRight  = box("pageMarginRight", {}, margin, 0, k_farthest, k_measureStep);
    m_marginBottom = box("pageMarginBottom", {}, margin, 0, k_farthest, k_measureStep);
    m_marginLeft   = box("pageMarginLeft", {}, margin, 0, k_farthest, k_measureStep);
    m_dpi          = box("pageDpi", tr(" dpi"), tr("Tells the drawing program how large the page is on paper. The pixels stay as they are."), 1, k_farthest, k_measureStep);
    m_canvas       = muted();
    for (const QSpinBox* b : {m_pageWidth, m_pageHeight, m_marginTop, m_marginRight, m_marginBottom, m_marginLeft, m_dpi})
        connect(b, &QSpinBox::valueChanged, this, qOverload<>(&StoryboardColumn::setShape));

    Form form;
    form.one(tr("Like"), m_like);
    form.pair(tr("Width"), m_pageWidth, tr("Height"), m_pageHeight);
    form.whole(muted(tr("Margins")));
    form.pair(tr("Top"), m_marginTop, tr("Bottom"), m_marginBottom);
    form.pair(tr("Left"), m_marginLeft, tr("Right"), m_marginRight);
    form.one(tr("Resolution"), m_dpi);
    form.whole(m_canvas);
    return form.widget;
}

QWidget* StoryboardColumn::cuttingForm()
{
    const Storyboard::PageRules usual;
    const QSettings             settings;
    const QString limits = tr("What your drawing program takes, margins included. Procreate: 16384 px a side, and 134 million "
                              "pixels on the newest iPads, 67, 52 or 33 on older ones. A smaller canvas leaves it more layers.");
    m_gaps       = box("cutGaps", tr(" %"), tr("A little freedom lets most pages be of the same few sizes, each with one canvas profile. With none, "
                                               "nearly every page is of a size of its own."), 0, k_mostGapChange, 1);
    m_side       = box("cutSide", tr(" px"), limits, k_shortestSide, k_farthest, k_heightStep);
    m_megapixels = box("cutMegapixels", tr(" million px"), limits, 1, k_farthest, 1);
    m_gaps->setValue(int(std::lround(settings.value(k_gapsKey, usual.gapChange).toDouble() * k_percent)));
    m_side->setValue(settings.value(k_sideKey, usual.longestSide).toInt());
    m_megapixels->setValue(int(std::lround(settings.value(k_megapixelsKey, usual.megapixels).toDouble())));
    for (const QSpinBox* b : {m_gaps, m_side, m_megapixels})
        connect(b, &QSpinBox::valueChanged, this, &StoryboardColumn::saveRules);

    Form form;
    form.one(tr("Gaps may change by"), m_gaps);
    form.one(tr("Longest side"), m_side);
    form.one(tr("Largest canvas"), m_megapixels);
    return form.widget;
}

QWidget* StoryboardColumn::pagesPart()
{
    m_cutButton = new QPushButton;
    m_cutButton->setObjectName(QStringLiteral("storyboardCut"));
    m_cutButton->setToolTip(tr("Parts the strip into the pages you will draw, between the panels."));
    connect(m_cutButton, &QPushButton::clicked, this, &StoryboardColumn::cut);
    m_remove = new QPushButton(tr("Remove cuts"));
    m_remove->setObjectName(QStringLiteral("storyboardRemoveCuts"));
    connect(m_remove, &QPushButton::clicked, this, &StoryboardColumn::removeCuts);
    m_says = new QLabel;
    m_says->setObjectName(QStringLiteral("cutSays"));
    m_says->setWordWrap(true);
    m_pages = new QTreeWidget;
    m_pages->setObjectName(QStringLiteral("storyboardPages"));
    m_pages->setColumnCount(3);   // its number, its height, how its file stands
    m_pages->setHeaderHidden(true);
    m_pages->setRootIsDecorated(false);
    m_pages->setUniformRowHeights(true);
    m_pages->header()->setSectionResizeMode(QHeaderView::ResizeToContents);
    m_pages->header()->setStretchLastSection(true);
    connect(m_pages, &QTreeWidget::itemClicked, this, [this](QTreeWidgetItem* item) { emit pagePicked(m_pages->indexOfTopLevelItem(item)); });
    connect(m_pages, &QTreeWidget::itemChanged, this, &StoryboardColumn::countTicked);
    m_make = new QPushButton;
    m_make->setObjectName(QStringLiteral("storyboardMakeFiles"));
    m_make->setProperty("primary", true);
    m_make->setToolTip(tr("A PSD for each ticked page, to draw on: the canvas with its margins, and the panels on a layer of their "
                          "own, Guide. A size with no canvas profile gets one."));
    connect(m_make, &QPushButton::clicked, this, [this] { emit filesRequested(ticked()); });
    m_folder = new QPushButton(tr("Open folder"));
    m_folder->setObjectName(QStringLiteral("storyboardOpenFolder"));
    connect(m_folder, &QPushButton::clicked, this, &StoryboardColumn::folderRequested);

    auto* title = new QLabel(tr("Pages"));
    title->setProperty("heading", true);   // the app's title type (style.qss)
    auto* buttons = new QHBoxLayout;
    buttons->addWidget(m_cutButton, 1);
    buttons->addWidget(m_remove, 1);
    auto* files = new QHBoxLayout;
    files->addWidget(m_make, 1);
    files->addWidget(m_folder, 1);
    auto* part = new QWidget;
    auto* rows = new QVBoxLayout(part);
    rows->addWidget(title);
    rows->addLayout(buttons);
    rows->addWidget(m_says);
    rows->addWidget(m_pages, 1);
    rows->addLayout(files);
    return part;
}

void StoryboardColumn::setScript(const Script::Document& script, bool exists, const Storyboard::Drawing& drawing,
                                 const Storyboard::Shape& usual, const QList<Storyboard::Canvas>& canvases,
                                 const QList<Storyboard::PageFile>& files)
{
    m_script   = script;
    m_exists   = exists;
    m_drawing  = drawing;
    m_usual    = usual;
    m_canvases = canvases;
    m_files    = files;
    m_panels   = Storyboard::layOut(script);
    m_add->setEnabled(exists);
    m_add->setToolTip(exists ? tr("After the picked panel, or the last") : tr("Make the script first, beside."));
    m_pageSection->setEnabled(exists);
    showShape();
    showPages();
    setPicked(m_picked);
    m_later.start();
}

void StoryboardColumn::setPicked(int panel)
{
    m_picked = panel >= 0 && panel < m_panels.size() ? panel : -1;
    showFrame();
    showScene();
    const QList<Storyboard::Page> pages = Storyboard::pagesOf(m_script);
    for (int p = 0; p < m_pages->topLevelItemCount() && p < pages.size(); ++p)
        if (m_picked >= pages[p].first && m_picked <= pages[p].last)
            m_pages->setCurrentItem(m_pages->topLevelItem(p));
}

void StoryboardColumn::setZoom(double zoom)
{
    const QSignalBlocker quiet(m_zoom);
    m_zoom->setValue(int(std::lround(zoom * k_percent)));
}

void StoryboardColumn::showFrame()
{
    const bool any   = m_picked >= 0;
    const auto frame = any ? m_panels[m_picked].frame : Storyboard::Frame{};
    m_panelSection->setTitle(any ? tr("Panel %1").arg(m_picked + 1) : tr("Panel: none picked"));
    m_panelSection->setEnabled(any);
    for (const auto& [b, v] : {std::pair{m_gap, frame.gap}, {m_left, frame.left}, {m_width, frame.width}, {m_height, frame.height}}) {
        const QSignalBlocker quiet(b);
        b->setValue(int(std::lround(v * m_drawing.page.width)));
    }
    const QSignalBlocker quiet(m_border);
    m_border->setChecked(frame.border);
}

void StoryboardColumn::setFrame()
{
    if (m_picked < 0)
        return;
    // Only what was changed: the others keep the hundredths of a per cent a pixel does not show.
    Storyboard::Frame       frame = m_panels[m_picked].frame;
    const Storyboard::Frame was   = frame;
    const auto              take  = [this](const QSpinBox* b, double& into) {
        if (b->value() != int(std::lround(into * m_drawing.page.width)))
            into = double(b->value()) / m_drawing.page.width;
    };
    take(m_gap, frame.gap);
    take(m_left, frame.left);
    take(m_width, frame.width);
    take(m_height, frame.height);
    frame.width             = std::max(frame.width, Storyboard::k_minSide);
    frame.height            = std::max(frame.height, Storyboard::k_minSide);
    frame.border            = m_border->isChecked();
    Script::Document script = m_script;
    Storyboard::setFrame(script, m_picked, frame);
    if (script == m_script)
        return;
    const QString did = frame.border == was.border ? tr("Change the frame of panel %1")
                        : frame.border             ? tr("Draw the border of panel %1")
                                                   : tr("Leave out the border of panel %1");
    emit edited(script, did.arg(m_picked + 1));
}

void StoryboardColumn::showScene()
{
    const bool         any   = m_picked >= 0 && m_picked < m_panels.size();
    const Script::Text panel = any ? m_script.pages[m_panels[m_picked].page].texts[m_panels[m_picked].text] : Script::Text{};
    const QString      file  = panel.scene.file();
    m_sceneSection->setTitle(any ? tr("Scene of panel %1").arg(m_picked + 1) : tr("Scene"));
    m_sceneSection->setEnabled(any);

    QStringList files = m_scenes->files();
    if (!file.isEmpty() && !files.contains(file))
        files.append(file);   // gone, or never there: still what the panel says
    const QSignalBlocker quiet(m_scene);
    m_scene->clear();
    m_scene->addItem(tr("No scene"));
    m_scene->addItems(files);
    m_scene->insertSeparator(m_scene->count());
    m_scene->addItem(tr("Add scene…"));
    m_scene->setCurrentIndex(file.isEmpty() ? 0 : int(files.indexOf(file)) + 1);

    const bool    own   = !Script::valueOf(panel.scene.meta, Script::k_at).isEmpty();   // a camera set by hand
    const QString start = Script::valueOf(panel.scene.meta, Script::k_start);
    for (int i = 0; i < m_starts.size(); ++i) {
        m_starts[i]->setEnabled(!file.isEmpty());
        m_starts[i]->setChecked(!file.isEmpty() && !own && (start.isEmpty() ? Script::k_starts[i] == QLatin1StringView("eye") : start == Script::k_starts[i]));
    }
    m_fitScene->setEnabled(!Script::valueOf(panel.scene.meta, Script::k_area).isEmpty());
    const int above = any ? Storyboard::sceneAbove(m_script, m_picked) : -1;
    m_takeScene->setEnabled(above >= 0);
    m_takeScene->setText(above >= 0 ? tr("Take from panel %1").arg(above + 1) : tr("Take from above"));

    const SceneStore::Shown known = file.isEmpty() ? SceneStore::Shown{} : m_scenes->shown(panel, 0);
    m_sceneSays->setText(!known.problem.isEmpty() ? known.problem
                         : !known.missing.isEmpty() ? tr("Not in the scene: %1.").arg(known.missing.join(QStringLiteral(", ")))
                                                    : QString());
    m_sceneSays->setVisible(!m_sceneSays->text().isEmpty());
}

void StoryboardColumn::pickScene(int row)
{
    if (m_picked < 0)
        return;
    if (row == m_scene->count() - 1) {
        showScene();   // *Add scene…* is no scene: the box says the panel's again
        emit sceneRequested(m_picked);
        return;
    }
    const QString file = row > 0 ? m_scene->itemText(row) : QString();
    if (file == m_script.pages[m_panels[m_picked].page].texts[m_panels[m_picked].text].scene.file())
        return;
    editScene([&](Script::Document& script) { Storyboard::setScene(script, m_picked, file); },
              file.isEmpty() ? tr("Take the scene out of panel %1").arg(m_picked + 1) : tr("Show %1 in panel %2").arg(file).arg(m_picked + 1));
}

void StoryboardColumn::editScene(const std::function<void(Script::Document& script)>& change, const QString& did)
{
    Script::Document script = m_script;
    if (m_picked >= 0 && m_picked < m_panels.size())
        change(script);
    if (script == m_script)
        showScene();   // a button pressed again stays pressed
    else
        emit edited(script, did);
}

void StoryboardColumn::showShape()
{
    const Storyboard::Shape& s = m_drawing.page;
    for (const auto& [b, v] : {std::pair{m_pageWidth, s.width}, {m_pageHeight, s.height}, {m_marginTop, s.top}, {m_marginRight, s.right},
                               {m_marginBottom, s.bottom}, {m_marginLeft, s.left}, {m_dpi, s.dpi}}) {
        const QSignalBlocker quiet(b);
        b->setValue(v);
    }
    m_like->clear();
    for (const Storyboard::Canvas& c : m_canvases)
        m_like->addItem(c.name);
    m_like->addItem(tr("Own size"));
    const auto like = std::find_if(m_canvases.cbegin(), m_canvases.cend(), [&](const Storyboard::Canvas& c) { return c.shape == s; });
    m_like->setCurrentIndex(int(like - m_canvases.cbegin()));
    m_canvas->setText(tr("Canvas %1 × %2 px, margins included.").arg(pixels(s.width + s.across()), pixels(s.height + s.down())));
}

void StoryboardColumn::setShape()
{
    setShape({m_pageWidth->value(), m_pageHeight->value(), m_marginTop->value(), m_marginRight->value(), m_marginBottom->value(),
              m_marginLeft->value(), m_dpi->value()});
}

void StoryboardColumn::setShape(const Storyboard::Shape& shape)
{
    Script::Document script = m_script;
    Storyboard::setShape(script, shape, m_usual);
    if (!(script == m_script))
        emit edited(script, tr("Change the page to draw on"));
}

void StoryboardColumn::showPages()
{
    const QList<Storyboard::Page> pages = Storyboard::pagesOf(m_script);
    const bool any = std::any_of(pages.cbegin(), pages.cend(), [](const Storyboard::Page& p) { return p.bottom.has_value(); });
    m_cutButton->setText(any ? tr("Cut again") : tr("Cut into pages"));
    m_remove->setEnabled(any);
    const QSignalBlocker quiet(m_pages);
    m_pages->clear();
    const int tallest = this->tallest();
    for (int p = 0; any && p < pages.size() && p < m_files.size(); ++p) {
        const std::optional<int>    height = pages[p].height(m_drawing.page.width);
        const Storyboard::PageFile& file   = m_files[p];
        const bool                  past   = height && *height > tallest;
        const auto [says, colour]          = !height ? std::pair{tr("not cut"), k_plain} : past ? std::pair{tr("too tall"), k_bad} : told(file);
        auto* row = new QTreeWidgetItem(m_pages, {tr("Page %1").arg(p + 1), height ? tr("%1 px").arg(pixels(*height)) : QString(), says});
        row->setForeground(2, colour);
        row->setTextAlignment(2, Qt::AlignRight | Qt::AlignVCenter);
        QStringList more{says};
        if (height)
            more << (file.profile.isEmpty() ? tr("A canvas profile of this size is made with the file.") : tr("Canvas profile: %1").arg(file.profile));
        if (!file.path.isEmpty())
            more << file.path;
        for (int column = 0; column < m_pages->columnCount(); ++column)
            row->setToolTip(column, more.join(u'\n'));
        if (height && file.state != Storyboard::PageFile::State::Drawn)
            row->setCheckState(0, file.wanted() && !past ? Qt::Checked : Qt::Unchecked);
    }
    m_folder->setEnabled(std::any_of(m_files.cbegin(), m_files.cend(), [](const Storyboard::PageFile& f) { return !f.path.isEmpty(); }));
    countTicked();
}

QList<int> StoryboardColumn::ticked() const
{
    QList<int> pages;
    for (int p = 0; p < m_pages->topLevelItemCount(); ++p)
        if (m_pages->topLevelItem(p)->data(0, Qt::CheckStateRole).toInt() == Qt::Checked)
            pages << p;
    return pages;
}

void StoryboardColumn::countTicked()
{
    const int count = int(ticked().size());
    m_make->setText(count > 0 ? tr("Make %n PSD file(s)", nullptr, count) : tr("Make PSD files"));
    m_make->setEnabled(count > 0);
}

Storyboard::PageRules StoryboardColumn::rules() const
{
    Storyboard::PageRules rules;
    rules.width         = m_drawing.page.width;
    rules.marginsAcross = m_drawing.page.across();
    rules.marginsDown   = m_drawing.page.down();
    rules.target        = m_drawing.page.height;
    rules.gapChange     = m_gaps->value() / k_percent;
    rules.longestSide   = m_side->value();
    rules.megapixels    = m_megapixels->value();
    for (const Storyboard::Drawing::Size& size : m_drawing.sizes)
        rules.sizes.append(size.height);
    return rules;
}

void StoryboardColumn::saveRules()
{
    QSettings settings;
    settings.setValue(k_gapsKey, m_gaps->value() / k_percent);
    settings.setValue(k_sideKey, m_side->value());
    settings.setValue(k_megapixelsKey, m_megapixels->value());
    showPages();
    m_later.start();
    emit limitsChanged();
}

void StoryboardColumn::preview()
{
    m_later.stop();
    m_cut = m_script;
    if (m_panels.isEmpty()) {
        m_says->setText(tr("No panels yet."));
        m_cutButton->setEnabled(false);
        return;
    }
    const Storyboard::PageRules rules = this->rules();
    const Storyboard::Cut       cut   = Storyboard::cutIntoPages(m_cut, rules);
    const bool                  same  = m_cut == m_script;
    m_cutButton->setEnabled(cut.done() && !same);
    if (!cut.done()) {
        const auto [first, last] = cut.stuck;
        m_says->setText(rules.tallest() == 0
                            ? tr("The page is wider than your drawing program takes.")
                        : first == last
                            ? tr("Panel %1 is too tall: a page may be %2 px at most, without its margins. Make it shorter.")
                                  .arg(first + 1).arg(pixels(rules.tallest()))
                            : tr("Panels %1 to %2 stand together, with no gap to cut in, and are too tall for one page: %3 px at "
                                 "most, without its margins. Leave a gap between two of them, or make them shorter.")
                                  .arg(first + 1).arg(last + 1).arg(pixels(rules.tallest())));
        return;
    }

    QList<int> sizes = cut.heights;
    std::sort(sizes.begin(), sizes.end());
    sizes.erase(std::unique(sizes.begin(), sizes.end()), sizes.end());
    QStringList told;
    for (const int size : std::as_const(sizes)) {
        const QString one = (cut.newSizes.contains(size) ? tr("%1 × %2 px (new size)") : tr("%1 × %2 px")).arg(cut.heights.count(size)).arg(pixels(size));
        told << QString(one).replace(u' ', QChar(QChar::Nbsp));   // a line breaks between two sizes, never in one
    }
    const int   count = int(cut.heights.size());
    QStringList lines{(same ? tr("%n page(s): %1.", nullptr, count) : tr("Cutting gives %n page(s): %1.", nullptr, count))
                          .arg(told.join(QStringLiteral(", ")))};
    if (cut.gapChange > k_sameShare)
        lines << tr("Gaps change by up to %1 %.").arg(int(std::ceil(cut.gapChange * k_percent - k_sameShare)));
    const QList<Storyboard::Page> pages = Storyboard::pagesOf(m_script);
    const auto kept = std::count_if(pages.cbegin(), pages.cend(), [this](const Storyboard::Page& p) { return Storyboard::keepsItsCut(m_script.pages[p.box]); });
    if (kept > 0 && !same)
        lines << tr("%n page(s) drawn, or with a PSD, stay as they are: Remove cuts first to cut those with a PSD anew.", nullptr, int(kept));
    m_says->setText(lines.join(u' '));
}

void StoryboardColumn::cut()
{
    if (m_later.isActive())
        preview();   // of the script as it is now
    if (!(m_cut == m_script))
        emit edited(Script::Document(m_cut), tr("Cut into pages"));   // a copy: showing it changes m_cut
}

void StoryboardColumn::removeCuts()
{
    Script::Document script = m_script;
    Storyboard::removeCuts(script);
    emit edited(script, tr("Remove the cuts"));
}
