#include "storyboardpage.hpp"

#include "sceneform.hpp"
#include "scenestage.hpp"
#include "scripteditor.hpp"
#include "splitterhandles.hpp"
#include "storyboard.hpp"
#include "storyboardcolumn.hpp"
#include "storyboardstrip.hpp"

#include <QSettings>
#include <QSplitter>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>
#include <initializer_list>
#include <utility>

namespace {

// Where the lines between the parts are remembered, on the storyboard and beside a scene.
const QString k_columnsKey(QStringLiteral("storyboard/parts")), k_sceneColumnsKey(QStringLiteral("storyboard/sceneParts"));
constexpr int k_asideStrip = 210, k_leastAside = 120;   //!< The strip's width beside a scene, at first and at least.

}  // namespace

StoryboardPage::StoryboardPage(SceneStore* scenes, QWidget* parent)
    : QWidget(parent), m_split(new QSplitter), m_stage(new SceneStage(scenes)), m_form(new SceneForm(m_stage, scenes)),
      m_column(new StoryboardColumn(scenes)), m_strip(new StoryboardStrip), m_editor(new ScriptEdit::Editor)
{
    m_strip->setScenes(scenes);
    m_strip->setMenuArea(this);
    m_editor->setInDiff(true);   // no Import… or Export… here: they are the Script page's

    QSplitter* split = m_split;   // the column, the strip and the script; or the strip, the scene and its form
    for (QWidget* part : std::initializer_list<QWidget*>{m_column, m_strip, m_stage, m_form, m_editor})
        split->addWidget(part);
    for (int i = 0; i < split->count(); ++i)
        split->setStretchFactor(i, split->widget(i) != m_column && split->widget(i) != m_form ? 1 : 0);
    m_stage->hide();
    m_form->hide();
    split->setChildrenCollapsible(false);
    // The column as narrow as it goes (0 would hide it); of the rest the script has more: its boxes are wider than a strip.
    split->setSizes({1, 3 * (QWIDGETSIZE_MAX / 8), 0, 0, 5 * (QWIDGETSIZE_MAX / 8)});
    split->restoreState(QSettings().value(k_columnsKey).toByteArray());
    connect(split, &QSplitter::splitterMoved, this, [this] { QSettings().setValue(m_staged ? k_sceneColumnsKey : k_columnsKey, m_split->saveState()); });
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
    connect(m_strip, &StoryboardStrip::continueRequested, this, [this] { addPanel(-1); });
    connect(m_strip, &StoryboardStrip::addRequested, this, [this] { addPanel(m_strip->picked()); });
    connect(m_strip, &StoryboardStrip::editSceneRequested, this, [this] { editScene(true); });
    connect(m_strip, &StoryboardStrip::deleteRequested, this, &StoryboardPage::deletePanel);
    connect(m_strip, &StoryboardStrip::zoomChanged, this, [this] { m_column->setZoom(m_strip->zoom()); });

    connect(m_column, &StoryboardColumn::edited, this, &StoryboardPage::edited);
    connect(m_column, &StoryboardColumn::addPanelRequested, this, [this] { addPanel(m_strip->picked()); });
    connect(m_column, &StoryboardColumn::zoomPicked, m_strip, &StoryboardStrip::setZoom);
    connect(m_column, &StoryboardColumn::fitRequested, m_strip, &StoryboardStrip::fit);
    connect(m_column, &StoryboardColumn::pagePicked, m_strip, &StoryboardStrip::revealPage);
    connect(m_column, &StoryboardColumn::filesRequested, this, &StoryboardPage::filesRequested);
    connect(m_column, &StoryboardColumn::folderRequested, this, &StoryboardPage::folderRequested);
    connect(m_column, &StoryboardColumn::sceneRequested, this, &StoryboardPage::sceneRequested);
    connect(m_column, &StoryboardColumn::limitsChanged, this, [this] { m_strip->setTallest(m_column->tallest()); });

    connect(m_column, &StoryboardColumn::editSceneRequested, this, [this] { editScene(true); });
    connect(m_stage, &SceneStage::left, this, [this] { editScene(false); });
    connect(m_stage, &SceneStage::edited, this, [this](const Script::Text& panel, const QString& did) {
        Script::Document script = m_script;
        const auto [page, text] = placeOf(m_strip->picked());
        if (page < 0)
            return;
        script.pages[page].texts[text] = panel;
        emit edited(script, tr("%1, panel %2").arg(did).arg(m_strip->picked() + 1));
    });
    connect(m_form, &SceneForm::edited, this, &StoryboardPage::edited);
    const auto mark = [this](const QString& thing, Storyboard::Mark mark, bool is) {
        if (const auto [page, text] = placeOf(m_strip->picked()); page >= 0)
            emit markRequested(m_script.pages[page].texts[text].scene.file(), thing, mark, is);
    };
    connect(m_stage, &SceneStage::markRequested, this, mark);
    connect(m_form, &SceneForm::markRequested, this, mark);
    connect(m_form, &SceneForm::sceneRequested, this, &StoryboardPage::sceneRequested);
    connect(m_form, &SceneForm::done, this, [this] { editScene(false); });
    connect(m_form, &SceneForm::pickRequested, this, [this](int panel) {
        m_stage->commit();
        pick(panel, true);
        m_stage->setFocus();
    });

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
    showScene();
}

void StoryboardPage::setPictures(const std::vector<Platemaker::Models::InputFile>& inputs, const std::vector<Platemaker::Models::CanvasProfile>& canvasProfiles,
                                 const std::vector<std::string>& canvasProfileIds)
{
    m_strip->setPictures(inputs, canvasProfiles, canvasProfileIds);
}

void StoryboardPage::editScene(bool on)
{
    if (on == m_staged || (on && m_strip->picked() < 0))
        return;
    m_stage->commit();
    (m_staged ? m_sceneParts : m_parts) = m_split->saveState();
    m_staged                            = on;
    m_column->setVisible(!on);
    m_editor->setVisible(!on);
    m_stage->setVisible(on);
    m_form->setVisible(on);
    m_strip->setAside(on);
    m_strip->setMinimumWidth(on ? k_leastAside : 0);
    QByteArray& parts = on ? m_sceneParts : m_parts;
    if (parts.isEmpty())
        parts = QSettings().value(k_sceneColumnsKey).toByteArray();
    if (!m_split->restoreState(parts) && on)
        m_split->setSizes({0, k_asideStrip, std::max(1, m_split->width() - k_asideStrip - m_form->minimumSizeHint().width()), m_form->minimumSizeHint().width(), 0});
    if (on)
        m_zoom = m_strip->zoom();
    showScene();
    const int panel = m_strip->picked();
    QTimer::singleShot(0, this, [this, on, panel] {   // once laid out: the strip has its width then
        if (on != m_staged)
            return;
        if (on)
            m_strip->fit();
        else
            m_strip->setZoom(m_zoom);
        m_strip->pick(panel, true);
        if (on)
            m_stage->setFocus();
    });
}

void StoryboardPage::showScene()
{
    if (!m_staged)
        return;
    const auto [page, text] = placeOf(m_strip->picked());
    if (page < 0) {
        editScene(false);
        return;
    }
    const Script::Text& panel = m_script.pages[page].texts[text];
    m_stage->setPanel(panel, m_strip->picked() + 1, Storyboard::coloursOf(m_script, &panel));
    m_form->setScript(m_script, m_strip->picked(), int(m_strip->panels().size()));
}

void StoryboardPage::setScene(int panel, const QString& file)
{
    Script::Document script = m_script;
    Storyboard::setScene(script, panel, file);
    if (script != m_script)
        emit edited(script, tr("Show %1 in panel %2").arg(file).arg(panel + 1));
}

void StoryboardPage::flash(const QList<int>& panels, const QList<std::pair<int, int>>& texts, const QColor& colour, int frameMs)
{
    QTimer::singleShot(0, this, [this, panels, colour, frameMs] { m_strip->flash(panels, colour, frameMs); });   // after showEvent()'s zoom
    m_editor->flash(texts, colour, frameMs);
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
    if (page >= 0)   // a click beside the panels leaves the scene as it is
        showScene();
}

void StoryboardPage::deletePanel()
{
    Script::Document script = m_script;
    const auto [page, text] = placeOf(m_strip->picked());
    if (page < 0)
        return;
    script.pages[page].texts.removeAt(text);
    emit edited(script, tr("Delete panel"));
    pick(m_strip->picked(), false);   // the one that has its number now
}

void StoryboardPage::addPanel(int after)
{
    Script::Document script = m_script;
    const auto [page, text] = Storyboard::addPanel(script, after);
    emit edited(script, tr("Add panel"));
    // Given back with it (setScript()): picked, and typed in.
    m_strip->pick(Storyboard::panelAt(m_strip->panels(), page, text), true);
    m_column->setPicked(m_strip->picked());
    m_editor->reveal(page, text, true);
}
