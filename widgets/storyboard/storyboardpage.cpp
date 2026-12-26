#include "storyboardpage.hpp"

#include "scripteditor.hpp"
#include "splitterhandles.hpp"
#include "storyboard.hpp"
#include "storyboardcolumn.hpp"
#include "storyboardstrip.hpp"

#include <QSettings>
#include <QSplitter>
#include <QTimer>
#include <QVBoxLayout>

namespace {

const QString k_columnsKey(QStringLiteral("storyboard/columns"));   //!< Where the lines between the parts are remembered.

}  // namespace

StoryboardPage::StoryboardPage(SceneStore* scenes, QWidget* parent)
    : QWidget(parent), m_column(new StoryboardColumn(scenes)), m_strip(new StoryboardStrip), m_editor(new ScriptEdit::Editor)
{
    m_strip->setScenes(scenes);
    m_editor->setInDiff(true);   // no Import… or Export… here: they are the Script page's

    auto* split = new QSplitter;
    split->addWidget(m_column);
    split->addWidget(m_strip);
    split->addWidget(m_editor);
    split->setStretchFactor(0, 0);
    split->setStretchFactor(1, 1);
    split->setStretchFactor(2, 1);
    split->setChildrenCollapsible(false);
    // The column as narrow as it goes (0 would hide it); of the rest the script has more: its boxes are wider than a strip.
    split->setSizes({1, 3 * (QWIDGETSIZE_MAX / 8), 5 * (QWIDGETSIZE_MAX / 8)});
    split->restoreState(QSettings().value(k_columnsKey).toByteArray());
    connect(split, &QSplitter::splitterMoved, this, [split] { QSettings().setValue(k_columnsKey, split->saveState()); });
    showHandles(split);
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(split);

    connect(m_strip, &StoryboardStrip::edited, this, &StoryboardPage::edited);
    connect(m_strip, &StoryboardStrip::pickedByHand, this, [this](int panel) { pick(panel, false); });
    connect(m_strip, &StoryboardStrip::describeRequested, this, [this](int panel) {
        if (const auto [page, text] = placeOf(panel); page >= 0)
            m_editor->reveal(page, text, true);
    });
    connect(m_strip, &StoryboardStrip::zoomChanged, this, [this] { m_column->setZoom(m_strip->zoom()); });

    connect(m_column, &StoryboardColumn::edited, this, &StoryboardPage::edited);
    connect(m_column, &StoryboardColumn::addPanelRequested, this, &StoryboardPage::addPanel);
    connect(m_column, &StoryboardColumn::zoomPicked, m_strip, &StoryboardStrip::setZoom);
    connect(m_column, &StoryboardColumn::fitRequested, m_strip, &StoryboardStrip::fit);
    connect(m_column, &StoryboardColumn::pagePicked, m_strip, &StoryboardStrip::revealPage);
    connect(m_column, &StoryboardColumn::filesRequested, this, &StoryboardPage::filesRequested);
    connect(m_column, &StoryboardColumn::folderRequested, this, &StoryboardPage::folderRequested);
    connect(m_column, &StoryboardColumn::sceneRequested, this, &StoryboardPage::sceneRequested);
    connect(m_column, &StoryboardColumn::limitsChanged, this, [this] { m_strip->setTallest(m_column->tallest()); });

    connect(m_editor, &ScriptEdit::Editor::edited, this, &StoryboardPage::edited);
    connect(m_editor, &ScriptEdit::Editor::createRequested, this, &StoryboardPage::createRequested);
    connect(m_editor, &ScriptEdit::Editor::textFocused, this,
            [this](int page, int text) { pick(Storyboard::panelAt(m_strip->panels(), page, text), true); });
}

void StoryboardPage::setScript(const Script::Document& script, const Script::Strip& strip, const QStringList& fileNames,
                               bool exists, const Storyboard::Shape& usual, const QList<Storyboard::Canvas>& canvases,
                               const QList<Storyboard::PageFile>& pages)
{
    m_script                          = script;
    const Storyboard::Drawing drawing = Storyboard::drawingOn(Storyboard::shapeOf(script, usual), canvases);
    m_editor->setScript(script, strip, fileNames, exists);
    m_strip->setScript(script, drawing);
    m_column->setScript(script, exists, drawing, usual, canvases, pages);
    m_column->setPicked(m_strip->picked());
    m_strip->setTallest(m_column->tallest());
}

void StoryboardPage::setScene(int panel, const QString& file)
{
    Script::Document script = m_script;
    Storyboard::setScene(script, panel, file);
    if (script != m_script)
        emit edited(script, tr("Show %1 in panel %2").arg(file).arg(panel + 1));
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
    m_column->setPicked(m_strip->picked());
}

void StoryboardPage::addPanel()
{
    Script::Document script = m_script;
    const auto [page, text] = Storyboard::addPanel(script, m_strip->picked());
    emit edited(script, tr("Add panel"));
    // Given back with it (setScript()): picked, and typed in.
    m_strip->pick(Storyboard::panelAt(m_strip->panels(), page, text), true);
    m_column->setPicked(m_strip->picked());
    m_editor->reveal(page, text, true);
}
