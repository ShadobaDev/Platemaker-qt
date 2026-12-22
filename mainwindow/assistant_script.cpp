// MainWindow — the AI assistant's tools on the script, and on the script beside the strip (Sync strip); see
// assistant.cpp.

#include "importdiff.hpp"
#include "mainwindow.hpp"
#include "mcpcontrol.hpp"
#include "mcpserver.hpp"
#include "scriptfile.hpp"
#include "stripdiff.hpp"

#include <QFile>
#include <QHash>
#include <QJsonObject>

void MainWindow::registerAssistantScriptTools()
{
    McpTools& tools = m_assistant->tools();

    tools.bind(QStringLiteral("script_read"), [this](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        const QString uid = QString::fromStdString(m_workspace.projectItems[std::size_t(i)].uid);
        return McpTools::text(QString::fromUtf8(Script::write(m_scripts.document(uid))));
    });

    tools.bind(QStringLiteral("script_write"), [this](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        const QString uid = QString::fromStdString(m_workspace.projectItems[std::size_t(i)].uid);
        // Written past an open import, it would land under the author's review of the import.
        if (m_scriptImports.contains(uid))
            return McpTools::text(QStringLiteral("The author is reviewing an import into this script: it "
                                                 "is written once that review is closed."),
                                  true);
        const Script::Reading reading = Script::read(a.value("script").toString().toUtf8());
        if (!reading.error.isEmpty()) {
            QString why = reading.error;   // the XML reader's own words, most with their full stop
            if (!why.endsWith(QLatin1Char('.')))
                why += QLatin1Char('.');
            return McpTools::text(QStringLiteral("Not a script, at line %1: %2 Nothing was written.")
                                      .arg(reading.errorLine)
                                      .arg(why),
                                  true);
        }
        // Before and after as the editor shows them (following the strip), to tell what changed.
        Script::Document before = m_scripts.document(uid);
        Script::follow(before, scriptStripOf(i));
        replaceScript(uid, reading.document, tr("Script written by the AI assistant"));
        const Script::Document       after = m_scripts.document(uid);
        const Script::ImportComparison c     = Script::compareImport(before, after);

        QList<std::pair<int, int>> changed;   // added, changed or moved: lit up
        for (int p = 0; p < c.texts.size(); ++p)
            for (int t = 0; t < c.texts[p].size(); ++t)
                if (const Script::ImportPair& pair = c.texts[p][t];
                    pair.project.isNull() || pair.textDiffers || pair.pageDiffers)
                    changed.append({p, t});
        QStringList removed;   // gone: nothing left to light up, so named
        for (int p = 0; p < c.project.size(); ++p)
            for (int t = 0; t < c.project[p].size(); ++t)
                if (c.project[p][t].isNull())
                    removed << QStringLiteral("page %1: \"%2\"").arg(p + 1).arg(before.pages[p].texts[t].text);
        if (!changed.isEmpty())
            showScriptChange(i, changed, m_assistantControl->sessionColour(), McpSettings::load().markMs());

        QString answer = QStringLiteral("The script was written: %1 text(s) added or changed, %2 removed.")
                             .arg(changed.size())
                             .arg(removed.size());
        if (!removed.isEmpty())
            answer += QStringLiteral("\nRemoved:\n") + removed.join(QLatin1Char('\n'));
        if (const QStringList problems = scriptProblems(reading.problems); !problems.isEmpty())
            answer += QStringLiteral("\nSome lines may not say what was meant:\n")
                    + problems.join(QLatin1Char('\n'));
        return McpTools::text(answer);
    });

    // The script beside the strip (Sync strip, as the Workflow map opens it), so the author sees both sides; an
    // empty answer when it is, else why not.
    const auto besideStrip = [this](int i) -> QString {
        const QString uid = QString::fromStdString(m_workspace.projectItems[std::size_t(i)].uid);
        if (m_scriptImports.contains(uid))
            return QStringLiteral("The author is reviewing an import into this script: finish that first.");
        if (!m_scripts.has(uid))
            return QStringLiteral("This project has no script yet: write one with script_write.");
        openStripEditorDock(i);
        compareWithScript(uid, true);
        return stripDiffOf(i) ? QString() : QStringLiteral("The strip and the script could not be put side by side.");
    };

    tools.bind(QStringLiteral("strip_from_script"), [this, besideStrip](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        if (const QString why = besideStrip(i); !why.isEmpty())
            return McpTools::text(why, true);
        const auto&            item   = m_workspace.projectItems[std::size_t(i)];
        const QString          uid    = QString::fromStdString(item.uid);
        const Composition::Map before = m_overlayCompositions.compositions(uid);
        QHash<QString, std::string> pageBefore;
        for (const auto& o : item.getStripOverlays())
            pageBefore.insert(QString::fromStdString(o.uid), o.anchorInputUid);

        const int texts = allWithStrip(uid, false);
        if (texts == 0)
            return McpTools::text(QStringLiteral("Nothing to give: the strip already says what the script "
                                                 "says, but for texts on pages bound to no page."));
        const Composition::Map after = m_overlayCompositions.compositions(uid);
        QStringList changed;   // made, or saying or standing otherwise
        for (const auto& o : item.getStripOverlays()) {
            const QString u = QString::fromStdString(o.uid);
            if (!pageBefore.contains(u) || pageBefore.value(u) != o.anchorInputUid
                || before.value(u) != after.value(u))
                changed << u;
        }
        showStripChange(i, changed, m_assistantControl->sessionColour(), McpSettings::load().markMs());
        return McpTools::text(QStringLiteral("%1 text(s) given to the strip; objects made or changed: %2.")
                                  .arg(texts)
                                  .arg(changed.isEmpty() ? QStringLiteral("none (the workspace may need "
                                                                          "saving first)")
                                                         : changed.join(QStringLiteral(", "))));
    });

    tools.bind(QStringLiteral("script_from_strip"), [this, besideStrip](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        if (const QString why = besideStrip(i); !why.isEmpty())
            return McpTools::text(why, true);
        const QString       uid   = QString::fromStdString(m_workspace.projectItems[std::size_t(i)].uid);
        const Script::Strip strip = scriptStripOf(i, nullptr, true);
        Script::Document    before = m_scripts.document(uid);
        Script::follow(before, strip);   // as the editor shows it: its indexes

        const int texts = allWithStrip(uid, true);
        if (texts == 0)
            return McpTools::text(QStringLiteral("Nothing to take: the script already says what the strip says."));
        Script::Document after = m_scripts.document(uid);
        Script::follow(after, strip);
        const Script::ImportComparison c = Script::compareImport(before, after);
        QList<std::pair<int, int>>     changed;
        for (int p = 0; p < c.texts.size(); ++p)
            for (int t = 0; t < c.texts[p].size(); ++t)
                if (const Script::ImportPair& pair = c.texts[p][t];
                    pair.project.isNull() || pair.textDiffers || pair.pageDiffers)
                    changed.append({p, t});
        showScriptChange(i, changed, m_assistantControl->sessionColour(), McpSettings::load().markMs());
        return McpTools::text(QStringLiteral("%1 text(s) taken into the script.").arg(texts));
    });

    tools.bind(QStringLiteral("script_schema"), [](const QJsonObject&, const McpTools::Peer&) {
        QFile xsd(QStringLiteral(":/script/script.xsd"));
        return xsd.open(QIODevice::ReadOnly) ? McpTools::text(QString::fromUtf8(xsd.readAll()))
                                             : McpTools::text(QStringLiteral("The schema is missing."), true);
    });
}
