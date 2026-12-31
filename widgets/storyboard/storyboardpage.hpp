#pragma once

#include "pagefiles.hpp"
#include "scriptfile.hpp"
#include "stripdiff.hpp"

#include <QByteArray>
#include <QColor>
#include <QStringList>
#include <QWidget>

#include <platemaker/models/canvas_profile.hpp>
#include <platemaker/models/project_item.hpp>

#include <string>
#include <utility>
#include <vector>

class QSplitter;
class SceneForm;
class SceneStage;
class SceneStore;
class StoryboardColumn;
class StoryboardStrip;
namespace ScriptEdit {
class Editor;
}

/**
 * \brief The *Storyboard* page: the chapter's panels as frames on a strip, between their forms and the script.
 *
 * All three are the one script: a frame is kept with its panel (storyboard.hpp). A panel picked in one is picked in
 * the others. It shows the script it is given and says the script the author made of it; keeping it is the main window's.
 * The script editor here is its own, and shows what the Script page's does.
 */
class StoryboardPage : public QWidget
{
    Q_OBJECT
public:
    //! The panels' scenes are @p scenes', which outlives this.
    explicit StoryboardPage(SceneStore* scenes, QWidget* parent = nullptr);

    //! Shows @p script, as ScriptEdit::Editor::setScript() takes it, drawn on the page it keeps, or on
    //! @p usual; @p canvases are the profiles there are, and @p pages its pages' PSD files.
    void setScript(const Script::Document& script, const Script::Strip& strip, const QStringList& fileNames, bool exists,
                   const Storyboard::Shape& usual, const QList<Storyboard::Canvas>& canvases,
                   const QList<Storyboard::PageFile>& pages);

    //! The pages of the strip, @p inputs, whose pictures stand on the storyboard where they are drawn, their margins off as a render takes them.
    void setPictures(const std::vector<Platemaker::Models::InputFile>& inputs, const std::vector<Platemaker::Models::CanvasProfile>& canvasProfiles,
                     const std::vector<std::string>& canvasProfileIds);

    //! Gives panel @p panel the scene @p file, as Storyboard::setScene() does.
    void setScene(int panel, const QString& file);

    //! Lights up a change the author did not make: the frames of @p panels, and in the script the text-boxes @p texts
    //! (page-box, text-box); framed for @p frameMs, as Flash::overWidget().
    void flash(const QList<int>& panels, const QList<std::pair<int, int>>& texts, const QColor& colour, int frameMs);

signals:
    void edited(const Script::Document& script, const QString& undoText);
    void createRequested();   //!< The author asked for a script for a project that has none.
    //! The PSD files of these pages are to be made, @p apart as StoryboardColumn's.
    void filesRequested(const QList<int>& pages, bool apart);
    void folderRequested();                         //!< The folder they are in is to be opened.
    //! The thing @p thing of the scene @p file is to be a @p mark, or none any more: Storyboard::withMark().
    void markRequested(const QString& file, const QString& thing, Storyboard::Mark mark, bool is);
    void sceneRequested(int panel);                 //!< A scene is to be added to the workspace, for panel @p panel.
    void shown();             //!< It came to the front: it is to be given the script as it is now.

protected:
    void showEvent(QShowEvent* event) override;

private:
    //! Whether the picked panel's scene is edited: the strip stands aside then, and the column and the script are away.
    void editScene(bool on);
    void showScene();   //!< The stage and its form have the picked panel, or it is left when there is none.
    void pick(int panel, bool fromScript);
    void addPanel(int after);   //!< -1: at the end.
    void deletePanel();   //!< The picked one; its texts stay, said in the panel above.
    //! The panel's place in the script (page-box, text-box); {-1, -1} for none.
    [[nodiscard]] std::pair<int, int> placeOf(int panel) const;

    Script::Document    m_script;
    bool                m_fitted = false;   //!< The zoom fits the view's width once, at the first look.
    bool                m_staged = false;   //!< editScene().
    double              m_zoom   = 1.0;     //!< The strip's before that.
    QByteArray          m_parts, m_sceneParts;   //!< Where the lines between the parts were, on the storyboard and beside a scene.
    QSplitter*          m_split;
    SceneStage*         m_stage;
    SceneForm*          m_form;
    StoryboardColumn*   m_column;
    StoryboardStrip*    m_strip;
    ScriptEdit::Editor* m_editor;
};
