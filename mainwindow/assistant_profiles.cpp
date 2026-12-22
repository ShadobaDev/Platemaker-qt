// MainWindow — the AI assistant's tools on the workspace's canvas and output profiles, a project's choice of them,
// and the templates; see assistant.cpp. Profiles are read and written in the library's profile-bundle form
// (ProfileBundleSerializer), each write one workspace step (commitWorkspaceEdit()), as the profile managers'. A change
// of the canvas palette that would put rendered pages out of sync is refused with its effect unless the call says
// anyway: the managers ask the author there (confirmCanvasPalette()), the assistant asks in its chat.

#include "assistant.hpp"
#include "mainwindow.hpp"
#include "mcpserver.hpp"
#include "profileimpact.hpp"
#include "project.hpp"
#include "templatesdialog.hpp"

#include <platemaker/infrastructure/profile_bundle_serializer/profile_bundle_serializer.hpp>
#include <platemaker/infrastructure/workspace_editor/workspace_editor.hpp>
#include <platemaker/models/output_presets.hpp>

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

#include <algorithm>
#include <stdexcept>

using Assistant::compact;
using Platemaker::Models::CanvasProfile;
using Platemaker::Models::OutputProfile;

namespace {

constexpr QLatin1StringView k_profilesHint("; the profiles tool lists them.");

//! The id of the profile in @p profiles named @p asked by its id, or by its name when only one has it; empty if none.
template <class Profile>
std::string idOf(const std::vector<Profile>& profiles, const QString& asked)
{
    const std::string wanted = asked.toStdString();
    std::string       byName;
    int               named = 0;
    for (const Profile& p : profiles) {
        if (p.id == wanted)
            return p.id;
        if (p.name == wanted) {
            byName = p.id;
            ++named;
        }
    }
    return named == 1 ? byName : std::string();
}

//! What a canvas palette's change would do to rendered pages, one line per project.
QString effectOf(const QList<ProfileImpact>& impact)
{
    QStringList lines;
    for (const ProfileImpact& p : impact)
        lines << QStringLiteral("%1: %2 rendered page(s) out of sync (%3 with new margins, %4 matching another "
                                "profile, %5 matching none, %6 of unknown size)")
                     .arg(p.projectName).arg(p.pages()).arg(p.newMargins).arg(p.otherProfile).arg(p.noProfile)
                     .arg(p.unknownSize);
    return lines.join(QLatin1Char('\n'));
}

QString names(const QStringList& list)
{
    return list.isEmpty() ? QStringLiteral("none") : list.join(QStringLiteral(", "));
}

} // namespace

QString MainWindow::assistantShowWindow(const QString& window, const QString& item)
{
    if (window == QLatin1String("presets")) {
        QString uid;
        if (!item.isEmpty()) {
            const int at = Assistant::presetNamed(*m_presets, item);
            if (at < 0)
                return QStringLiteral("No preset \"%1\"; the presets tool lists them.").arg(item);
            uid = m_presets->presets().at(at).uid;
        }
        presetsWindow(uid, false);
        return {};
    }
    if (m_workspacePath.isEmpty())
        return QStringLiteral("No workspace is open.");
    if (window == QLatin1String("fonts")) {
        fontsWindow(false, item.isEmpty() ? QStringList() : QStringList{item});
        return {};
    }
    if (window != QLatin1String("profiles"))
        return QStringLiteral("No window \"%1\": profiles, presets or fonts.").arg(window);
    const std::vector<CanvasProfile> canvas(m_workspace.canvasProfiles().begin(), m_workspace.canvasProfiles().end());
    std::vector<OutputProfile> output(m_workspace.outputProfiles().begin(), m_workspace.outputProfiles().end());
    for (const OutputProfile& p : Platemaker::Models::outputProfilePresets())
        output.push_back(p);
    const std::string inCanvas = item.isEmpty() ? std::string() : idOf(canvas, item);
    const std::string inOutput = item.isEmpty() || !inCanvas.empty() ? std::string() : idOf(output, item);
    if (!item.isEmpty() && inCanvas.empty() && inOutput.empty())
        return QStringLiteral("No profile \"%1\"%2").arg(item, k_profilesHint);
    manageProfiles(inOutput.empty() ? ProfileKind::Canvas : ProfileKind::Output,
                   QString::fromStdString(inOutput.empty() ? inCanvas : inOutput), false);
    return {};
}

void MainWindow::registerAssistantProfileTools()
{
    McpTools& tools = m_assistant->tools();

    // The palettes as they are, and every profile an output id may name (presets live in code, not in a bundle).
    const auto outputsAndPresets = [this] {
        std::vector<OutputProfile> all(m_workspace.outputProfiles().begin(), m_workspace.outputProfiles().end());
        for (const OutputProfile& p : Platemaker::Models::outputProfilePresets())
            all.push_back(p);
        return all;
    };
    const auto canvasPalette = [this] {
        return std::vector<CanvasProfile>(m_workspace.canvasProfiles().begin(), m_workspace.canvasProfiles().end());
    };
    // The refusal of a canvas palette's change that reaches rendered pages, unless @p anyway; empty when it may go.
    const auto reaches = [this](const std::vector<CanvasProfile>& palette, bool anyway) -> QString {
        const QList<ProfileImpact> impact = canvasPaletteImpact(m_workspace, palette);
        if (impact.isEmpty() || anyway)
            return {};
        return QStringLiteral("Not changed: it would put rendered pages out of sync, so their next render differs.\n%1\n"
                              "Tell the author; if they agree, call again with anyway: true.").arg(effectOf(impact));
    };

    tools.bind(QStringLiteral("profiles"), [this](const QJsonObject&, const McpTools::Peer&) {
        if (m_workspacePath.isEmpty())
            return McpTools::text(QStringLiteral("No workspace is open."));
        const std::vector<CanvasProfile> canvas(m_workspace.canvasProfiles().begin(), m_workspace.canvasProfiles().end());
        const std::vector<OutputProfile> output(m_workspace.outputProfiles().begin(), m_workspace.outputProfiles().end());
        const QJsonObject bundle = QJsonDocument::fromJson(QByteArray::fromStdString(
            Platemaker::Infrastructure::ProfileBundleSerializer{}.serialize(canvas, output))).object();
        // The presets whole, in the bundle's form, to be copied into a profile of the author's: a bundle drops a
        // preset's id, so they go in without one and get it back here, in the same order.
        std::vector<OutputProfile> unnamed = Platemaker::Models::outputProfilePresets();
        for (OutputProfile& p : unnamed)
            p.id.clear();
        QJsonArray presets = QJsonDocument::fromJson(QByteArray::fromStdString(
            Platemaker::Infrastructure::ProfileBundleSerializer{}.serialize({}, unnamed))).object()
                                 .value("outputProfiles").toArray();
        for (qsizetype n = 0; n < presets.size(); ++n) {
            QJsonObject p = presets[n].toObject();
            p.insert("id", QString::fromStdString(Platemaker::Models::outputProfilePresets()[std::size_t(n)].id));
            presets[n] = p;
        }
        QJsonArray projects;
        for (const auto& p : m_workspace.projectItems) {
            QJsonArray linked;
            for (const std::string& id : p.canvasProfileIds())
                linked.append(QString::fromStdString(id));
            projects.append(QJsonObject{{"name", QString::fromStdString(p.name)}, {"canvasProfiles", linked},
                                        {"outputProfile", QString::fromStdString(p.outputProfileId())}});
        }
        return McpTools::text(compact({{"bundle", bundle}, {"outputPresets", presets}, {"projects", projects}}));
    });

    tools.bind(QStringLiteral("profiles_write"), [this, canvasPalette, reaches](const QJsonObject& a, const McpTools::Peer&) {
        if (const QString why = assistantUnwritable(); !why.isEmpty())
            return McpTools::text(why, true);
        const QJsonValue given = a.value("bundle");
        const QString    text  = given.isObject() ? compact(given.toObject()) : given.toString();
        Platemaker::Infrastructure::ProfileBundle in;
        try {
            in = Platemaker::Infrastructure::ProfileBundleSerializer{}.deserialize(text.toStdString());
        } catch (const std::exception& e) {
            return McpTools::text(QStringLiteral("Not a profile bundle: %1. Write it in the form the profiles tool "
                                                 "gives, with its version.").arg(QString::fromUtf8(e.what())), true);
        }
        QStringList replaced, unchanged, added;
        // Two profiles alike in every field the bundle has: what writing one over the other leaves as it was.
        const auto same = [](const auto& x, const auto& y) {
            const Platemaker::Infrastructure::ProfileBundleSerializer s;
            if constexpr (std::is_same_v<std::decay_t<decltype(x)>, CanvasProfile>)
                return s.serialize({x}, {}) == s.serialize({y}, {});
            else
                return s.serialize({}, {x}) == s.serialize({}, {y});
        };
        // An incoming profile with the id of one of the workspace's replaces it; any other is new, its id minted.
        const auto merge = [&](auto palette, auto incoming) {
            for (auto& p : incoming) {
                const auto at = std::ranges::find(palette, p.id, &std::decay_t<decltype(p)>::id);
                if (!p.id.empty() && at != palette.end()) {
                    (same(*at, p) ? unchanged : replaced) << QString::fromStdString(p.name);
                    *at = p;
                } else {
                    p.id.clear();
                    palette.push_back(p);
                    added << QString::fromStdString(p.name);
                }
            }
            return palette;
        };
        const auto canvas = merge(canvasPalette(), in.canvasProfiles);
        const auto output = merge(std::vector<OutputProfile>(m_workspace.outputProfiles().begin(),
                                                             m_workspace.outputProfiles().end()),
                                  in.outputProfiles);
        if (!in.canvasProfiles.empty())
            if (const QString why = reaches(canvas, a.value("anyway").toBool(false)); !why.isEmpty())
                return McpTools::text(why, true);
        commitWorkspaceEdit(tr("Write profiles"), [&] {
            Platemaker::Infrastructure::WorkspaceEditor editor(m_workspace);
            if (!in.canvasProfiles.empty())
                editor.replaceCanvasProfiles(canvas);
            if (!in.outputProfiles.empty())
                editor.replaceOutputProfiles(output);
            setDirty(true);
        });
        // The Profiles window forward, on what changed: the first changed or added, the last of its name being the new.
        const QString shown = !replaced.isEmpty() ? replaced.first() : !added.isEmpty() ? added.first() : QString();
        std::string   id;
        for (const CanvasProfile& p : m_workspace.canvasProfiles())
            if (QString::fromStdString(p.name) == shown)
                id = p.id;
        for (const OutputProfile& p : m_workspace.outputProfiles())
            if (id.empty() && QString::fromStdString(p.name) == shown)
                id = p.id;
        assistantShowWindow(QStringLiteral("profiles"), QString::fromStdString(id));
        return McpTools::text(QStringLiteral("Changed: %1. Added: %2; the profiles tool gives their ids. Written "
                                             "as they were: %3.")
                                  .arg(names(replaced), names(added), names(unchanged)));
    });

    tools.bind(QStringLiteral("profile_delete"), [this, canvasPalette, reaches](const QJsonObject& a, const McpTools::Peer&) {
        if (const QString why = assistantUnwritable(); !why.isEmpty())
            return McpTools::text(why, true);
        const QString asked = a.value("profile").toString();
        auto          canvas = canvasPalette();
        if (const std::string id = idOf(canvas, asked); !id.empty()) {
            std::erase_if(canvas, [&](const CanvasProfile& p) { return p.id == id; });
            if (const QString why = reaches(canvas, a.value("anyway").toBool(false)); !why.isEmpty())
                return McpTools::text(why, true);
            commitWorkspaceEdit(tr("Delete canvas profile"), [&] {
                Platemaker::Infrastructure::WorkspaceEditor(m_workspace).replaceCanvasProfiles(canvas);
                setDirty(true);
            });
            assistantShowWindow(QStringLiteral("profiles"), {});
            return McpTools::text(QStringLiteral("Deleted the canvas profile %1; projects linked to it are no longer.")
                                      .arg(asked));
        }
        std::vector<OutputProfile> output(m_workspace.outputProfiles().begin(), m_workspace.outputProfiles().end());
        const std::string          id = idOf(output, asked);
        if (id.empty())
            return McpTools::text(QStringLiteral("No profile of the author's \"%1\" (an output preset is built in and "
                                                 "stays)%2").arg(asked, k_profilesHint), true);
        QStringList users;
        for (const auto& p : m_workspace.projectItems)
            if (p.outputProfileId() == id)
                users << QString::fromStdString(p.name);
        std::erase_if(output, [&](const OutputProfile& p) { return p.id == id; });
        commitWorkspaceEdit(tr("Delete output profile"), [&] {
            Platemaker::Infrastructure::WorkspaceEditor(m_workspace).replaceOutputProfiles(output);
            setDirty(true);
        });
        manageProfiles(ProfileKind::Output, {}, false);
        return McpTools::text(QStringLiteral("Deleted the output profile %1. Projects that used it, now with the "
                                             "workspace's default: %2.").arg(asked, names(users)));
    });

    tools.bind(QStringLiteral("project_profiles"), [this, outputsAndPresets](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        if (const QString why = assistantUnwritable(); !why.isEmpty())
            return McpTools::text(why, true);
        std::optional<std::vector<std::string>> canvas;
        if (a.contains("canvas")) {
            canvas.emplace();
            const std::vector<CanvasProfile> palette(m_workspace.canvasProfiles().begin(), m_workspace.canvasProfiles().end());
            for (const QString& name : Assistant::uidsOf(a.value("canvas"))) {
                const std::string id = idOf(palette, name);
                if (id.empty())
                    return McpTools::text(QStringLiteral("No canvas profile \"%1\" (or two of that name: give its id)%2")
                                              .arg(name, k_profilesHint), true);
                canvas->push_back(id);
            }
        }
        std::optional<std::string> output;
        if (a.contains("output")) {
            const QString name = a.value("output").toString();
            output             = name.isEmpty() ? std::string() : idOf(outputsAndPresets(), name);
            if (!name.isEmpty() && output->empty())
                return McpTools::text(QStringLiteral("No output profile \"%1\"%2").arg(name, k_profilesHint), true);
        }
        if (!canvas && !output)
            return McpTools::text(QStringLiteral("Give canvas, output or both."), true);
        Project* p = assistantDoor(i);
        const QStringList refused = p->assignProfiles(canvas, output);
        p->showOwnPage(p->ownPages().value(0)->objectName());   // Pages, where the profiles are chosen
        const auto& item = m_workspace.projectItems[std::size_t(i)];
        QStringList now;
        for (const std::string& id : item.canvasProfileIds())
            now << QString::fromStdString(id);
        QString answer = QStringLiteral("Canvas profiles now: %1. Output profile: %2.")
                             .arg(names(now), item.outputProfileId().empty()
                                                  ? QStringLiteral("the workspace's default")
                                                  : QString::fromStdString(item.outputProfileId()));
        if (!refused.isEmpty())
            answer += QStringLiteral("\nNot set:\n") + refused.join(QLatin1Char('\n'));
        return McpTools::text(answer, !refused.isEmpty());
    });

    tools.bind(QStringLiteral("template_generate"), [this, canvasPalette](const QJsonObject& a, const McpTools::Peer&) {
        if (const QString why = assistantUnwritable(); !why.isEmpty())
            return McpTools::text(why, true);
        const auto        palette = canvasPalette();
        const std::string id      = idOf(palette, a.value("profile").toString());
        const auto        at      = std::ranges::find(palette, id, &CanvasProfile::id);
        if (id.empty() || at == palette.end())
            return McpTools::text(QStringLiteral("No canvas profile \"%1\"%2").arg(a.value("profile").toString(), k_profilesHint), true);
        const QString dir    = QFileInfo(m_workspacePath).absolutePath();
        const QString target = TemplatesDialog::templatePath(palette, *at, dir);
        if (QFileInfo::exists(target) && !a.value("overwrite").toBool(false))
            return McpTools::text(QStringLiteral("%1 exists: overwrite: true writes it again.")
                                      .arg(QDir::toNativeSeparators(target)), true);
        CanvasProfile render = *at;   // rendered from a copy, its bookkeeping then written onto the profile
        QString       err;
        if (!TemplatesDialog::generateTemplate(m_workspace, dir, render, err))
            return McpTools::text(err, true);
        Platemaker::Infrastructure::WorkspaceEditor(m_workspace).setCanvasProfileTemplates(id, render.templates);
        refreshAllAdvisories();   // a template it reported may be up to date now
        assistantShowWindow(QStringLiteral("profiles"), QString::fromStdString(id));
        return McpTools::text(QStringLiteral("Wrote %1. A file, so not undone with your job.")
                                  .arg(QDir::toNativeSeparators(target)));
    });
}
