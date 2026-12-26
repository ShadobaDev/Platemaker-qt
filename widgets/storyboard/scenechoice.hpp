/**
 * \file widgets/storyboard/scenechoice.hpp
 * \brief Which 3D scene a panel shows, and from which of the places to begin from.
 */
#pragma once

#include "storyboard.hpp"

#include <QList>
#include <QString>
#include <QWidget>

#include <functional>

class QComboBox;
class QLabel;
class QPushButton;
class QToolButton;
class SceneStore;

/**
 * \brief The picked panel's scene as a form: beside the storyboard, and beside the scene while it is edited.
 *
 * It shows a script it is given and says the script an edit makes; keeping it is its owner's.
 */
class SceneChoice : public QWidget
{
    Q_OBJECT
public:
    //! The scenes to choose from are @p scenes', which outlives this.
    explicit SceneChoice(SceneStore* scenes, QWidget* parent = nullptr);

    void setScript(const Script::Document& script, int picked);   //!< @p picked: the panel, -1 for none.

signals:
    void aboutToEdit();               //!< The script it holds is to be the newest there is.
    void edited(const Script::Document& script, const QString& undoText);
    void sceneRequested(int panel);   //!< A scene is to be added to the workspace, for panel @p panel.

private:
    void refresh();
    void pickScene(int row);
    //! The picked panel's scene as @p change makes it, one step named @p did.
    void editScene(const std::function<void(Script::Document& script)>& change, const QString& did);

    SceneStore*               m_scenes;
    Script::Document          m_script;
    QList<Storyboard::Placed> m_panels;
    int                       m_picked = -1;

    QComboBox*          m_scene;
    QList<QToolButton*> m_starts;   //!< In the order of Script::k_starts.
    QPushButton *       m_fitScene, *m_takeScene;
    QLabel*             m_sceneSays;
};
