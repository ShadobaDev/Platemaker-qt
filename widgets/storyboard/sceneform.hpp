/**
 * \file widgets/storyboard/sceneform.hpp
 * \brief The settings beside a scene being edited: which scene, its camera, its light, and what the panel shows of it.
 */
#pragma once

#include "scriptfile.hpp"

#include <QList>
#include <QStringList>
#include <QWidget>

#include <functional>

namespace glbsketch {
struct Shot;
}
class CollapsibleSection;
class QCheckBox;
class QAbstractSpinBox;
class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QLabel;
class QPushButton;
class QScrollArea;
class QSpinBox;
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

protected:
    bool eventFilter(QObject* watched, QEvent* event) override;   //!< W A S D walk from a number box too.

private:
    [[nodiscard]] QWidget*  cameraPart();
    [[nodiscard]] QWidget*  lightPart();
    [[nodiscard]] QSpinBox* box(const char* name, int low, int high, const QString& tip, const QString& did,
                                const std::function<void(glbsketch::Shot& shot, float value)>& set);
    void walkFrom(QAbstractSpinBox* box);  //!< Its letters walk, eventFilter().
    void refresh();
    void showThings();   //!< The versions to choose from, and what is hidden.
    void widen();        //!< No narrower than what is in it.

    SceneStage*  m_stage;
    SceneChoice* m_choice;
    int          m_picked = -1;
    QPushButton *m_above, *m_below;
    QComboBox*   m_lens;
    QSpinBox *   m_takesIn, *m_roll, *m_sunYaw, *m_sunHeight;
    QDoubleSpinBox* m_every;               //!< Metres to a square of the grid.
    QCheckBox *  m_verticals, *m_grid, *m_sun, *m_lamp;
    QList<CollapsibleSection*> m_parts;    //!< Those that need a scene.
    QScrollArea* m_scrolled;
    QWidget*     m_things;
    QFormLayout*          m_versions   = nullptr;   //!< In m_things: a row for each thing with versions,
    QLabel*               m_hiddenSays = nullptr;
    QFormLayout*          m_hidden     = nullptr;   //!< and one for each hidden thing.
    QStringList  m_shown;                  //!< What m_rows were made from.
};
