#ifndef PREFERENCESDIALOG_HPP
#define PREFERENCESDIALOG_HPP

#include <QDialog>

class QButtonGroup;
class QCheckBox;
class QComboBox;
class QSlider;
class QSpinBox;

/**
 * \brief *Edit → Preferences…*: how this person likes the application to work.
 *
 * The application's settings (`QSettings`), never a workspace's: nothing here travels with a comic. Today it holds
 * the strip canvas's right-click menu (StripEdit::CanvasMenuSettings) and the strip editor's tile size
 * (StripEdit::TileSize), and whether an AI assistant may connect (McpSettings); OK saves, and applies the tile
 * size to the editors already open and the assistant's access to the running server; Cancel leaves them as they
 * were.
 */
class PreferencesDialog : public QDialog
{
    Q_OBJECT

public:
    explicit PreferencesDialog(QWidget* parent = nullptr);

    //! Saves what the dialog shows.
    void accept() override;

private:
    //! The *AI assistant* tab: access, read-only, and how each MCP client is told to start Platemaker.
    [[nodiscard]] QWidget* assistantPage();

    QButtonGroup* m_form  = nullptr;   //!< Buttons and list, or the plain menu.
    QButtonGroup* m_drive = nullptr;   //!< Click, or click or flick.
    QComboBox*    m_size  = nullptr;
    QSlider*      m_dim   = nullptr;
    QComboBox*    m_tiles = nullptr;   //!< The strip editor's tile size: Large, Medium, Small.
    QCheckBox*    m_assistant = nullptr;   //!< An AI assistant may connect (McpSettings::enabled).
    QCheckBox*    m_readOnly  = nullptr;   //!< …but not change anything (McpSettings::readOnly).
    QSpinBox*     m_markSeconds = nullptr; //!< How long its changes stay framed (McpSettings::markSeconds).
    QSpinBox*     m_pace = nullptr;        //!< The least time between its changes (McpSettings::paceMs).
    QCheckBox*    m_writeAnywhere = nullptr;   //!< It may write files outside the workspace's folder.
};

#endif // PREFERENCESDIALOG_HPP
