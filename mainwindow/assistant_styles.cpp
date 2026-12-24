// MainWindow — the AI assistant's tools on the strip's looks: a style given in part, the presets and the fonts; see
// assistant.cpp. A look on the strip goes through assistantEdit(), one undo step as a hand edit. The presets are the
// application's (PresetStore, in its settings) and a font is a file in the workspace's folder: changing them is not
// undone with the session, by hand neither.

#include "assistant.hpp"
#include "composition.hpp"
#include "mainwindow.hpp"
#include "mcpserver.hpp"
#include "presetstore.hpp"

#include <QDir>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>

using Assistant::compact;
using Assistant::merged;
using Assistant::untaken;
using Assistant::k_objectsHint;
using Assistant::uidsOf;
using Assistant::presetNamed;

namespace {

constexpr QLatin1StringView k_presetsHint("; the presets tool lists them.");

//! What a preset is in the content's form: its balloon's shape and style (none for a text preset), its lettering.
QJsonObject lookOf(const StripEdit::BubblePreset& p)
{
    QJsonObject lettering = toJson(p.lettering);
    lettering.remove(QStringLiteral("text"));
    QJsonObject j{{"name", p.name}, {"lettering", lettering}};
    if (p.balloon)
        j.insert("balloon", QJsonObject{{"shape", toJson(p.balloon->shape)}, {"style", toJson(p.balloon->style)}});
    return j;
}

} // namespace

QString MainWindow::assistantPath(const QString& asked, bool writing, QString* why) const
{
    const QString folder = QFileInfo(m_workspacePath).absolutePath();
    const QString path   = QDir::cleanPath(m_workspacePath.isEmpty() ? QFileInfo(asked).absoluteFilePath()
                                                                     : QDir(folder).absoluteFilePath(asked));
    if (!writing || McpSettings::load().writeAnywhere)
        return path;
    // Inside, as the disk has it: links and case resolved on both sides; the file itself need not exist yet.
    const QString in = QDir(QFileInfo(folder).canonicalFilePath())
                           .relativeFilePath(QFileInfo(QFileInfo(path).absolutePath()).canonicalFilePath());
    if (!m_workspacePath.isEmpty() && QFileInfo::exists(QFileInfo(path).absolutePath()) && !in.startsWith(QLatin1String(".."))
        && !QDir::isAbsolutePath(in))
        return path;
    if (why)
        *why = m_workspacePath.isEmpty()
                 ? QStringLiteral("Save the workspace first: files are written inside its folder.")
                 : QStringLiteral("%1 is outside the workspace's folder (%2), or its folder does not exist. The author "
                                  "can let you write elsewhere: Preferences, AI assistant, \"Let it write files outside "
                                  "the workspace folder\".")
                       .arg(QDir::toNativeSeparators(path), QDir::toNativeSeparators(folder));
    return {};
}

void MainWindow::registerAssistantStyleTools()
{
    McpTools& tools = m_assistant->tools();

    tools.bind(QStringLiteral("style_set"), [this](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        if (const QString why = assistantUnwritable(); !why.isEmpty())
            return McpTools::text(why, true);
        const QStringList uids = uidsOf(a.value("objects"));
        if (const QStringList missing = assistantMissing(i, uids); !missing.isEmpty() || uids.isEmpty())
            return McpTools::text(QStringLiteral("No object %1%2").arg(missing.join(QStringLiteral(", ")), k_objectsHint), true);
        const QJsonObject style = a.value("style").toObject();
        const QJsonObject shape = a.value("shape").toObject();
        QJsonObject       lettering = a.value("lettering").toObject();
        lettering.remove(QStringLiteral("text"));   // the words themselves: text_set's
        lettering.remove(QStringLiteral("runs"));
        if (style.isEmpty() && shape.isEmpty() && lettering.isEmpty())
            return McpTools::text(QStringLiteral("Nothing to set: give style, shape or lettering."), true);

        QStringList changed, skipped, untakenKeys;
        assistantEdit(i, tr("Change the style"), [&](auto&, Composition::Map& compositions) {
            for (const QString& uid : uids) {
                const auto it = compositions.find(uid);   // none for an artwork alone
                if (it == compositions.end()) {
                    skipped << uid;
                    continue;
                }
                Composition& c    = *it;
                bool         took = false;
                if (c.balloon && !style.isEmpty()) {
                    c.balloon->style = balloonStyleFromJson(merged(toJson(c.balloon->style), style));
                    untakenKeys << untaken(style, toJson(c.balloon->style), QStringLiteral("style"));
                    took = true;
                }
                if (c.balloon && !shape.isEmpty())
                    for (Body& b : c.balloon->bodies) {
                        b.shape = shapeFromJson(merged(toJson(b.shape), shape));
                        untakenKeys << untaken(shape, toJson(b.shape), QStringLiteral("shape"));
                        took = true;
                    }
                if (!lettering.isEmpty())
                    for (Words& w : c.words) {
                        w.text = textFromJson(merged(toJson(w.text), lettering));
                        untakenKeys << untaken(lettering, toJson(w.text), QStringLiteral("lettering"));
                        took = true;
                    }
                (took ? changed : skipped) << uid;
            }
        }, uids);
        untakenKeys.removeDuplicates();
        QString answer = QStringLiteral("Restyled: %1.").arg(changed.isEmpty() ? QStringLiteral("none") : changed.join(QStringLiteral(", ")));
        if (!skipped.isEmpty())
            answer += QStringLiteral("\nLeft as they were (no balloon for style or shape, no words for lettering): %1.")
                          .arg(skipped.join(QStringLiteral(", ")));
        if (!untakenKeys.isEmpty())
            answer += QStringLiteral("\nNot as given (an unknown key, a value it cannot take, or a default the object "
                                     "tool's form leaves out): %1.")
                          .arg(untakenKeys.join(QStringLiteral(", ")));
        return McpTools::text(answer);
    });

    tools.bind(QStringLiteral("presets"), [this](const QJsonObject& a, const McpTools::Peer&) {
        if (const QString name = a.value("preset").toString(); !name.isEmpty()) {
            const int at = presetNamed(*m_presets, name);
            return at < 0 ? McpTools::text(QStringLiteral("No preset \"%1\"%2").arg(name, k_presetsHint), true)
                          : McpTools::text(compact(lookOf(m_presets->presets().at(at))));
        }
        QJsonArray list;
        for (int i = 0; i < m_presets->presets().size(); ++i) {
            const StripEdit::BubblePreset& p = m_presets->presets().at(i);
            list.append(QJsonObject{{"name", p.name},
                                    {"kind", StripEdit::isTextPreset(p) ? QStringLiteral("text") : QStringLiteral("balloon")},
                                    {"own", m_presets->isCustom(i)}});
        }
        return McpTools::text(compact({{"presets", list}}));
    });

    tools.bind(QStringLiteral("preset_apply"), [this](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        if (const QString why = assistantUnwritable(); !why.isEmpty())
            return McpTools::text(why, true);
        const QStringList uids = uidsOf(a.value("objects"));
        if (const QStringList missing = assistantMissing(i, uids); !missing.isEmpty() || uids.isEmpty())
            return McpTools::text(QStringLiteral("No object %1%2").arg(missing.join(QStringLiteral(", ")), k_objectsHint), true);
        const int at = presetNamed(*m_presets, a.value("preset").toString());
        if (at < 0)
            return McpTools::text(QStringLiteral("No preset \"%1\"%2").arg(a.value("preset").toString(), k_presetsHint), true);
        const StripEdit::BubblePreset preset = m_presets->presets().at(at);
        QStringList changed, skipped;
        assistantEdit(i, tr("Apply preset"), [&](auto&, Composition::Map& compositions) {
            for (const QString& uid : uids) {
                const auto it = compositions.find(uid);
                if (it == compositions.end() || (!it->balloon && it->words.isEmpty())) {   // artwork, a picture, a mask
                    skipped << uid;
                    continue;
                }
                Composition& c = *it;
                // As the object menu does: a balloon takes the preset's shape, a text object stays one.
                c = StripEdit::PresetStore::applied(preset, c, /*keepShape=*/!c.balloon);
                changed << uid;
            }
        }, uids);
        QString answer = QStringLiteral("Applied \"%1\" to: %2.")
                             .arg(preset.name, changed.isEmpty() ? QStringLiteral("none") : changed.join(QStringLiteral(", ")));
        if (!skipped.isEmpty())
            answer += QStringLiteral("\nNot to a picture or a mask: %1.").arg(skipped.join(QStringLiteral(", ")));
        return McpTools::text(answer);
    });

    tools.bind(QStringLiteral("preset_save"), [this](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        const QString uid  = a.value("object").toString();
        const QString name = a.value("name").toString().trimmed();
        if (name.isEmpty())
            return McpTools::text(QStringLiteral("A preset needs a name."), true);
        const Composition c = m_overlayCompositions.compositions(
            QString::fromStdString(m_workspace.projectItems[std::size_t(i)].uid)).value(uid);
        if (!assistantMissing(i, {uid}).isEmpty() || (!c.balloon && c.words.isEmpty()))
            return McpTools::text(QStringLiteral("No balloon or text object %1%2").arg(uid, k_objectsHint), true);
        if (m_presets->save(name, c, a.value("replace").toBool(false)) < 0)
            return McpTools::text(QStringLiteral("A preset of the author's is called \"%1\" already: replace: true "
                                                 "overwrites it.").arg(name), true);
        assistantShowWindow(QStringLiteral("presets"), name);
        return McpTools::text(QStringLiteral("Saved the preset \"%1\".").arg(name));
    });

    // The artist's own preset named @p name, case aside; -1 for none, with why in @p why.
    const auto ownPreset = [this](const QString& name, QString& why) {
        const int at = presetNamed(*m_presets, name);
        if (at < 0)
            why = QStringLiteral("No preset \"%1\"%2").arg(name, k_presetsHint);
        else if (!m_presets->isCustom(at))
            why = QStringLiteral("\"%1\" is built in: only the author's own presets change.").arg(name);
        return why.isEmpty() ? at : -1;
    };

    tools.bind(QStringLiteral("preset_delete"), [this, ownPreset](const QJsonObject& a, const McpTools::Peer&) {
        QString   why;
        const int at = ownPreset(a.value("preset").toString(), why);
        if (at < 0)
            return McpTools::text(why, true);
        const QString name = m_presets->presets().at(at).name;
        m_presets->remove(at);
        assistantShowWindow(QStringLiteral("presets"), {});
        return McpTools::text(QStringLiteral("Deleted the preset \"%1\"; objects that wear it keep their look.").arg(name));
    });

    tools.bind(QStringLiteral("preset_rename"), [this, ownPreset](const QJsonObject& a, const McpTools::Peer&) {
        QString   why;
        const int at = ownPreset(a.value("preset").toString(), why);
        if (at < 0)
            return McpTools::text(why, true);
        const QString to = a.value("to").toString().trimmed();
        if (!m_presets->rename(at, to))
            return McpTools::text(QStringLiteral("Not renamed: \"%1\" is empty or another preset of the author's.").arg(to), true);
        assistantShowWindow(QStringLiteral("presets"), to);
        return McpTools::text(QStringLiteral("Renamed to \"%1\".").arg(to));
    });

    tools.bind(QStringLiteral("preset_pack_import"), [this](const QJsonObject& a, const McpTools::Peer&) {
        const QString path = assistantPath(a.value("path").toString(), false, nullptr);
        QString       error;
        const int     n = m_presets->importPack(path, &error);
        if (n < 0)
            return McpTools::text(error, true);
        assistantShowWindow(QStringLiteral("presets"), {});
        return McpTools::text(QStringLiteral("Imported %1 preset(s) from %2; one named as one of the author's "
                                             "replaced it.").arg(n).arg(QDir::toNativeSeparators(path)));
    });

    tools.bind(QStringLiteral("preset_pack_export"), [this](const QJsonObject& a, const McpTools::Peer&) {
        if (m_presets->presets().size() <= m_presets->builtinCount())
            return McpTools::text(QStringLiteral("The author has no presets of their own to export."), true);
        QString asked = a.value("path").toString();
        if (QFileInfo(asked).suffix().isEmpty())
            asked += QStringLiteral(".json");
        QString       why;
        const QString path = assistantPath(asked, true, &why);
        if (path.isEmpty())
            return McpTools::text(why, true);
        QString error;
        if (!m_presets->exportPack(path, &error))
            return McpTools::text(error, true);
        return McpTools::text(QStringLiteral("Exported the author's %1 preset(s) to %2.")
                                  .arg(m_presets->presets().size() - m_presets->builtinCount())
                                  .arg(QDir::toNativeSeparators(path)));
    });

    tools.bind(QStringLiteral("fonts"), [this](const QJsonObject& a, const McpTools::Peer&) {
        if (m_workspacePath.isEmpty())
            return McpTools::text(QStringLiteral("No workspace is open."));
        QJsonArray own;
        for (const WorkspaceFont& f : workspaceFontList()) {
            const char* state = f.state == WorkspaceFont::State::Active     ? "active"
                              : f.state == WorkspaceFont::State::NextOpen   ? "active from the next open"
                                                                            : "not a font Platemaker can use";
            own.append(QJsonObject{{"file", QFileInfo(f.file).fileName()}, {"families", QJsonArray::fromStringList(f.families)},
                                   {"style", f.style}, {"state", QLatin1String(state)}, {"alsoInstalled", f.installed}});
        }
        QJsonArray missing;
        for (const auto& [family, objects] : missingFontFamilies())
            missing.append(QJsonObject{{"family", family}, {"objects", QJsonArray::fromStringList(objects)}});
        QJsonObject answer{{"workspace", own}, {"missing", missing}};
        if (const QString filter = a.value("filter").toString(); filter.isEmpty())
            answer.insert("installedCount", m_installedFamilies.size());
        else
            answer.insert("installed", QJsonArray::fromStringList(
                                           m_installedFamilies.filter(filter, Qt::CaseInsensitive)));
        return McpTools::text(compact(answer));
    });

    tools.bind(QStringLiteral("font_add"), [this](const QJsonObject& a, const McpTools::Peer&) {
        if (const QString why = assistantUnwritable(); !why.isEmpty())
            return McpTools::text(why, true);
        QStringList files;
        for (const QJsonValue& v : a.value("files").toArray())
            files << assistantPath(v.toString(), false, nullptr);
        if (files.isEmpty())
            return McpTools::text(QStringLiteral("Name the font files to add."), true);
        const auto [added, failed] = addWorkspaceFonts(files);
        QStringList names;   // the files, as the Fonts window lists them, selected there
        for (const QString& f : files)
            names << QFileInfo(f).fileName();
        fontsWindow(false, names);
        QString answer = added.isEmpty() ? QStringLiteral("No font was added.")
                                         : QStringLiteral("Added, for a lettering's fontFamily: %1.")
                                               .arg(added.join(QStringLiteral(", ")));
        if (!failed.isEmpty())
            answer += QStringLiteral("\nNot added:\n") + failed.join(QLatin1Char('\n'));
        return McpTools::text(answer, added.isEmpty());
    });
}
