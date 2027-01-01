#pragma once

#include "pagefiles.hpp"
#include "storyboard.hpp"

#include <QList>
#include <QTimer>
#include <QWidget>

#include <optional>

class SceneChoice;
class SceneStore;

class CollapsibleSection;
class ColourBox;
class QCheckBox;
class QComboBox;
class QLabel;
class QPushButton;
class QSpinBox;
class QTreeWidget;

/**
 * \brief The Storyboard page's left column: the zoom, the forms and the pages.
 *
 * The forms: the picked panel's frame, and its 3D scene and where that is seen from; the page the chapter is drawn on, kept in its script (Storyboard::Shape); and what
 * cutting may do, which is the author's whatever the chapter, and remembered. Under them the pages the storyboard is cut into,
 * and what cutting it as the forms say would give, told before it is done; and how each page's PSD file stands, those to be
 * made ticked.
 *
 * It shows a script it is given and says the script an edit makes (edited()); keeping it is its owner's.
 */
class StoryboardColumn : public QWidget
{
    Q_OBJECT
public:
    //! The scenes to choose from are @p scenes', which outlives this.
    explicit StoryboardColumn(SceneStore* scenes, QWidget* parent = nullptr);

    //! Shows @p script (@p exists: the project has one), drawn on @p drawing; @p usual is the project's own page, and
    //! @p canvases the profiles there are; @p files are its pages' PSD files.
    void setScript(const Script::Document& script, bool exists, const Storyboard::Drawing& drawing,
                   const Storyboard::Shape& usual, const QList<Storyboard::Canvas>& canvases,
                   const QList<Storyboard::PageFile>& files);
    void setPicked(int panel);    //!< -1: none.
    void setZoom(double zoom);    //!< Says it; asks nothing.

    //! The tallest page the drawing program takes.
    [[nodiscard]] int tallest() const { return rules().tallest(); }

signals:
    void edited(const Script::Document& script, const QString& undoText);
    void addPanelRequested();
    void sceneRequested(int panel);   //!< A scene is to be added to the workspace, for panel @p panel.
    void editSceneRequested();        //!< The picked panel's is to be edited.
    void zoomPicked(double zoom);
    void fitRequested();
    void pagePicked(int page);   //!< Of Storyboard::pagesOf().
    //! The PSD files of @p pages are to be made, @p apart with the scenes' characters on layers of their own.
    void filesRequested(const QList<int>& pages, bool apart);
    void folderRequested();
    void limitsChanged();        //!< tallest() may be another.

private:
    [[nodiscard]] QWidget*              zoomControl();
    [[nodiscard]] QWidget*              panelForm();
    [[nodiscard]] QWidget*              scenePart();
    [[nodiscard]] QWidget*              pageForm();
    [[nodiscard]] QWidget*              cuttingForm();
    [[nodiscard]] QWidget*              pagesPart();
    void                                showFrame();
    void                                setFrame();   //!< The picked panel takes the form's measures.
    void                                showShape();
    void                                setShape();   //!< The chapter is drawn on what the form says.
    void                                setShape(const Storyboard::Shape& shape);
    void                                showPages();
    void                                showBadges();   //!< Which pages a cut would change, and which have a line through a panel.
    [[nodiscard]] std::optional<int>    firstToCut() const;   //!< The first page that is to be cut anew whether it has a PSD or not.
    void                                countTicked();   //!< The buttons say how many files are made, and whether all are ticked or none.
    void                                tickAll();       //!< Every page a file can be made of; none when all are.
    void                                pageMenu(const QPoint& at);   //!< The menu of the page at @p at in the list.
    [[nodiscard]] QList<int>            ticked() const;
    [[nodiscard]] Storyboard::PageRules rules() const;
    void                                saveRules();
    void                                preview();    //!< What cutting would give, tried and told.
    void                                cut();
    void                                removeCuts();

    SceneChoice*              m_choice;
    Script::Document          m_script;
    Script::Document          m_cut;          //!< m_script as preview() cut it.
    bool                      m_exists = false;
    Storyboard::Drawing       m_drawing;
    Storyboard::Shape         m_usual;
    QList<Storyboard::Canvas> m_canvases;
    QList<Storyboard::PageFile> m_files;
    QList<Storyboard::Placed> m_panels;
    int                       m_picked = -1;
    QTimer                    m_later;        //!< preview() once the edits pause.

    QSpinBox*           m_zoom;
    QPushButton*        m_add;
    CollapsibleSection *m_panelSection, *m_sceneSection, *m_pageSection;
    QSpinBox *          m_gap, *m_left, *m_width, *m_height;
    QCheckBox*          m_border;
    ColourBox *         m_background, *m_guide;
    QPushButton*        m_editScene;
    QComboBox*          m_like;
    QSpinBox *          m_pageWidth, *m_pageHeight, *m_marginTop, *m_marginRight, *m_marginBottom, *m_marginLeft, *m_dpi;
    QLabel*             m_canvas;
    QSpinBox *          m_gaps, *m_endGap, *m_side, *m_megapixels;
    QPushButton *       m_cutButton, *m_remove;
    QLabel*             m_says;
    QTreeWidget*        m_pages;
    QPushButton*        m_tickAll;
    QCheckBox*          m_apart;
    QPushButton *       m_make, *m_folder;
};
