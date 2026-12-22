#include "manageoutputprofilesdialog.hpp"
#include "placename.hpp"
#include "ui_manageoutputprofilesdialog.h"
#include "outputprofiledialog.hpp"
#include "dockattention.hpp"

#include <platemaker/models/output_profile.hpp>
#include <platemaker/infrastructure/id_generator/id_generator.hpp>

#include <QListWidgetItem>
#include <QMessageBox>

#include <vector>

namespace {
// Mints an "op-" id that collides with nothing already in the dialog's list. Profiles get a
// stable id inside the dialog (not only when MainWindow commits): projects refer to a profile by id,
// since names repeat once presets sit beside a user copy of the same name.
QString mintOutputProfileId(const QList<Platemaker::Models::OutputProfile> &profiles)
{
    const std::vector<Platemaker::Models::OutputProfile> taken(profiles.begin(), profiles.end());
    return QString::fromStdString(Platemaker::Infrastructure::makeUniqueOutputProfileId(taken));
}
} // namespace

ManageOutputProfilesDialog::ManageOutputProfilesDialog(QWidget *parent)
    : QDialog(parent)
    , ui(new Ui::ManageOutputProfilesDialog)
{
    ui->setupUi(this);
    goesSomewhere(ui->buttonNew);   // the profile's editor, which writes only on its Save
    goesSomewhere(ui->buttonEdit);
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);

    connect(ui->listWidgetProfiles, &QListWidget::itemSelectionChanged,
            this, &ManageOutputProfilesDialog::onSelectionChanged);
    connect(ui->listWidgetProfiles, &QListWidget::itemDoubleClicked,
            this, &ManageOutputProfilesDialog::onEditClicked);

    connect(ui->buttonNew,       &QPushButton::clicked, this, &ManageOutputProfilesDialog::onNewClicked);
    connect(ui->buttonEdit,      &QPushButton::clicked, this, &ManageOutputProfilesDialog::onEditClicked);
    connect(ui->buttonDuplicate, &QPushButton::clicked, this, &ManageOutputProfilesDialog::onDuplicateClicked);
    connect(ui->buttonDelete,    &QPushButton::clicked, this, &ManageOutputProfilesDialog::onDeleteClicked);

    updateButtonStates();
}

ManageOutputProfilesDialog::~ManageOutputProfilesDialog()
{
    delete ui;
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

void ManageOutputProfilesDialog::setProfiles(const QList<Platemaker::Models::OutputProfile> &profiles)
{
    m_profiles = profiles;
    rebuildList();
}

void ManageOutputProfilesDialog::setCommit(Commit commit)
{
    m_commit = std::move(commit);
}

void ManageOutputProfilesDialog::embed()
{
    m_embedded = true;
    setWindowFlags(Qt::Widget);
    ui->buttonClose->hide();
}

void ManageOutputProfilesDialog::reject()
{
    if (m_embedded)
        window()->close();
    else
        QDialog::reject();
}

void ManageOutputProfilesDialog::showProfile(const QString &id)
{
    for (int row = 0; row < m_profiles.size(); ++row)
        if (QString::fromStdString(m_profiles[row].id) == id) {
            showRowAttention(ui->listWidgetProfiles, row);
            return;
        }
}

// ---------------------------------------------------------------------------
// Private slots
// ---------------------------------------------------------------------------

void ManageOutputProfilesDialog::onSelectionChanged()
{
    updateButtonStates();
}

void ManageOutputProfilesDialog::onNewClicked()
{
    // Create a new profile via OutputProfileDialog; its Save adds it to the workspace.
    OutputProfileDialog dlg(this);
    if (dlg.exec() != QDialog::Accepted) return;

    Platemaker::Models::OutputProfile newProfile = dlg.profile();

    for (const auto &p : std::as_const(m_profiles)) {
        if (QString::fromStdString(p.name) == QString::fromStdString(newProfile.name)) {
            QMessageBox::warning(this, "Duplicate name",
                "A profile with that name already exists. Choose a different name.");
            return;
        }
    }

    // Give it a stable id now, so it is trackable by id on write-back.
    newProfile.id = mintOutputProfileId(m_profiles).toStdString();
    auto list = profileList();
    list.push_back(newProfile);
    m_commit(std::move(list), tr("New output profile"));
}

void ManageOutputProfilesDialog::onEditClicked()
{
    // Edit the selected profile via OutputProfileDialog; its Save writes the edit.
    const int row = selectedRow();
    if (row < 0) return;

    // OutputProfileDialog returns a profile without an id — restore the stable id
    OutputProfileDialog dlg(this);
    dlg.setProfile(m_profiles[row]);
    if (dlg.exec() != QDialog::Accepted) return;

    // OutputProfileDialog hands back the profile it was given with its fields applied, so the id —
    // which projects reference — survives the edit.
    auto list = profileList();
    list[static_cast<std::size_t>(row)] = dlg.profile();
    m_commit(std::move(list), tr("Edit output profile"));
    ui->listWidgetProfiles->setCurrentRow(row);
}

void ManageOutputProfilesDialog::onDuplicateClicked()
{
    // Duplicate & Edit: seed a copy of the selected profile (name suffixed " (copy)", fresh id) and
    // open the editor on it straight away — duplicating is the sanctioned route to customising a
    // preset, so the user lands in the editor rather than having to find and Edit the copy afterwards.
    const int row = selectedRow();
    if (row < 0) return;

    // A duplicate is an ordinary user profile with its own fresh id — the copy is no longer a preset,
    // so it is editable. The id is minted before the editor so it is stable across the round trip.
    Platemaker::Models::OutputProfile copy = m_profiles[row];
    copy.name += " (copy)";
    copy.id = mintOutputProfileId(m_profiles).toStdString();

    OutputProfileDialog dlg(this);
    dlg.setProfile(copy, ProfileSource::Unsaved);   // not saved yet: nothing to go back to
    // Atomic: cancelling the editor abandons the whole action — nothing is inserted, so a stray
    // Duplicate never leaves an unwanted "… (copy)" behind. Only an accepted edit adds the profile.
    if (dlg.exec() != QDialog::Accepted) return;

    // The copy keeps its freshly-minted id through the dialog, so it is trackable on write-back.
    auto list = profileList();
    list.insert(list.begin() + row + 1, dlg.profile());
    m_commit(std::move(list), tr("Duplicate output profile"));
    ui->listWidgetProfiles->setCurrentRow(row + 1);
}

void ManageOutputProfilesDialog::onDeleteClicked()
{
    // Delete the selected profile after confirmation.
    const int row = selectedRow();
    if (row < 0) return;

    const QString name = QString::fromStdString(m_profiles[row].name);

    // Confirm deletion
    if (m_profiles.size() == 1) {
        QMessageBox::information(this, "Cannot delete",
            "At least one output profile must exist.");
        return;
    }

    // Confirm deletion
    const auto answer = QMessageBox::question(this, "Delete profile",
        QString("Delete \"%1\"?").arg(name));
    if (answer != QMessageBox::Yes) return;

    auto list = profileList();
    list.erase(list.begin() + row);
    m_commit(std::move(list), tr("Delete output profile"));
}

// ---------------------------------------------------------------------------
// Private helpers
// ---------------------------------------------------------------------------

std::vector<Platemaker::Models::OutputProfile> ManageOutputProfilesDialog::profileList() const
{
    return {m_profiles.begin(), m_profiles.end()};
}

void ManageOutputProfilesDialog::rebuildList()
{
    // Preserve the current selection so we can restore it after rebuilding the list.
    const int previousRow = ui->listWidgetProfiles->currentRow();

    ui->listWidgetProfiles->clear();
    for (const auto &p : std::as_const(m_profiles)) {
        const QString name     = QString::fromStdString(p.name);
        // Marked from the id alone, so this dialog never needs to know a specific preset
        // and a new preset in the library shows up here without any change. Provenance is the
        // membership test on the catalogue — no "is a preset" field, no reserved id prefix.
        const bool    isPreset = Platemaker::Models::outputPresetDefById(p.id) != nullptr;

        QString label = name;
        if (isPreset) label += tr("   (preset)");

        // A preset is preset-blue, matching the output profile combo.
        auto *item = new QListWidgetItem(label);
        if (isPreset) {
            item->setForeground(QColor("#7ac8f5"));
            item->setToolTip(tr("Built-in preset — shared by every workspace, so it is "
                                "read-only. Use Duplicate to make your own version."));
        }
        ui->listWidgetProfiles->addItem(item);
    }

    // Restore the previous selection if possible, otherwise select the first item.
    const int newRow = qBound(0, previousRow, ui->listWidgetProfiles->count() - 1);
    if (ui->listWidgetProfiles->count() > 0)
        ui->listWidgetProfiles->setCurrentRow(newRow);

    updateButtonStates();
}

void ManageOutputProfilesDialog::updateButtonStates()
{
    // Enable/disable buttons based on the current selection and profile list.
    const bool hasSelection = (selectedRow() >= 0);

    // A preset identifier is the same in every workspace, which is what keeps a preset
    // recognisable across files and app updates — but only while it cannot be made to mean
    // something else. Hence read-only: no Edit, no Delete.
    //
    // Duplicate stays available. Duplicating is the intended route to a
    // customised version and already clears the id, so the copy is an ordinary profile.
    const bool isPreset = hasSelection &&
        Platemaker::Models::outputPresetDefById(m_profiles[selectedRow()].id) != nullptr;

    ui->buttonEdit->setEnabled(hasSelection && !isPreset);
    ui->buttonDuplicate->setEnabled(hasSelection);
    ui->buttonDelete->setEnabled(hasSelection && !isPreset && m_profiles.size() > 1);

    const QString presetHint =
        tr("Presets are read-only — use Duplicate to make your own version.");
    ui->buttonEdit->setToolTip(isPreset ? presetHint : QString{});
    ui->buttonDelete->setToolTip(isPreset ? presetHint : QString{});
}

int ManageOutputProfilesDialog::selectedRow() const
{
    return ui->listWidgetProfiles->currentRow();
}
