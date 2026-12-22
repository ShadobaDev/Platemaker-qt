// MainWindow — the AI assistant's tools on a project's pages and its render; see assistant.cpp. The pages go through
// the project's own doors (Project::addPages(), removePages(), reorderPages()), one undo step each, as the buttons'
// once answered; a render runs as Refresh all's batch does, so nothing stops to ask: what would ask is skipped,
// with why.

#include "assistant.hpp"
#include "mainwindow.hpp"
#include "mcpcontrol.hpp"
#include "mcpserver.hpp"
#include "project.hpp"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>

using Assistant::compact;

namespace {

constexpr QLatin1StringView k_pagesHint("; the project tool lists them.");

} // namespace

void MainWindow::registerAssistantPageTools()
{
    McpTools& tools = m_assistant->tools();

    // Why the project's pages cannot change now; empty when they can.
    const auto pagesLocked = [this]() -> QString {
        if (m_rendering)
            return QStringLiteral("A render is running: the pages change once it is done (render_status).");
        return assistantUnwritable();
    };
    // The Pages page of project @p i forward, the tiles of @p uids lit.
    const auto showPages = [this](int i, const QStringList& uids) {
        Project* p = assistantDoor(i);
        p->showOwnPage(p->ownPages().value(0)->objectName());   // Pages, Workflow
        p->flashPages(uids, m_assistantControl->sessionColour(), McpSettings::load().markMs());
    };
    // Project @p i's pages in their order.
    const auto ordered = [this](int i) {
        std::vector<const Platemaker::Models::InputFile*> pages;
        for (const auto& f : m_workspace.projectItems[std::size_t(i)].getInputImages())
            pages.push_back(&f);
        std::ranges::sort(pages, {}, &Platemaker::Models::InputFile::order);
        return pages;
    };

    tools.bind(QStringLiteral("pages_add"), [this, pagesLocked, showPages](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        if (const QString why = pagesLocked(); !why.isEmpty())
            return McpTools::text(why, true);
        QStringList files, missing;
        for (const QJsonValue& v : a.value("files").toArray()) {
            const QString path = assistantPath(v.toString(), false, nullptr);
            (QFileInfo(path).isFile() ? files : missing) << QDir::toNativeSeparators(path);
        }
        if (files.isEmpty())
            return McpTools::text(QStringLiteral("No file to add%1.")
                                      .arg(missing.isEmpty() ? QString() : QStringLiteral(": not found ") + missing.join(QStringLiteral(", "))),
                                  true);
        QSet<std::string> before;
        for (const auto& f : m_workspace.projectItems[std::size_t(i)].getInputImages())
            before.insert(f.uid);
        assistantDoor(i)->addPages(files);
        QStringList added;
        for (const auto& f : m_workspace.projectItems[std::size_t(i)].getInputImages())
            if (!before.contains(f.uid))
                added << QString::fromStdString(f.uid);
        showPages(i, added);
        QString answer = QStringLiteral("Added %1 page(s): %2.").arg(added.size())
                             .arg(added.isEmpty() ? QStringLiteral("none, they are pages already") : added.join(QStringLiteral(", ")));
        if (!missing.isEmpty())
            answer += QStringLiteral("\nNot found: ") + missing.join(QStringLiteral(", "));
        return McpTools::text(answer);
    });

    tools.bind(QStringLiteral("pages_remove"), [this, pagesLocked, showPages, ordered](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        if (const QString why = pagesLocked(); !why.isEmpty())
            return McpTools::text(why, true);
        QSet<QString> going;
        for (const QString& page : Assistant::uidsOf(a.value("pages"))) {
            const QString uid = assistantPage(i, page);
            if (uid.isEmpty())
                return McpTools::text(QStringLiteral("No page \"%1\"%2").arg(page, k_pagesHint), true);
            going.insert(uid);
        }
        if (going.isEmpty())
            return McpTools::text(QStringLiteral("Name the pages to remove."), true);
        std::vector<std::string> remaining;
        for (const auto* f : ordered(i))
            if (!going.contains(QString::fromStdString(f->uid)))
                remaining.push_back(f->filePath);
        const bool        deleteThem = a.value("delete_objects").toBool(false);
        const QStringList stranded   = assistantDoor(i)->objectsOnPagesGone(remaining);
        assistantDoor(i)->removePages(remaining, tr("Remove inputs"), deleteThem);
        showPages(i, {});
        QString answer = QStringLiteral("Removed %1 page(s); their files are left on disk.").arg(going.size());
        if (!stranded.isEmpty())
            answer += (deleteThem ? QStringLiteral("\nDeleted with them: ")
                                  : QStringLiteral("\nLeft unanchored (a render leaves them out until object_move "
                                                   "gives them a page): "))
                    + stranded.join(QStringLiteral(", "));
        return McpTools::text(answer);
    });

    tools.bind(QStringLiteral("pages_order"), [this, pagesLocked, showPages, ordered](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        if (const QString why = pagesLocked(); !why.isEmpty())
            return McpTools::text(why, true);
        std::vector<std::string> uids;
        for (const QString& page : Assistant::uidsOf(a.value("pages"))) {
            const QString uid = assistantPage(i, page);
            if (uid.isEmpty())
                return McpTools::text(QStringLiteral("No page \"%1\"%2").arg(page, k_pagesHint), true);
            uids.push_back(uid.toStdString());
        }
        QStringList moved;   // a page whose place changes
        const auto  before = ordered(i);
        for (std::size_t n = 0; n < before.size() && n < uids.size(); ++n)
            if (before[n]->uid != uids[n])
                moved << QString::fromStdString(uids[n]);
        if (!assistantDoor(i)->reorderPages(uids))
            return McpTools::text(QStringLiteral("Give every page of the project once, in the new order%1")
                                      .arg(k_pagesHint), true);
        showPages(i, moved);
        return McpTools::text(QStringLiteral("Reordered; pages moved: %1.")
                                  .arg(moved.isEmpty() ? QStringLiteral("none") : moved.join(QStringLiteral(", "))));
    });

    tools.bind(QStringLiteral("render"), [this](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        if (m_rendering)
            return McpTools::text(QStringLiteral("A render is running already: render_status reports it."), true);
        if (const QString why = assistantUnwritable(); !why.isEmpty())
            return McpTools::text(why, true);
        // As a batch: settings changed since the last render re-render only when the author agreed (anyway).
        m_configChangePolicy = a.value("anyway").toBool(false) ? ConfigChangePolicy::AlreadyConfirmed
                                                                : ConfigChangePolicy::DeclineAll;
        m_assistantRendering = true;
        startBatch({i});
        if (m_rendering)
            return McpTools::text(QStringLiteral("Started %1: its files are checked first, and it may still be skipped "
                                                 "then; render_status reports how it goes.")
                                      .arg(QString::fromStdString(m_workspace.projectItems[std::size_t(i)].name)));
        return McpTools::text(QStringLiteral("Not rendered: %1.")
                                  .arg((m_lastBatch.skipped + m_lastBatch.failed).join(QStringLiteral("; "))),
                              m_lastBatch.rendered.isEmpty());
    });

    tools.bind(QStringLiteral("render_status"), [this](const QJsonObject&, const McpTools::Peer&) {
        QJsonObject status{{"rendering", m_rendering}};
        if (m_rendering && m_renderProjectIndex >= 0) {
            status.insert("project", QString::fromStdString(m_workspace.projectItems[std::size_t(m_renderProjectIndex)].name));
            status.insert("slices", QJsonObject{{"done", m_renderDone}, {"of", m_renderTotal}});
        }
        status.insert("last", QJsonObject{{"rendered", QJsonArray::fromStringList(m_lastBatch.rendered)},
                                          {"skipped", QJsonArray::fromStringList(m_lastBatch.skipped)},
                                          {"failed", QJsonArray::fromStringList(m_lastBatch.failed)}});
        return McpTools::text(compact(status));
    });
}
