#include "managecanvasprofilesdialog.hpp"
#include "placename.hpp"
#include "ui_managecanvasprofilesdialog.h"
#include "canvasprofiledialog.hpp"
#include "badgeitemdelegate.hpp"
#include "profiledistinction.hpp"
#include "dockattention.hpp"

#include <QListWidgetItem>
#include <QMessageBox>

ManageCanvasProfilesDialog::ManageCanvasProfilesDialog(QWidget *parent)
    : QDialog(parent)
    , ui(new Ui::ManageCanvasProfilesDialog)
{
    ui->setupUi(this);
    goesSomewhere(ui->buttonNew);   // the profile's editor, which writes only on its Save
    goesSomewhere(ui->buttonEdit);
    goesSomewhere(ui->buttonRemoveUnused);   // a list, which removes only on its Remove
    setWindowFlags(windowFlags() & ~Qt::WindowContextHelpButtonHint);
    // Profiles that share a name carry chips: what sets each apart, or that it is a duplicate.
    ui->listWidgetProfiles->setItemDelegate(new BadgeItemDelegate(ui->listWidgetProfiles));

    connect(ui->listWidgetProfiles,      &QListWidget::itemSelectionChanged,
            this, &ManageCanvasProfilesDialog::onSelectionChanged);
    connect(ui->listWidgetProfiles,      &QListWidget::itemDoubleClicked,
            this, &ManageCanvasProfilesDialog::onEditClicked);

    connect(ui->buttonNew,               &QPushButton::clicked, this, &ManageCanvasProfilesDialog::onNewClicked);
    connect(ui->buttonEdit,              &QPushButton::clicked, this, &ManageCanvasProfilesDialog::onEditClicked);
    connect(ui->buttonDuplicate,         &QPushButton::clicked, this, &ManageCanvasProfilesDialog::onDuplicateClicked);
    connect(ui->buttonDelete,            &QPushButton::clicked, this, &ManageCanvasProfilesDialog::onDeleteClicked);
    connect(ui->buttonRemoveUnused,      &QPushButton::clicked, this, &ManageCanvasProfilesDialog::removeUnusedRequested);
    connect(ui->buttonGenerateTemplates, &QPushButton::clicked, this, &ManageCanvasProfilesDialog::onGenerateTemplatesClicked);

    ui->buttonGenerateTemplates->setText(tr("Generate template from selected…"));

    updateButtonStates();
}

ManageCanvasProfilesDialog::~ManageCanvasProfilesDialog()
{
    delete ui;
}

// ---------------------------------------------------------------------------
// Public API
// ---------------------------------------------------------------------------

void ManageCanvasProfilesDialog::setProfiles(const QList<Platemaker::Models::CanvasProfile> &profiles, const QStringList &unused)
{
    m_profiles = profiles;
    m_unused   = unused;
    rebuildList();
}

void ManageCanvasProfilesDialog::setChangeCheck(ChangeCheck check)
{
    m_changeCheck = std::move(check);
}

void ManageCanvasProfilesDialog::setCommit(Commit commit)
{
    m_commit = std::move(commit);
}

void ManageCanvasProfilesDialog::embed()
{
    m_embedded = true;
    setWindowFlags(Qt::Widget);
    ui->buttonClose->hide();
}

void ManageCanvasProfilesDialog::reject()
{
    if (m_embedded)
        window()->close();
    else
        QDialog::reject();
}

void ManageCanvasProfilesDialog::showProfile(const QString &id)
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

void ManageCanvasProfilesDialog::onSelectionChanged()
{
    updateButtonStates();
}

void ManageCanvasProfilesDialog::onNewClicked()
{
    // A name may repeat — the list tells such profiles apart — and an identical one is warned about.
    // Its Save asks what the new profile puts out of sync, in the editor, so Cancel goes back to it.
    const auto palette = profilePalette();
    CanvasProfileDialog dlg(this);
    dlg.setExistingProfiles(palette);
    dlg.setSaveCheck([this, &dlg, &palette](const Platemaker::Models::CanvasProfile& cp) {
        return !m_changeCheck || m_changeCheck(&dlg, withProfile(palette, cp), PaletteChange::Save);
    });
    if (dlg.exec() != QDialog::Accepted) return;

    m_commit(withProfile(palette, dlg.profile()), tr("New canvas profile"));
    ui->listWidgetProfiles->setCurrentRow(ui->listWidgetProfiles->count() - 1);   // appended
}

void ManageCanvasProfilesDialog::onEditClicked()
{
    const int row = selectedRow();
    if (row < 0) return;

    const auto palette = profilePalette();
    CanvasProfileDialog dlg(this);
    dlg.setProfile(m_profiles[row]);
    dlg.setExistingProfiles(palette);
    dlg.setSaveCheck([this, &dlg, &palette](const Platemaker::Models::CanvasProfile& cp) {
        return !m_changeCheck || m_changeCheck(&dlg, withProfile(palette, cp), PaletteChange::Save);
    });
    if (dlg.exec() != QDialog::Accepted) return;

    // CanvasProfileDialog hands back the profile it was given with its fields applied, so the id
    // (project links) and templates survive the edit. If template-affecting fields changed, the
    // fingerprint check flags the template Outdated.
    m_commit(withProfile(palette, dlg.profile()), tr("Edit canvas profile"));
    ui->listWidgetProfiles->setCurrentRow(row);
}

void ManageCanvasProfilesDialog::onDuplicateClicked()
{
    // Duplicate & Edit: seed a copy of the selected profile (name + " (copy)") and open the editor on
    // it straight away, mirroring the output-profile dialog so both behave the same.
    const int row = selectedRow();
    if (row < 0) return;

    Platemaker::Models::CanvasProfile copy = m_profiles[row];
    copy.name += " (copy)";
    copy.id.clear();             // the library mints its id when it is written
    copy.templates.clear();      // a duplicate has no template of its own yet

    auto palette = profilePalette();
    CanvasProfileDialog dlg(this);
    dlg.setProfile(copy, ProfileSource::Unsaved);   // not saved yet: nothing to go back to
    dlg.setExistingProfiles(palette);
    dlg.setSaveCheck([this, &dlg, &palette](const Platemaker::Models::CanvasProfile& cp) {
        return !m_changeCheck || m_changeCheck(&dlg, withProfile(palette, cp), PaletteChange::Save);
    });
    // Cancelling the editor abandons the whole action: only a saved copy is added.
    if (dlg.exec() != QDialog::Accepted) return;

    palette.insert(palette.begin() + row + 1, dlg.profile());
    m_commit(std::move(palette), tr("Duplicate canvas profile"));
    ui->listWidgetProfiles->setCurrentRow(row + 1);
}

void ManageCanvasProfilesDialog::onDeleteClicked()
{
    // Delete the selected profile after confirmation.
    const int row = selectedRow();
    if (row < 0) return;

    const QString name = QString::fromStdString(m_profiles[row].name);

    if (m_profiles.size() == 1) {
        QMessageBox::information(this, tr("Cannot delete"),
            tr("At least one canvas profile must exist."));
        return;
    }

    const auto answer = QMessageBox::question(this, tr("Delete profile"),
        tr("Delete \"%1\"?").arg(name));
    if (answer != QMessageBox::Yes) return;

    auto palette = profilePalette();
    palette.erase(palette.begin() + row);
    if (m_changeCheck && !m_changeCheck(this, palette, PaletteChange::Delete))
        return;

    m_commit(std::move(palette), tr("Delete canvas profile"));
}

void ManageCanvasProfilesDialog::onGenerateTemplatesClicked()
{
    // Generate for the selected row — MainWindow handles the rest.
    const int row = selectedRow();
    if (row < 0) return;
    emit generateTemplatesRequested(m_profiles[row]);
}

// ---------------------------------------------------------------------------
// Private helpers
// ---------------------------------------------------------------------------

std::vector<Platemaker::Models::CanvasProfile> ManageCanvasProfilesDialog::profilePalette() const
{
    return {m_profiles.begin(), m_profiles.end()};
}

void ManageCanvasProfilesDialog::rebuildList()
{
    // Preserve the current selection so we can restore it after rebuilding the list.
    const int previousRow = ui->listWidgetProfiles->currentRow();

    ui->listWidgetProfiles->clear();
    for (const auto &p : std::as_const(m_profiles)) {
        auto *item = new QListWidgetItem(QString::fromStdString(p.name));
        // A name may repeat: what sets this profile apart from its namesakes, or that it is a duplicate.
        const QPalette &colours = ui->listWidgetProfiles->palette();
        QList<Badge>    badges  = profileDistinctionBadges(profilePalette(), p, colours);
        if (m_unused.contains(QString::fromStdString(p.id)))
            badges << toneBadge(BadgeTone::Neutral, tr("unused"),
                                tr("No page of a storyboard or of a strip is of this size any more: the storyboard was cut otherwise since. "
                                   "Remove unused… removes it."), colours);
        item->setData(BadgeItemDelegate::k_badgesRole, QVariant::fromValue(badges));
        ui->listWidgetProfiles->addItem(item);
    }

    // Restore selection
    const int newRow = qBound(0, previousRow, ui->listWidgetProfiles->count() - 1);
    if (ui->listWidgetProfiles->count() > 0)
        ui->listWidgetProfiles->setCurrentRow(newRow);

    updateButtonStates();
}

void ManageCanvasProfilesDialog::updateButtonStates()
{
    const bool hasSelection = (selectedRow() >= 0);

    ui->buttonEdit->setEnabled(hasSelection);
    ui->buttonDuplicate->setEnabled(hasSelection);
    ui->buttonDelete->setEnabled(hasSelection && m_profiles.size() > 1);
    ui->buttonGenerateTemplates->setEnabled(hasSelection);
}

int ManageCanvasProfilesDialog::selectedRow() const
{
    return ui->listWidgetProfiles->currentRow();
}
