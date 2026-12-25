#pragma once

#include "scriptfile.hpp"
#include "storyboardstrip.hpp"
#include "stripdiff.hpp"

#include <QStringList>
#include <QWidget>

class QCheckBox;
class QLabel;
class QPushButton;
class QSpinBox;
namespace ScriptEdit {
class Editor;
}

/**
 * \brief The *Storyboard* page: the chapter's panels as frames on a strip, and its script beside them.
 *
 * Both sides are the one script: a frame is kept with its panel (storyboard.hpp). A panel picked on one side is picked on the
 * other. It shows the script it is given and says the script the author made of it; keeping it is the main window's.
 * The script editor here is its own, and shows what the Script page's does.
 */
class StoryboardPage : public QWidget
{
    Q_OBJECT
public:
    explicit StoryboardPage(QWidget* parent = nullptr);

    //! Shows @p script, as ScriptEdit::Editor::setScript() takes it, on a strip as wide as @p drawing.
    void setScript(const Script::Document& script, const Script::Strip& strip, const QStringList& fileNames, bool exists,
                   const Storyboard::Drawing& drawing);

signals:
    void edited(const Script::Document& script, const QString& undoText);
    void createRequested();   //!< The author asked for a script for a project that has none.
    void shown();             //!< It came to the front: it is to be given the script as it is now.

protected:
    void showEvent(QShowEvent* event) override;

private:
    void pick(int panel, bool fromScript);
    void showMeasures();   //!< The boxes say the picked frame's measures.
    void setMeasures();    //!< The picked frame takes the boxes' measures.
    void addPanel();
    void cutPages();       //!< *Cut into pages…*: asks how, and cuts.
    //! The panel's place in the script (page-box, text-box); {-1, -1} for none.
    [[nodiscard]] std::pair<int, int> placeOf(int panel) const;

    Script::Document    m_script;
    bool                m_exists = false;
    Storyboard::Drawing m_drawing;
    bool                m_fitted = false;   //!< The zoom fits the view's width once, at the first look.
    StoryboardStrip*          m_strip;
    ScriptEdit::Editor* m_editor;
    QSpinBox *          m_zoom, *m_gap, *m_left, *m_width, *m_height;
    QCheckBox*          m_border;
    QPushButton *       m_add, *m_cut;
    QLabel*             m_length;
};
