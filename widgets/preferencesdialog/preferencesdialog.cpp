#include "preferencesdialog.hpp"
#include "diffview.hpp"
#include "mcpbridge.hpp"
#include "mcpserver.hpp"

#include "objectstack/canvasmenu.hpp"
#include "properties/shapeeditor.hpp"
#include "tilesize.hpp"
#include "toolrail/toolrail.hpp"

#include <QApplication>
#include <QButtonGroup>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QSpinBox>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QFontDatabase>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QScrollBar>
#include <QSlider>
#include <QTabWidget>
#include <QTextDocument>
#include <QVBoxLayout>
#include <QDir>

using StripEdit::CanvasMenuSettings;

namespace {

//! The longest the assistant's frame may be asked to stay, in seconds.
constexpr int k_maxMarkSeconds = 60;
//! The pause between an assistant's changes: up to this, in steps of this, in milliseconds.
constexpr int k_maxPaceMs  = 5000;
constexpr int k_paceStepMs = 250;

//! The lines a command box shows, and a configuration box.
constexpr int k_commandLines = 2;
constexpr int k_configLines  = 9;

//! A command to type, or why there is none.
struct Command
{
    QString text;
    bool    offered = true;
};

Command none(const QString& why)
{
    return {why, false};
}

//! How one MCP client is told to start Platemaker: in PowerShell, in Bash, or in its configuration file.
struct AssistantSetup
{
    QString name;
    QString note;          //!< What to know first; may be empty.
    Command powershell;
    Command bash;
    QString configFile;    //!< Where the snippet goes.
    QString config;
};

/**
 * \brief Each client's own way, as its documentation gives it (checked 2026-12-21; the Claude app
 *        2026-12-28), for the program at @p exe.
 *
 * The program is written as each place reads it: double quotes on a command line, doubled backslashes in JSON, a
 * literal (single-quoted) string in TOML. PowerShell drops a bare `--` before a script (`codex.ps1`) sees it, so
 * there it is quoted; and Windows PowerShell 5.1 cannot hand JSON to a program intact (it drops the quotes, or
 * `cmd` splits it at a space), so no command that takes JSON is offered for it.
 */
QList<AssistantSetup> assistantSetups(const QString& exe)
{
    const QString word = QLatin1String(McpBridge::k_option);
    QString       json = exe;
    json.replace(QLatin1Char('\\'), QLatin1String("\\\\"));
    const QString mcpServers = QStringLiteral("{\n  \"mcpServers\": {\n    \"platemaker\": {\n%1"
                                              "      \"command\": \"%2\",\n      \"args\": [\"%3\"]\n    }\n  }\n}");
    const QString stdioType  = QStringLiteral("      \"type\": \"stdio\",\n");
    const Command noCommand  = none(PreferencesDialog::tr("No command: edit its configuration file."));
    const QString claude     = QStringLiteral("claude mcp add --scope user platemaker \"%1\" %2").arg(exe, word);
    const QString gemini     = QStringLiteral("gemini mcp add --scope user platemaker \"%1\" %2").arg(exe, word);
    const QString hermes     = QStringLiteral("hermes mcp add platemaker --command \"%1\" --args %2").arg(exe, word);
    return {
        {QStringLiteral("Claude Code"),
         PreferencesDialog::tr("Also for the Code tab of the Claude app, in a session that runs on this computer. A session "
                               "in the cloud cannot reach Platemaker."),
         {claude}, {claude},
         PreferencesDialog::tr(".mcp.json in a project's folder (that project only):"),
         mcpServers.arg(stdioType, json, word)},
        {QStringLiteral("Claude Desktop"),
         PreferencesDialog::tr("For the Claude app's chat and Cowork; its Code tab needs only Claude Code's setup. In "
                               "Claude, Settings > Desktop app > Extensions > Edit config shows the file. Quit Claude, "
                               "edit the file, then open Claude again."),
         noCommand, noCommand, QStringLiteral("claude_desktop_config.json:"),
         mcpServers.arg(QString(), json, word)},
        {QStringLiteral("GitHub Copilot (VS Code)"), {},
         none(PreferencesDialog::tr("Windows PowerShell cannot pass this command's JSON intact: use Bash, or the file.")),
         {QStringLiteral("code --add-mcp '{\"name\":\"platemaker\",\"type\":\"stdio\",\"command\":\"%1\",\"args\":[\"%2\"]}'")
              .arg(json, word)},
         PreferencesDialog::tr("~/.copilot/mcp-config.json, or .mcp.json in a workspace:"),
         mcpServers.arg(stdioType, json, word)},
        {QStringLiteral("OpenAI Codex CLI"), {},
         {QStringLiteral("codex mcp add platemaker '--' \"%1\" %2").arg(exe, word)},
         {QStringLiteral("codex mcp add platemaker -- \"%1\" %2").arg(exe, word)},
         QStringLiteral("~/.codex/config.toml:"),
         QStringLiteral("[mcp_servers.platemaker]\ncommand = '%1'\nargs = [\"%2\"]").arg(exe, word)},
        {QStringLiteral("Gemini CLI"), {}, {gemini}, {gemini}, QStringLiteral("~/.gemini/settings.json:"),
         mcpServers.arg(QString(), json, word)},
        {QStringLiteral("Hermes Agent"),
         PreferencesDialog::tr("Hermes connects to list the tools before it saves the server: run its command while "
                               "Platemaker is open with access on. After editing the file instead, /reload mcp."),
         {hermes}, {hermes}, QStringLiteral("~/.hermes/config.yaml:"),
         QStringLiteral("mcp_servers:\n  platemaker:\n    command: '%1'\n    args: [\"%2\"]").arg(exe, word)},
        {PreferencesDialog::tr("Another MCP client"),
         PreferencesDialog::tr("Any client that starts a local (stdio) MCP server: give it this program and argument. "
                               "Ollama runs models and starts no server itself: use it through one of the clients "
                               "above."),
         noCommand, noCommand, PreferencesDialog::tr("The client's own settings:"),
         PreferencesDialog::tr("Program:   %1\nArgument:  %2").arg(exe, word)},
    };
}

/// The file a client starts: this program, or the AppImage it runs from, whose contents are mounted at a new path
/// each time. APPIMAGE alone does not say so: a program started from another AppImage inherits it.
QString programToStart()
{
    const QString self  = QCoreApplication::applicationFilePath();
    const QString mount = qEnvironmentVariable("APPDIR");
    const QString image = qEnvironmentVariable("APPIMAGE");
    return !image.isEmpty() && !mount.isEmpty() && self.startsWith(mount + QLatin1Char('/')) ? image : self;
}

} // namespace

QWidget* PreferencesDialog::assistantPage()
{
    const McpSettings now  = McpSettings::load();
    auto*             page = new QWidget(this);
    auto*             box  = new QVBoxLayout(page);

    m_assistant = new QCheckBox(tr("Let an AI assistant on this computer connect to Platemaker"), page);
    m_assistant->setObjectName(QStringLiteral("assistant"));
    m_assistant->setChecked(now.enabled);
    m_readOnly = new QCheckBox(tr("Read only: it may look, not change"), page);
    m_readOnly->setObjectName(QStringLiteral("readOnly"));
    m_readOnly->setChecked(now.readOnly);
    m_writeAnywhere = new QCheckBox(tr("Let it write files outside the workspace folder"), page);
    m_writeAnywhere->setObjectName(QStringLiteral("writeAnywhere"));
    m_writeAnywhere->setChecked(now.writeAnywhere);
    m_writeAnywhere->setToolTip(tr("A preset pack it exports, say. Off, it writes only inside the folder the "
                                   "workspace file is in; it reads from anywhere either way."));
    m_markSeconds = new QSpinBox(page);
    m_markSeconds->setObjectName(QStringLiteral("markSeconds"));
    m_markSeconds->setRange(0, k_maxMarkSeconds);
    m_markSeconds->setSuffix(tr(" s"));
    m_markSeconds->setSpecialValueText(tr("None"));
    m_markSeconds->setValue(now.markSeconds);
    m_markSeconds->setToolTip(tr("How long a frame in the assistant's colour stays around what it changed."));
    m_pace = new QSpinBox(page);
    m_pace->setObjectName(QStringLiteral("pace"));
    m_pace->setRange(0, k_maxPaceMs);
    m_pace->setSingleStep(k_paceStepMs);
    m_pace->setSuffix(tr(" ms"));
    m_pace->setSpecialValueText(tr("None"));
    m_pace->setValue(now.paceMs);
    m_pace->setToolTip(tr("The least time between two of the assistant's changes, so you can follow them. It reads "
                          "and looks without waiting."));
    auto* local = new QLabel(tr("Local only: Platemaker opens no network connection. The assistant's MCP client "
                                "starts Platemaker with the word \u201c%1\u201d, and that reaches this window.")
                                 .arg(QLatin1String(McpBridge::k_option)),
                             page);
    local->setWordWrap(true);

    const QList<AssistantSetup> setups =
        assistantSetups(QDir::toNativeSeparators(programToStart()));
    auto* client = new QComboBox(page);
    client->setObjectName(QStringLiteral("client"));
    for (const AssistantSetup& s : setups)
        client->addItem(s.name);
    auto* note = new QLabel(page);
    note->setWordWrap(true);

    // One way to set it up: a title, the text, and Copy beside it; a way there is none of says why, greyed.
    auto*      ways = new QGridLayout;
    const auto way  = [this, page, ways](const QString& name, int lines) {
        auto* title = new QLabel(page);
        auto* text  = new QPlainTextEdit(page);
        text->setObjectName(name);
        text->setReadOnly(true);
        text->setLineWrapMode(QPlainTextEdit::NoWrap);
        text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
        text->setFixedHeight(text->fontMetrics().lineSpacing() * lines + 2 * text->frameWidth()
                             + int(2 * text->document()->documentMargin()) + text->horizontalScrollBar()->sizeHint().height());
        auto* copy = new QPushButton(tr("Copy"), page);
        copy->setObjectName(name + QStringLiteral("Copy"));
        connect(copy, &QPushButton::clicked, this, [text] { QApplication::clipboard()->setText(text->toPlainText()); });
        const int row = ways->rowCount();
        ways->addWidget(title, row, 0, 1, 2);
        ways->addWidget(text, row + 1, 0);
        ways->addWidget(copy, row + 1, 1, Qt::AlignTop);
        return [title, text, copy](const QString& heading, const QString& content, bool offered) {
            title->setText(heading);
            text->setPlainText(offered ? content : QString());
            text->setPlaceholderText(offered ? QString() : content);
            copy->setEnabled(offered);
        };
    };
    const auto powershell = way(QStringLiteral("powershell"), k_commandLines);
    const auto bash       = way(QStringLiteral("bash"), k_commandLines);
    const auto config     = way(QStringLiteral("config"), k_configLines);

    const auto show = [setups, note, powershell, bash, config](int i) {
        const AssistantSetup& s = setups.at(i);
        note->setText(s.note);
        note->setVisible(!s.note.isEmpty());
        powershell(tr("PowerShell:"), s.powershell.text, s.powershell.offered);
        bash(tr("Bash:"), s.bash.text, s.bash.offered);
        config(tr("Configuration file, %1").arg(s.configFile), s.config, true);
    };
    connect(client, &QComboBox::currentIndexChanged, this, show);
    show(0);

    auto* clientRow = new QFormLayout;
    clientRow->addRow(tr("Assistant:"), client);
    auto* markRow = new QFormLayout;
    markRow->addRow(tr("Frame around its changes:"), m_markSeconds);
    markRow->addRow(tr("Pause between its changes:"), m_pace);

    box->addWidget(m_assistant);
    box->addWidget(m_readOnly);
    box->addWidget(m_writeAnywhere);
    box->addLayout(markRow);
    box->addWidget(local);
    box->addLayout(clientRow);
    box->addWidget(note);
    box->addLayout(ways);
    box->addStretch();
    return page;
}

PreferencesDialog::PreferencesDialog(QWidget* parent)
    : QDialog(parent)
{
    setObjectName(QStringLiteral("PreferencesDialog"));
    setWindowTitle(tr("Preferences"));
    const CanvasMenuSettings now = CanvasMenuSettings::load();

    auto* menu = new QGroupBox(tr("Strip and storyboard: right-click menu"), this);
    menu->setObjectName(QStringLiteral("canvasMenu"));
    auto* form = new QFormLayout(menu);

    // Radio buttons whose id is the enum's value, so reading one back is a cast.
    const auto choices = [menu](const QString& name, QButtonGroup*& group, const QStringList& names, int checked) {
        group     = new QButtonGroup(menu);
        auto* box = new QVBoxLayout;
        for (int i = 0; i < names.size(); ++i) {
            auto* b = new QRadioButton(names.at(i), menu);
            b->setObjectName(name + QString::number(i));
            b->setChecked(i == checked);
            group->addButton(b, i);
            box->addWidget(b);
        }
        return box;
    };
    form->addRow(tr("Form:"), choices(QStringLiteral("menuForm"), m_form, {tr("Buttons around the pointer"),
                                               tr("A plain list")},
                                      static_cast<int>(now.form)));
    form->addRow(tr("Choosing:"), choices(QStringLiteral("menuChoosing"), m_drive, {tr("Click"),
                                                    tr("Click, or hold the right button, move to an action and release")},
                                          now.flick ? 1 : 0));

    m_size = new QComboBox(menu);
    m_size->setObjectName(QStringLiteral("size"));
    m_size->addItems({tr("Normal"), tr("Compact"), tr("Small")});
    m_size->setCurrentIndex(static_cast<int>(now.listSize));
    form->addRow(tr("Menu size:"), m_size);

    m_dim = new QSlider(Qt::Horizontal, menu);
    m_dim->setObjectName(QStringLiteral("dim"));
    m_dim->setRange(0, CanvasMenuSettings::k_maxDim);
    m_dim->setValue(now.dimPercent);
    auto* dimValue = new QLabel(menu);
    const auto showDim = [dimValue](int v) { dimValue->setText(tr("%1 %").arg(v)); };
    showDim(now.dimPercent);
    connect(m_dim, &QSlider::valueChanged, this, showDim);
    auto* dimRow = new QHBoxLayout;
    dimRow->addWidget(m_dim, 1);
    dimRow->addWidget(dimValue);
    form->addRow(tr("Dim:"), dimRow);

    // The size and the dim belong to the buttons' form: the plain menu is the system's own.
    const auto formChanged = [this] {
        const bool buttons = m_form->checkedId() == static_cast<int>(CanvasMenuSettings::Form::Buttons);
        for (QAbstractButton* b : m_drive->buttons())
            b->setEnabled(buttons);
        m_size->setEnabled(buttons);
        m_dim->setEnabled(buttons);
    };
    connect(m_form, &QButtonGroup::idClicked, this, formChanged);
    formChanged();

    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
    connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);

    auto* editor     = new QGroupBox(tr("Strip editor"), this);
    editor->setObjectName(QStringLiteral("editor"));
    auto* editorForm = new QFormLayout(editor);
    m_tiles          = new QComboBox(editor);
    m_tiles->setObjectName(QStringLiteral("tiles"));
    m_tiles->addItems({tr("Large"), tr("Medium"), tr("Small")});   // in TileSize's order
    m_tiles->setCurrentIndex(static_cast<int>(StripEdit::savedTileSize()));
    editorForm->addRow(tr("Tool and shape icons:"), m_tiles);

    auto* strip    = new QWidget(this);
    auto* stripBox = new QVBoxLayout(strip);
    stripBox->addWidget(menu);
    stripBox->addWidget(editor);
    stripBox->addStretch();

    auto* tabs = new QTabWidget(this);
    tabs->setObjectName(QStringLiteral("tabs"));
    QWidget* const assistant = assistantPage();
    strip->setObjectName(QStringLiteral("stripTab"));
    assistant->setObjectName(QStringLiteral("assistantTab"));
    tabs->addTab(strip, tr("Strip"));
    tabs->addTab(assistant, tr("AI assistant"));

    auto* page = new QVBoxLayout(this);
    page->addWidget(tabs);
    page->addWidget(buttons);
}

void PreferencesDialog::accept()
{
    CanvasMenuSettings s;
    s.form       = static_cast<CanvasMenuSettings::Form>(m_form->checkedId());
    s.flick      = m_drive->checkedId() == 1;
    s.listSize   = static_cast<CanvasMenuSettings::ListSize>(m_size->currentIndex());
    s.dimPercent = m_dim->value();
    s.save();

    // The tiles already on screen take the new size now; the ones built later read it themselves.
    StripEdit::saveTileSize(static_cast<StripEdit::TileSize>(m_tiles->currentIndex()));
    for (QWidget* window : QApplication::topLevelWidgets()) {
        for (StripEdit::ToolRail* rail : window->findChildren<StripEdit::ToolRail*>())
            rail->applyTileSize();
        for (StripEdit::ShapeEditor* shapes : window->findChildren<StripEdit::ShapeEditor*>())
            shapes->applyTileSize();
        for (Diff::View* diff : window->findChildren<Diff::View*>())
            diff->applyTileSize();
    }

    const McpSettings assistant{m_assistant->isChecked(), m_readOnly->isChecked(), m_markSeconds->value(),
                                m_writeAnywhere->isChecked(), m_pace->value()};
    assistant.save();
    for (QWidget* window : QApplication::topLevelWidgets())
        if (auto* server = window->findChild<McpServer*>())
            server->apply(assistant);
    QDialog::accept();
}
