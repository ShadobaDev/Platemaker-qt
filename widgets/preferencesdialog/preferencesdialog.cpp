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
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QFontDatabase>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QRadioButton>
#include <QSlider>
#include <QTabWidget>
#include <QVBoxLayout>
#include <QDir>

using StripEdit::CanvasMenuSettings;

namespace {

//! How one MCP client is told to start Platemaker: where it goes, and what goes there.
struct AssistantSetup
{
    QString name;
    QString where;
    QString text;
};

/**
 * \brief Each client's own way, as its documentation gives it (checked 2026-12-21), for the program at @p exe.
 *
 * The program is written as each format reads it: doubled backslashes in JSON, a literal (single-quoted) string
 * in TOML and YAML, double quotes on a command line.
 */
QList<AssistantSetup> assistantSetups(const QString& exe)
{
    const QString word = QLatin1String(McpBridge::k_option);
    QString       json = exe;
    json.replace(QLatin1Char('\\'), QLatin1String("\\\\"));
    const QString mcpServers = QStringLiteral("{\n  \"mcpServers\": {\n    \"platemaker\": {\n%1"
                                              "      \"command\": \"%2\",\n      \"args\": [\"%3\"]\n    }\n  }\n}");
    return {
        {QStringLiteral("Claude Code"), PreferencesDialog::tr("Run in a terminal:"),
         QStringLiteral("claude mcp add --scope user platemaker \"%1\" %2").arg(exe, word)},
        {QStringLiteral("Claude Desktop"),
         PreferencesDialog::tr("Add to %APPDATA%\\Claude\\claude_desktop_config.json, then restart Claude Desktop:"),
         mcpServers.arg(QString(), json, word)},
        {QStringLiteral("GitHub Copilot (VS Code)"),
         PreferencesDialog::tr("Add to the MCP configuration: ~/.copilot/mcp-config.json, or .mcp.json in the workspace:"),
         mcpServers.arg(QStringLiteral("      \"type\": \"stdio\",\n"), json, word)},
        {QStringLiteral("OpenAI Codex CLI"), PreferencesDialog::tr("Add to ~/.codex/config.toml:"),
         QStringLiteral("[mcp_servers.platemaker]\ncommand = '%1'\nargs = [\"%2\"]").arg(exe, word)},
        {QStringLiteral("Gemini CLI"), PreferencesDialog::tr("Run in a terminal:"),
         QStringLiteral("gemini mcp add --scope user platemaker \"%1\" %2").arg(exe, word)},
        {QStringLiteral("Hermes Agent"), PreferencesDialog::tr("Add to ~/.hermes/config.yaml, then /reload mcp:"),
         QStringLiteral("mcp_servers:\n  platemaker:\n    command: '%1'\n    args: [\"%2\"]").arg(exe, word)},
        {PreferencesDialog::tr("Another MCP client"),
         PreferencesDialog::tr("Any client that starts a local (stdio) MCP server: give it this program and argument. "
                               "Ollama runs models and starts no server itself: use it through one of the clients "
                               "above."),
         PreferencesDialog::tr("Program:   %1\nArgument:  %2").arg(exe, word)},
    };
}

} // namespace

QWidget* PreferencesDialog::assistantPage()
{
    const McpSettings now  = McpSettings::load();
    auto*             page = new QWidget(this);
    auto*             box  = new QVBoxLayout(page);

    m_assistant = new QCheckBox(tr("Let an AI assistant on this computer connect to Platemaker"), page);
    m_assistant->setChecked(now.enabled);
    m_readOnly = new QCheckBox(tr("Read only: it may look, not change"), page);
    m_readOnly->setChecked(now.readOnly);
    auto* local = new QLabel(tr("Local only: Platemaker opens no network connection. The assistant's MCP client "
                                "starts Platemaker with the word \u201c%1\u201d, and that reaches this window.")
                                 .arg(QLatin1String(McpBridge::k_option)),
                             page);
    local->setWordWrap(true);

    const QList<AssistantSetup> setups =
        assistantSetups(QDir::toNativeSeparators(QCoreApplication::applicationFilePath()));
    auto* client = new QComboBox(page);
    for (const AssistantSetup& s : setups)
        client->addItem(s.name);
    auto* where = new QLabel(page);
    where->setWordWrap(true);
    auto* text = new QPlainTextEdit(page);
    text->setReadOnly(true);
    text->setLineWrapMode(QPlainTextEdit::NoWrap);
    text->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
    const auto show = [setups, where, text](int i) {
        where->setText(setups.at(i).where);
        text->setPlainText(setups.at(i).text);
    };
    connect(client, &QComboBox::currentIndexChanged, this, show);
    show(0);
    auto* copy = new QPushButton(tr("Copy"), page);
    connect(copy, &QPushButton::clicked, this, [text] { QApplication::clipboard()->setText(text->toPlainText()); });

    auto* clientRow = new QFormLayout;
    clientRow->addRow(tr("Assistant:"), client);
    auto* copyRow = new QHBoxLayout;
    copyRow->addStretch();
    copyRow->addWidget(copy);

    box->addWidget(m_assistant);
    box->addWidget(m_readOnly);
    box->addWidget(local);
    box->addLayout(clientRow);
    box->addWidget(where);
    box->addWidget(text, 1);
    box->addLayout(copyRow);
    return page;
}

PreferencesDialog::PreferencesDialog(QWidget* parent)
    : QDialog(parent)
{
    setWindowTitle(tr("Preferences"));
    const CanvasMenuSettings now = CanvasMenuSettings::load();

    auto* menu = new QGroupBox(tr("Strip canvas: right-click menu"), this);
    auto* form = new QFormLayout(menu);

    // Radio buttons whose id is the enum's value, so reading one back is a cast.
    const auto choices = [menu](QButtonGroup*& group, const QStringList& names, int checked) {
        group     = new QButtonGroup(menu);
        auto* box = new QVBoxLayout;
        for (int i = 0; i < names.size(); ++i) {
            auto* b = new QRadioButton(names.at(i), menu);
            b->setChecked(i == checked);
            group->addButton(b, i);
            box->addWidget(b);
        }
        return box;
    };
    form->addRow(tr("Form:"), choices(m_form, {tr("Buttons around the pointer"),
                                               tr("A plain list")},
                                      static_cast<int>(now.form)));
    form->addRow(tr("Choosing:"), choices(m_drive, {tr("Click"),
                                                    tr("Click, or hold the right button, move to an action and release")},
                                          now.flick ? 1 : 0));

    m_size = new QComboBox(menu);
    m_size->addItems({tr("Normal"), tr("Compact"), tr("Small")});
    m_size->setCurrentIndex(static_cast<int>(now.listSize));
    form->addRow(tr("Menu size:"), m_size);

    m_dim = new QSlider(Qt::Horizontal, menu);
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
    auto* editorForm = new QFormLayout(editor);
    m_tiles          = new QComboBox(editor);
    m_tiles->addItems({tr("Large"), tr("Medium"), tr("Small")});   // in TileSize's order
    m_tiles->setCurrentIndex(static_cast<int>(StripEdit::savedTileSize()));
    editorForm->addRow(tr("Tool and shape icons:"), m_tiles);

    auto* strip    = new QWidget(this);
    auto* stripBox = new QVBoxLayout(strip);
    stripBox->addWidget(menu);
    stripBox->addWidget(editor);
    stripBox->addStretch();

    auto* tabs = new QTabWidget(this);
    tabs->addTab(strip, tr("Strip"));
    tabs->addTab(assistantPage(), tr("AI assistant"));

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

    const McpSettings assistant{m_assistant->isChecked(), m_readOnly->isChecked()};
    assistant.save();
    for (QWidget* window : QApplication::topLevelWidgets())
        if (auto* server = window->findChild<McpServer*>())
            server->apply(assistant);
    QDialog::accept();
}
