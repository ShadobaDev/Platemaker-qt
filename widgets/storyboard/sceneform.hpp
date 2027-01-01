/**
 * \file widgets/storyboard/sceneform.hpp
 * \brief The settings beside a scene being edited: which scene, its camera, its light, and what the panel shows of it.
 */
#pragma once

#include "scenecolours.hpp"
#include "scriptfile.hpp"

#include <QList>
#include <QStringList>
#include <QWidget>

#include <functional>
#include <utility>

namespace glbsketch {
struct Shot;
}
class CollapsibleSection;
class ColourBox;
class QCheckBox;
class QAbstractSpinBox;
class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QLabel;
class QPushButton;
class QScrollArea;
class QSpinBox;
class QVBoxLayout;
class SceneChoice;
class SceneStage;
class SceneStore;

//! Shows the shot of a SceneStage, which it changes, and leads from panel to panel.
class SceneForm : public QWidget
{
    Q_OBJECT
public:
    //! @p stage and @p scenes outlive this.
    SceneForm(SceneStage* stage, SceneStore* scenes, QWidget* parent = nullptr);

    //! The panel edited is @p picked of @p panels in @p script.
    void setScript(const Script::Document& script, int picked, int panels);

signals:
    void edited(const Script::Document& script, const QString& undoText);
    void sceneRequested(int panel);
    void pickRequested(int panel);
    void done();
    void markRequested(const QString& thing, Storyboard::Mark mark, bool is);   //!< As SceneStage's.

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;   //!< W A S D walk from a number box too.

private:
    [[nodiscard]] QWidget*  cameraPart();
    [[nodiscard]] QWidget*  lightPart();
    [[nodiscard]] QSpinBox* box(const char* name, int low, int high, const QString& tip, const QString& did,
                                const std::function<void(glbsketch::Shot& shot, float value)>& set);
    [[nodiscard]] QSpinBox* box(const char* name, int low, int high, const QString& tip, const std::function<void(float value)>& set);
    void walkFrom(QAbstractSpinBox* box);  //!< Its letters walk, eventFilter().
    void refresh();
    void showThings();   //!< The versions to choose from, and what is hidden.
    [[nodiscard]] QWidget* coloursPart();
    void showCharacters();   //!< Those of the scene, each with its colours.
    void showLights();       //!< Those of the scene, each to be put out in this panel.
    //! A button that lists every thing of the scene, those that are @p mark ticked.
    [[nodiscard]] QPushButton* chooser(const char* name, const QString& title, const QString& tip, Storyboard::Mark mark);
    //! The script with @p change made, once the stage has said its own: one step named @p did.
    void editScript(const std::function<void(Script::Document& script)>& change, const QString& did);
    void widen();        //!< No narrower than what is in it.

    SceneStage*  m_stage;
    SceneChoice* m_choice;
    Script::Document m_script;
    int          m_picked = -1;
    QPushButton *m_above, *m_below;
    QComboBox*   m_lens;
    QSpinBox *   m_takesIn, *m_roll, *m_sunYaw, *m_sunHeight;
    QDoubleSpinBox* m_every;               //!< Metres to a square of the grid.
    QCheckBox *  m_verticals, *m_grid, *m_sun, *m_keep;
    QSpinBox*    m_occlusion;
    QVBoxLayout* m_lights;                 //!< A box for each light of the scene,
    QStringList  m_shining;                //!< and its name.
    QLabel *     m_unlit, *m_noLights;     //!< Say that no light reaches the picture; how a light is made, while there is none.
    QList<CollapsibleSection*> m_parts;    //!< Those that need a scene.
    QScrollArea* m_scrolled;
    QWidget*     m_things;
    QFormLayout*          m_versions   = nullptr;   //!< In m_things: a row for each thing with versions,
    QLabel*               m_hiddenSays = nullptr;
    QFormLayout*          m_hidden     = nullptr;   //!< and one for each hidden thing.
    QStringList  m_shown;                  //!< What m_rows were made from.
    ColourBox*   m_place = nullptr;
    QLabel*      m_nobody = nullptr;       //!< Says how a character is made, while there is none.
    QFormLayout* m_characters = nullptr;   //!< A row for each,
    QList<std::pair<ColourBox*, ColourBox*>> m_boxes;   //!< its line and its fill,
    QStringList  m_named;                  //!< and its name.
};
