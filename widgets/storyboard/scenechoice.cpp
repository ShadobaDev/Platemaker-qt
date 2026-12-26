#include "scenechoice.hpp"

#include "barbutton.hpp"
#include "scenestore.hpp"

#include <QComboBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QSignalBlocker>
#include <QVBoxLayout>

#include <array>

namespace {

constexpr int k_nameLetters = 12;   //!< How much of a file's name the box must have room for.

}  // namespace

SceneChoice::SceneChoice(SceneStore* scenes, QWidget* parent) : QWidget(parent), m_scenes(scenes)
{
    m_scene = new QComboBox;
    m_scene->setObjectName(QStringLiteral("storyboardScene"));
    m_scene->setToolTip(tr("A 3D scene to draw over: a GLB file in the scenes folder beside the workspace. Exported there again, it is "
                           "drawn again."));
    m_scene->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
    m_scene->setMinimumContentsLength(k_nameLetters);
    connect(m_scene, &QComboBox::activated, this, &SceneChoice::pickScene);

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
    m_sceneSays = new QLabel;
    m_sceneSays->setWordWrap(true);
    m_sceneSays->setEnabled(false);
    m_sceneSays->setObjectName(QStringLiteral("sceneSays"));

    auto* from = new QLabel(tr("Seen from"));
    from->setEnabled(false);
    auto* both = new QHBoxLayout;
    both->addWidget(m_fitScene, 1);
    both->addWidget(m_takeScene, 1);
    auto* rows = new QVBoxLayout(this);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->addWidget(m_scene);
    rows->addWidget(from);
    rows->addWidget(joinButtons(m_starts.first(3), "row"));
    rows->addWidget(joinButtons(m_starts.sliced(3), "row"));
    rows->addLayout(both);
    rows->addWidget(m_sceneSays);
    connect(scenes, &SceneStore::changed, this, &SceneChoice::refresh);
}

void SceneChoice::setScript(const Script::Document& script, int picked)
{
    m_script = script;
    m_panels = Storyboard::layOut(script);
    m_picked = picked >= 0 && picked < m_panels.size() ? picked : -1;
    refresh();
}

void SceneChoice::refresh()
{
    const bool         any   = m_picked >= 0 && m_picked < m_panels.size();
    const Script::Text panel = any ? m_script.pages[m_panels[m_picked].page].texts[m_panels[m_picked].text] : Script::Text{};
    const QString      file  = panel.scene.file();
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

void SceneChoice::pickScene(int row)
{
    if (m_picked < 0)
        return;
    if (row == m_scene->count() - 1) {
        refresh();   // *Add scene…* is no scene: the box says the panel's again
        emit sceneRequested(m_picked);
        return;
    }
    const QString file = row > 0 ? m_scene->itemText(row) : QString();
    if (file == m_script.pages[m_panels[m_picked].page].texts[m_panels[m_picked].text].scene.file())
        return;
    editScene([&](Script::Document& script) { Storyboard::setScene(script, m_picked, file); },
              file.isEmpty() ? tr("Take the scene out of panel %1").arg(m_picked + 1) : tr("Show %1 in panel %2").arg(file).arg(m_picked + 1));
}

void SceneChoice::editScene(const std::function<void(Script::Document& script)>& change, const QString& did)
{
    emit aboutToEdit();
    Script::Document script = m_script;
    if (m_picked >= 0 && m_picked < m_panels.size())
        change(script);
    if (script == m_script)
        refresh();   // a button pressed again stays pressed
    else
        emit edited(script, did);
}

