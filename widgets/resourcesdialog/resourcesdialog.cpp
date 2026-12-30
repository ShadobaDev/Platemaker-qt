#include "resourcesdialog.hpp"

#include <QDialogButtonBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QHBoxLayout>
#include <QLabel>
#include <QMessageBox>
#include <QPushButton>
#include <QSaveFile>
#include <QStringList>
#include <QTabWidget>
#include <QVBoxLayout>

namespace {

constexpr int k_width = 560;   //!< Of the window at first: a text's lines are easily read at it.
constexpr int k_apart = 22, k_within = 4;   //!< Between two resources, and between the lines of one.

}  // namespace

ResourcesDialog::ResourcesDialog(const QList<Subject>& subjects, const QString& folder, QWidget* parent) : QDialog(parent), m_folder(folder)
{
    setObjectName(QStringLiteral("ResourcesDialog"));
    setWindowTitle(tr("Resources"));
    auto* tabs = new QTabWidget;
    tabs->setObjectName(QStringLiteral("resourceTabs"));
    for (const Subject& subject : subjects) {
        auto* page = new QWidget;
        auto* rows = new QVBoxLayout(page);
        rows->setSpacing(k_apart);
        for (const Resource& resource : subject.resources) {
            auto* title = new QLabel(resource.title);
            QFont bold  = title->font();
            bold.setBold(true);
            title->setFont(bold);
            auto* about = new QLabel(resource.about);
            about->setWordWrap(true);
            about->setOpenExternalLinks(true);
            QStringList names;
            for (const File& file : resource.files)
                names << file.name;
            auto* files = new QLabel(names.join(QStringLiteral(", ")));
            files->setWordWrap(true);
            files->setEnabled(false);
            auto* save = new QPushButton(tr("Save…"));
            save->setObjectName(QStringLiteral("save-") + resource.id);
            save->setAutoDefault(false);
            connect(save, &QPushButton::clicked, this, [this, resource] { this->save(resource); });

            auto* told = new QVBoxLayout;
            told->setSpacing(k_within);
            told->addWidget(title);
            told->addWidget(about);
            told->addWidget(files);
            auto* row = new QHBoxLayout;
            row->setSpacing(k_apart);
            row->addLayout(told, 1);
            row->addWidget(save, 0, Qt::AlignTop);
            rows->addLayout(row);
        }
        rows->addStretch();
        tabs->addTab(page, subject.title);
    }
    auto* buttons = new QDialogButtonBox(QDialogButtonBox::Close);
    connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
    auto* outer = new QVBoxLayout(this);
    outer->addWidget(tabs, 1);
    outer->addWidget(buttons);
    resize(k_width, sizeHint().height());
}

void ResourcesDialog::save(const Resource& resource)
{
    const bool one = resource.files.size() == 1;
    QString    to;   // the one file's path, or a folder for several
    if (one) {
        const QString name = resource.files.first().name;
        to = QFileDialog::getSaveFileName(this, resource.title, QDir(m_folder).filePath(name), QStringLiteral("*.") + QFileInfo(name).suffix());
    } else {
        to = QFileDialog::getExistingDirectory(this, resource.title, m_folder);
    }
    if (to.isEmpty())
        return;
    const auto pathOf = [&](const File& file) { return one ? to : QDir(to).filePath(file.name); };
    if (!one) {   // the system asks of a single file
        QStringList there;
        for (const File& file : resource.files)
            if (QFileInfo::exists(pathOf(file)))
                there << file.name;
        if (!there.isEmpty() && QMessageBox::question(this, resource.title, tr("Replace these in the folder?\n%1").arg(there.join(QStringLiteral(", ")))) != QMessageBox::Yes)
            return;
    }
    for (const File& file : resource.files) {
        const QByteArray bytes = file.read();
        QSaveFile        out(pathOf(file));
        if (bytes.isEmpty() || !out.open(QIODevice::WriteOnly) || out.write(bytes) != bytes.size() || !out.commit()) {
            QMessageBox::warning(this, resource.title, tr("%1 could not be written.").arg(QDir::toNativeSeparators(out.fileName())));
            return;
        }
    }
    m_folder = one ? QFileInfo(to).absolutePath() : to;
    emit saved(to);
}
