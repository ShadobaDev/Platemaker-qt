#include "sceneform.hpp"

#include "collapsiblesection.hpp"
#include "colourbox.hpp"
#include "numberbox.hpp"
#include "scenechoice.hpp"
#include "scenestage.hpp"
#include "scrolledpage.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMenu>
#include <QPushButton>
#include <QScrollBar>
#include <QSettings>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <map>
#include <memory>

namespace {

const QString k_openKey(QStringLiteral("storyboard/open/"));

//! What each lens usually takes in, in degrees, in the order of glbsketch::Lens; and at most.
constexpr int k_usual[] = {60, 130, 170}, k_most[] = {120, 360, 360};
constexpr int k_least   = 5;

// A square of the grid, in metres: at least and at most, where the box's bar ends, and as it is at first.
constexpr double k_leastSquare = 0.1, k_mostSquare = 100.0, k_barSquare = 2.0, k_usualSquare = 0.5;

constexpr int k_nameLetters = 10;

}  // namespace

SceneForm::SceneForm(SceneStage* stage, SceneStore* scenes, QWidget* parent)
    : QWidget(parent), m_stage(stage), m_choice(new SceneChoice(scenes))
{
    connect(m_choice, &SceneChoice::aboutToEdit, m_stage, &SceneStage::commit);
    connect(m_choice, &SceneChoice::edited, this, &SceneForm::edited);
    connect(m_choice, &SceneChoice::sceneRequested, this, &SceneForm::sceneRequested);

    m_above = new QPushButton;
    m_above->setObjectName(QStringLiteral("scenePanelAbove"));
    m_below = new QPushButton;
    m_below->setObjectName(QStringLiteral("scenePanelBelow"));
    auto* done = new QPushButton(tr("Done"));
    done->setObjectName(QStringLiteral("sceneDone"));
    done->setProperty("primary", true);
    done->setToolTip(tr("Back to the storyboard and the script (Esc)."));
    connect(m_above, &QPushButton::clicked, this, [this] { emit pickRequested(m_picked - 1); });
    connect(m_below, &QPushButton::clicked, this, [this] { emit pickRequested(m_picked + 1); });
    connect(done, &QPushButton::clicked, this, &SceneForm::done);
    auto* ways = new QHBoxLayout;
    for (QPushButton* b : {m_above, m_below, done})
        ways->addWidget(b, 1);

    auto* forms = new QWidget;
    forms->setProperty(NumberBox::k_scopeProperty, true);
    auto* rows = new QVBoxLayout(forms);
    rows->addLayout(ways);
    const auto section = [&](const QString& title, QWidget* form, const QString& name) {
        auto* s = new CollapsibleSection(title);
        s->setObjectName(name + QStringLiteral("Section"));
        s->setContent(form);
        s->setExpanded(QSettings().value(k_openKey + name, true).toBool());
        connect(s, &CollapsibleSection::expandedChanged, this, [name](bool on) { QSettings().setValue(k_openKey + name, on); });
        rows->addWidget(s);
        return s;
    };
    m_things = new QWidget;
    auto* things = new QVBoxLayout(m_things);
    things->setContentsMargins(0, 0, 0, 0);
    m_versions   = new QFormLayout;
    m_hiddenSays = new QLabel;   // between the forms: as a row of one, wrapped, it is cut
    m_hiddenSays->setWordWrap(true);
    m_hiddenSays->setEnabled(false);
    m_hidden = new QFormLayout;
    things->addLayout(m_versions);
    things->addWidget(m_hiddenSays);
    things->addLayout(m_hidden);
    section(tr("Scene"), m_choice, QStringLiteral("editedScene"));
    m_parts = {section(tr("Camera"), cameraPart(), QStringLiteral("camera")), section(tr("Light"), lightPart(), QStringLiteral("light")),
               section(tr("Colours"), coloursPart(), QStringLiteral("colours")), section(tr("In the picture"), m_things, QStringLiteral("things"))};
    rows->addStretch();

    auto* scrolled = new StripEdit::SteadyScrollArea(nullptr);
    m_scrolled     = scrolled;
    scrolled->setFrameShape(QFrame::NoFrame);
    scrolled->setWidgetResizable(true);
    scrolled->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scrolled->setWidget(forms);
    widen();
    auto* outer = new QVBoxLayout(this);
    outer->setContentsMargins(0, 0, 0, 0);
    outer->addWidget(scrolled);

    // The keys walk whatever was pressed last: only a box that is typed in takes the focus.
    for (QWidget* w : forms->findChildren<QWidget*>())
        if (!qobject_cast<QAbstractSpinBox*>(w) && !qobject_cast<QLineEdit*>(w))
            w->setFocusPolicy(Qt::NoFocus);
    connect(m_stage, &SceneStage::shotChanged, this, &SceneForm::refresh);
}

QSpinBox* SceneForm::box(const char* name, int low, int high, const QString& tip, const QString& did,
                         const std::function<void(glbsketch::Shot& shot, float value)>& set)
{
    return box(name, low, high, tip, [this, set, did](float value) { m_stage->change([&](glbsketch::Shot& shot) { set(shot, value); }, did, true); });
}

QSpinBox* SceneForm::box(const char* name, int low, int high, const QString& tip, const std::function<void(float value)>& set)
{
    auto* b = new QSpinBox;
    b->setObjectName(QLatin1StringView(name));
    b->setRange(low, high);
    b->setSuffix(QStringLiteral("°"));
    b->setToolTip(tip);
    b->setKeyboardTracking(false);   // typed, it applies on Enter
    connect(b, &QSpinBox::valueChanged, this, [set](int value) { set(float(value)); });
    walkFrom(b);
    return b;
}

void SceneForm::walkFrom(QAbstractSpinBox* box)
{
    box->findChild<QLineEdit*>()->installEventFilter(this);
}

QWidget* SceneForm::cameraPart()
{
    m_lens = new QComboBox;
    m_lens->setObjectName(QStringLiteral("sceneLens"));
    m_lens->addItems({tr("Straight"), tr("Panorama"), tr("Fisheye")});
    m_lens->setToolTip(tr("Straight: lines stay straight, one to three vanishing points. Panorama: bent round the camera, four points. "
                          "Fisheye: bent both ways, five."));
    connect(m_lens, &QComboBox::activated, this, [this](int i) {
        m_stage->change([i](glbsketch::Shot& shot) {
            if (int(shot.camera.lens) != i)
                shot.camera.width = float(k_usual[i]);
            shot.camera.lens = glbsketch::Lens(i);
        }, tr("Change the lens"));
    });
    m_takesIn = box("sceneTakesIn", k_least, k_most[0], tr("How wide the camera sees: a little is a close-up from afar, much is wide."), [this](float v) { m_stage->setFieldOfView(v, m_keep->isChecked() && m_keep->isEnabled()); });
    m_keep = new QCheckBox(tr("Keep the subject's size"));
    m_keep->setObjectName(QStringLiteral("sceneKeepSize"));
    m_keep->setToolTip(tr("The camera comes nearer or goes farther as the field of view changes, so that only the perspective is another. "
                          "The subject is the thing you clicked, else the character nearest to the middle, else what is in the middle. The straight lens only."));
    m_roll    = box("sceneRoll", -45, 45, tr("The picture leaning to a side."), tr("Tilt the camera"), [](glbsketch::Shot& shot, float v) { shot.camera.roll = v; });
    m_verticals = new QCheckBox(tr("Keep verticals straight"));
    m_verticals->setObjectName(QStringLiteral("sceneVerticals"));
    m_verticals->setToolTip(tr("Walls stay upright though the camera looks up or down. The straight lens only."));
    connect(m_verticals, &QCheckBox::toggled, this, [this](bool on) {
        m_stage->change([on](glbsketch::Shot& shot) { shot.camera.keepVerticals = on; }, tr("Keep verticals straight"));
    });
    m_grid = new QCheckBox(tr("Perspective grid"));
    m_grid->setObjectName(QStringLiteral("sceneGrid"));
    m_grid->setToolTip(tr("Squares on the floor, the walls and all that is flat, drawn in the panel too."));
    connect(m_grid, &QCheckBox::toggled, this, [this](bool on) { m_stage->setGrid(on ? m_every->value() : 0.0); });
    m_every = new QDoubleSpinBox;
    m_every->setObjectName(QStringLiteral("sceneGridEvery"));
    m_every->setRange(k_leastSquare, k_mostSquare);
    m_every->setSingleStep(k_leastSquare);
    m_every->setDecimals(2);
    m_every->setSuffix(tr(" m"));
    m_every->setValue(k_usualSquare);
    m_every->setProperty(NumberBox::k_barMaxProperty, k_barSquare);
    m_every->setKeyboardTracking(false);
    m_every->setToolTip(tr("How large a square of the grid is in the scene."));
    connect(m_every, &QDoubleSpinBox::valueChanged, this, [this](double metres) { m_stage->setGrid(metres, true); });
    walkFrom(m_every);
    auto* part = new QWidget;
    auto* form = new QFormLayout(part);
    form->setContentsMargins(0, 0, 0, 0);
    form->addRow(tr("Lens"), m_lens);
    form->addRow(tr("Field of view"), m_takesIn);
    form->addRow(m_keep);
    form->addRow(tr("Tilt"), m_roll);
    form->addRow(m_verticals);
    form->addRow(m_grid);
    form->addRow(tr("Squares"), m_every);
    return part;
}

QWidget* SceneForm::lightPart()
{
    m_sun = new QCheckBox(tr("Sun"));
    m_sun->setObjectName(QStringLiteral("sceneSun"));
    connect(m_sun, &QCheckBox::toggled, this, [this](bool on) {
        m_stage->change([on](glbsketch::Shot& shot) { shot.light.sun = on; }, on ? tr("Turn the sun on") : tr("Turn the sun off"));
    });
    m_sunYaw    = box("sceneSunFrom", -180, 180, tr("Which way the sun stands."), tr("Move the sun"), [](glbsketch::Shot& shot, float v) { shot.light.sunYaw = v; });
    m_sunHeight = box("sceneSunHeight", 3, 88, tr("How high the sun stands: low makes long shadows."), tr("Move the sun"), [](glbsketch::Shot& shot, float v) { shot.light.sunHeight = v; });
    m_occlusion = new QSpinBox;
    m_occlusion->setObjectName(QStringLiteral("sceneOcclusion"));
    m_occlusion->setRange(0, int(Script::k_mostOcclusion));
    m_occlusion->setSuffix(QStringLiteral(" %"));
    m_occlusion->setKeyboardTracking(false);
    m_occlusion->setToolTip(tr("Darkens corners and what lies close together, whatever the lights do: it gives depth to a room no light reaches. "
                               "Drawing takes some three times as long, so it is left out while the camera moves."));
    connect(m_occlusion, &QSpinBox::valueChanged, this, [this](int percent) { m_stage->setOcclusion(percent / Script::k_mostOcclusion, true); });
    walkFrom(m_occlusion);
    const auto told = [](const QString& what) {
        auto* label = new QLabel(what);
        label->setWordWrap(true);
        label->setEnabled(false);
        return label;
    };
    m_unlit = told(tr("No light reaches this picture: it is drawn without shadow."));
    m_unlit->setObjectName(QStringLiteral("sceneUnlit"));
    m_noLights = told(tr("Nothing in this scene shines. Right-click a lamp, a fire or a window in it and choose Light source, or choose here."));
    m_lights   = new QVBoxLayout;
    auto* sun  = new QFormLayout;
    sun->addRow(tr("Sun from"), m_sunYaw);
    sun->addRow(tr("Height"), m_sunHeight);
    auto* shut = new QFormLayout;
    shut->addRow(tr("Ambient occlusion"), m_occlusion);
    auto* part = new QWidget;
    auto* rows = new QVBoxLayout(part);
    rows->setContentsMargins(0, 0, 0, 0);
    rows->addWidget(m_sun);
    rows->addLayout(sun);
    rows->addLayout(m_lights);
    rows->addWidget(m_noLights);
    rows->addWidget(chooser("sceneLights", tr("Light sources"),
                            tr("Which things of the scene shine. It is kept in the scene's file, so every panel that shows it has them."), Storyboard::Mark::Light));
    rows->addWidget(m_unlit);
    rows->addLayout(shut);
    connect(m_stage, &SceneStage::litChanged, this, &SceneForm::showLights);
    return part;
}

QPushButton* SceneForm::chooser(const char* name, const QString& title, const QString& tip, Storyboard::Mark mark)
{
    auto* choose = new QPushButton(title);
    choose->setObjectName(QLatin1StringView(name));
    choose->setToolTip(tip);
    auto* menu = new QMenu(choose);
    choose->setMenu(menu);
    connect(menu, &QMenu::aboutToShow, this, [this, menu, mark] {
        menu->clear();
        if (!m_stage->model())
            return;
        QStringList names;
        for (const glbsketch::Object& thing : m_stage->model()->objects())
            names << QString::fromStdString(thing.name);
        names.sort(Qt::CaseInsensitive);
        names.removeDuplicates();
        const QStringList& those = mark == Storyboard::Mark::Light ? m_stage->lights() : m_stage->characters();
        for (const QString& name : std::as_const(names)) {
            QAction* a = menu->addAction(QString(name).replace(u'&', QStringLiteral("&&")), this, [this, name, mark](bool is) { emit markRequested(name, mark, is); });
            a->setCheckable(true);
            a->setChecked(those.contains(name));
        }
    });
    return choose;
}

void SceneForm::showLights()
{
    const QStringList names = m_stage->model() ? m_stage->lights() : QStringList();
    m_noLights->setVisible(names.isEmpty());
    m_unlit->setVisible(m_stage->model() && !m_stage->lit());
    if (names != m_shining) {   // made anew only when they are others, as in showThings()
        m_shining = names;
        while (QLayoutItem* row = m_lights->takeAt(0)) {
            row->widget()->deleteLater();
            delete row;
        }
        for (const QString& name : names) {
            auto* b = new QCheckBox(QString(name).replace(u'&', QStringLiteral("&&")));
            b->setObjectName(QStringLiteral("sceneLight-") + name);
            b->setFocusPolicy(Qt::NoFocus);
            b->setToolTip(tr("%1 shines in this panel, hidden or not.").arg(name));
            connect(b, &QCheckBox::toggled, this, [this, name](bool on) {
                m_stage->change([&](glbsketch::Shot& shot) {
                    std::erase(shot.light.sources, name.toStdString());
                    if (on)
                        shot.light.sources.push_back(name.toStdString());
                }, on ? tr("Turn %1 on").arg(name) : tr("Turn %1 off").arg(name));
            });
            m_lights->addWidget(b);
        }
        QMetaObject::invokeMethod(this, &SceneForm::widen, Qt::QueuedConnection);
    }
    const auto& on = m_stage->shot().light.sources;
    for (int i = 0; i < m_lights->count(); ++i) {
        auto*                b = static_cast<QCheckBox*>(m_lights->itemAt(i)->widget());
        const QSignalBlocker quiet(b);
        b->setChecked(std::ranges::find(on, names[i].toStdString()) != on.end());
    }
}

QWidget* SceneForm::coloursPart()
{
    const Storyboard::Colours usual;
    m_place = new ColourBox(QStringLiteral("scenePlaceColour"), tr("Colour of the place"), tr("The lines and the shadow of all that is no character, in the whole chapter."), {}, usual.place,
                            [this](const QColor& c) {
        editScript([&](Script::Document& script) { Storyboard::setGuideColours(script, Storyboard::coloursOf(script).guide, c); }, tr("Change the colour of the place"));
    });
    m_nobody = new QLabel(tr("No characters in this scene. Right-click a person in it and choose Character, or choose here."));
    m_nobody->setWordWrap(true);
    m_nobody->setEnabled(false);
    auto* part = new QWidget;
    auto* rows = new QVBoxLayout(part);
    rows->setContentsMargins(0, 0, 0, 0);
    auto* place = new QFormLayout;
    place->addRow(tr("Place"), m_place);
    m_characters = new QFormLayout;
    rows->addLayout(place);
    rows->addLayout(m_characters);
    rows->addWidget(m_nobody);
    rows->addWidget(chooser("sceneCharacters", tr("Characters"),
                            tr("Which things of the scene are characters. It is kept in the scene's file, so every panel that shows it knows them."), Storyboard::Mark::Character));
    return part;
}

void SceneForm::editScript(const std::function<void(Script::Document& script)>& change, const QString& did)
{
    m_stage->commit();   // it comes back here with setScript()
    Script::Document script = m_script;
    change(script);
    if (!(script == m_script))
        emit edited(script, did);
}

void SceneForm::showCharacters()
{
    const Storyboard::Colours colours = Storyboard::coloursOf(m_script);
    const QStringList         names   = m_stage->model() ? m_stage->characters() : QStringList();
    m_place->setColour(colours.place);
    m_nobody->setVisible(names.isEmpty());
    if (names != m_named) {   // made anew only when they are others, as in showThings()
        m_named = names;
        m_boxes.clear();
        while (m_characters->rowCount() > 0)
            m_characters->removeRow(0);
        for (const QString& name : names) {
            const auto box = [&](const QString& kind, const QString& what, const QString& tip, const QString& tick, const QColor& usual, QColor Storyboard::Colours::Person::*colour) {
                return new ColourBox(QStringLiteral("scene%1-%2").arg(kind, name), what, tip, tick, usual, [this, name, colour](const QColor& c) {
                    editScript([&](Script::Document& script) {
                        Storyboard::Colours::Person person = Storyboard::coloursOf(script).personOf(name);
                        person.*colour                     = c;
                        Storyboard::setPerson(script, person);
                    }, tr("Change the colours of %1").arg(name));
                });
            };
            const Storyboard::Colours::Person usual;
            const auto& [line, fill] = m_boxes.emplace_back(
                box(QStringLiteral("Line"), tr("Lines of %1").arg(name), tr("The lines and the shadow on %1, in the whole chapter.").arg(name), {}, usual.line, &Storyboard::Colours::Person::line),
                box(QStringLiteral("Fill"), tr("Fill of %1").arg(name), tr("What %1 is filled with, in the whole chapter. Without it what is behind shows through.").arg(name), tr("Fill"), usual.fill,
                    &Storyboard::Colours::Person::fill));
            auto* row = new QHBoxLayout;
            row->addWidget(line, 1);
            row->addWidget(fill, 2);
            m_characters->addRow(name, row);
            for (ColourBox* b : {line, fill})
                for (QWidget* w : b->findChildren<QWidget*>())
                    w->setFocusPolicy(Qt::NoFocus);   // the keys walk
        }
        QMetaObject::invokeMethod(this, &SceneForm::widen, Qt::QueuedConnection);
    }
    for (qsizetype i = 0; i < names.size(); ++i) {
        const Storyboard::Colours::Person person = colours.personOf(names[i]);
        m_boxes[i].first->setColour(person.line);
        m_boxes[i].second->setColour(person.fill);
    }
}

void SceneForm::setScript(const Script::Document& script, int picked, int panels)
{
    m_script = script;
    m_picked = picked;
    m_choice->setScript(script, picked);
    m_above->setEnabled(picked > 0);
    m_above->setText(picked > 0 ? tr("▲ Panel %1").arg(picked) : tr("▲"));
    m_below->setEnabled(picked >= 0 && picked + 1 < panels);
    m_below->setText(picked + 1 < panels ? tr("Panel %1 ▼").arg(picked + 2) : tr("▼"));
    refresh();
}

void SceneForm::refresh()
{
    const bool there = m_stage->model() != nullptr;
    for (CollapsibleSection* part : m_parts)
        part->setEnabled(there);
    const glbsketch::Shot& shot = m_stage->shot();
    const auto             set  = [](QSpinBox* b, float value) {
        const QSignalBlocker quiet(b);
        b->setValue(int(std::lround(value)));
    };
    const auto check = [](QCheckBox* b, bool on) {
        const QSignalBlocker quiet(b);
        b->setChecked(on);
    };
    const int lens = int(shot.camera.lens);
    {
        const QSignalBlocker quiet(m_lens);
        m_lens->setCurrentIndex(lens);
    }
    {
        const QSignalBlocker quiet(m_takesIn);
        m_takesIn->setMaximum(k_most[lens]);
    }
    set(m_takesIn, shot.camera.width);
    set(m_roll, shot.camera.roll);
    check(m_verticals, shot.camera.keepVerticals);
    m_verticals->setEnabled(shot.camera.lens == glbsketch::Lens::Straight);
    m_keep->setEnabled(shot.camera.lens == glbsketch::Lens::Straight);
    check(m_grid, m_stage->grid() > 0.0);
    m_every->setEnabled(m_stage->grid() > 0.0);
    if (m_stage->grid() > 0.0) {   // without one the box keeps the size to begin with
        const QSignalBlocker quiet(m_every);
        m_every->setValue(m_stage->grid());
    }
    check(m_sun, shot.light.sun);
    set(m_sunYaw, shot.light.sunYaw);
    set(m_sunHeight, shot.light.sunHeight);
    m_sunYaw->setEnabled(shot.light.sun);
    m_sunHeight->setEnabled(shot.light.sun);
    set(m_occlusion, float(m_stage->occlusion() * Script::k_mostOcclusion));
    showLights();
    showCharacters();
    showThings();
}

void SceneForm::showThings()
{
    const glbsketch::Shot& shot = m_stage->shot();
    std::map<std::string, std::vector<std::string>> versions;   // by the thing they are of
    if (m_stage->model())
        for (const glbsketch::Object& o : m_stage->model()->objects())
            if (!o.version.empty())
                versions[o.name].push_back(o.version);
    // Made anew only when they are others: a box pressed right now is not to vanish under the pointer.
    QStringList now;
    for (const auto& [of, all] : versions) {
        const auto said = std::ranges::find(shot.versions, of, &glbsketch::Shot::Version::name);
        now << QString::fromStdString(of) + u'@' + QString::fromStdString(said == shot.versions.end() ? all.front() : said->version)
            << QString::number(all.size());
    }
    for (const std::string& thing : shot.hidden)
        now << u'-' + QString::fromStdString(thing);
    now << (m_stage->model() ? QStringLiteral("there") : QString());
    if (now == m_shown)
        return;
    m_shown = now;
    for (QFormLayout* rows : {m_versions, m_hidden})
        while (rows->rowCount() > 0)
            rows->removeRow(0);

    for (const auto& [of, all] : versions) {
        auto* b = new QComboBox;
        b->setObjectName(QStringLiteral("sceneVersion-") + QString::fromStdString(of));
        b->setFocusPolicy(Qt::NoFocus);
        b->setSizeAdjustPolicy(QComboBox::AdjustToMinimumContentsLengthWithIcon);
        b->setMinimumContentsLength(k_nameLetters);
        for (const std::string& version : all)
            b->addItem(QString::fromStdString(version));
        const auto said = std::ranges::find(shot.versions, of, &glbsketch::Shot::Version::name);
        b->setCurrentIndex(said == shot.versions.end() ? 0 : b->findText(QString::fromStdString(said->version)));
        connect(b, &QComboBox::activated, this, [this, b, of] {
            m_stage->change([&](glbsketch::Shot& changed) {
                std::erase_if(changed.versions, [&](const auto& v) { return v.name == of; });
                changed.versions.push_back({of, b->currentText().toStdString()});
            }, tr("Change the version of %1").arg(QString::fromStdString(of)));
        }, Qt::QueuedConnection);   // the box may be made anew by it
        m_versions->addRow(QString::fromStdString(of), b);
    }
    m_hiddenSays->setText(shot.hidden.empty() ? tr("Nothing is hidden. Click a thing in the scene and press Del to leave it out of this panel.")
                                              : tr("Hidden in this panel"));
    for (const std::string& thing : shot.hidden) {
        const QString name = QString::fromStdString(thing);
        auto*         b    = new QPushButton(tr("Show"));
        b->setObjectName(QStringLiteral("sceneShow-") + name);
        b->setFocusPolicy(Qt::NoFocus);
        connect(b, &QPushButton::clicked, this, [this, thing, name] {
            m_stage->change([&](glbsketch::Shot& changed) { std::erase(changed.hidden, thing); }, tr("Show %1").arg(name));
        }, Qt::QueuedConnection);
        auto* row = new QHBoxLayout;
        row->addWidget(new QLabel(name), 1);
        row->addWidget(b);
        m_hidden->addRow(row);
    }
    QMetaObject::invokeMethod(this, &SceneForm::widen, Qt::QueuedConnection);   // once the new ones are styled
}

void SceneForm::widen()
{
    m_scrolled->setMinimumWidth(m_scrolled->widget()->minimumSizeHint().width() + m_scrolled->verticalScrollBar()->sizeHint().width());
}

bool SceneForm::eventFilter(QObject* watched, QEvent* event)
{
    if (event->type() == QEvent::KeyPress) {
        const auto* key = static_cast<QKeyEvent*>(event);
        const bool  letter = key->key() >= Qt::Key_A && key->key() <= Qt::Key_Z;   // an arrow is the box's own
        if (letter && !(key->modifiers() & Qt::ControlModifier) && SceneStage::isWalkingKey(key->key())) {
            m_stage->setFocus();
            const std::unique_ptr<QKeyEvent> again(key->clone());
            QCoreApplication::sendEvent(m_stage, again.get());
            return true;
        }
        if (key->key() == Qt::Key_Return || key->key() == Qt::Key_Enter)
            QMetaObject::invokeMethod(m_stage, qOverload<>(&QWidget::setFocus), Qt::QueuedConnection);   // once the box has taken it
    }
    return QWidget::eventFilter(watched, event);
}
