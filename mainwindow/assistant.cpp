// MainWindow — what an AI assistant may call: the tools on m_assistant that reach this window's state. The
// protocol, the socket and the control session live in mcp/; these are the application's side of it.

#include "importdiff.hpp"
#include "mainwindow.hpp"
#include "mcpcontrol.hpp"
#include "mcpserver.hpp"
#include "presetstore.hpp"
#include "project.hpp"
#include "retext.hpp"
#include "workspacelock.hpp"
#include "editor.hpp"
#include "flash.hpp"
#include "scriptfile.hpp"
#include "stripdiff.hpp"

#include <algorithm>
#include <chrono>

#include <platemaker/infrastructure/project_editor/project_editor.hpp>

#include <QDockWidget>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

namespace {

//! The schema of a tool that names one project.
QJsonObject projectArgument()
{
    return QJsonDocument::fromJson(R"({"type":"object","properties":{
        "project":{"type":"string","description":"The project: its name, as the workspace tool lists it, or its uid."}},
        "required":["project"]})").object();
}

QJsonObject noArguments()
{
    return QJsonObject{{"type", "object"}, {"properties", QJsonObject{}}};
}

QString compact(const QJsonObject& o)
{
    return QString::fromUtf8(QJsonDocument(o).toJson(QJsonDocument::Compact));
}

//! What an object is, in one word: its role first (the GUI sets it, isMaskObject()), then what its composition
//! draws; "artwork" for an asset alone. A balloon with a mask is a balloon: the mask hides part of its drawing.
QString kindOf(const Platemaker::Models::StripOverlay& o, const Composition* c)
{
    using Platemaker::Models::OverlayRole;
    if (o.role == OverlayRole::Mask)
        return QStringLiteral("mask");
    if (o.role == OverlayRole::Censor)
        return QStringLiteral("censor");
    if (c && c->balloon)
        return QStringLiteral("balloon");
    if (c && c->picture)
        return QStringLiteral("picture");
    if (c && !c->words.isEmpty())
        return QStringLiteral("text");
    return QStringLiteral("artwork");
}

//! One object's line in a project's outline: what it is, where, and what it says; no geometry.
QJsonObject outlineOf(const Platemaker::Models::StripOverlay& o, const Composition* c)
{
    QJsonObject j{{"uid", QString::fromStdString(o.uid)}, {"kind", kindOf(o, c)},
                  {"x", o.xFrac}, {"y", o.yFrac}, {"w", o.wFrac}};
    if (!o.enabled)
        j.insert("enabled", false);
    if (!o.groupUid.empty())
        j.insert("group", QString::fromStdString(o.groupUid));
    if (c && !c->preset.isEmpty())
        j.insert("preset", c->preset.name);
    if (c && !c->words.isEmpty()) {
        QJsonArray text;
        for (const Words& w : c->words)
            text.append(w.text.body);
        j.insert("text", text);
    }
    return j;
}

//! How long a change stays framed, as the author set it (Preferences → AI assistant).
int markMs()
{
    return int(std::chrono::milliseconds(std::chrono::seconds(McpSettings::load().markSeconds)).count());
}

} // namespace

int MainWindow::projectIndexForAssistant(const QString& uidOrName) const
{
    const int byUid = projectIndexForUid(uidOrName);
    if (byUid >= 0)
        return byUid;
    for (int i = 0; i < int(m_workspace.projectItems.size()); ++i)   // a project's name is unique in its workspace
        if (QString::fromStdString(m_workspace.projectItems[std::size_t(i)].name) == uidOrName)
            return i;
    return -1;
}

void MainWindow::registerAssistantTools()
{
    McpTools& tools = m_assistant->tools();

    // The one answer for a project not found: what there is, so the assistant can ask again.
    const auto unknown = [this](const QString& asked) {
        QStringList names;
        for (const auto& p : m_workspace.projectItems)
            names << QString::fromStdString(p.name);
        return McpTools::text(names.isEmpty() ? QStringLiteral("No project is open.")
                                              : QStringLiteral("No project \"%1\". The projects: %2.")
                                                    .arg(asked, names.join(QStringLiteral(", "))),
                              true);
    };

    tools.add({QStringLiteral("workspace"), tr("read the workspace"),
               QStringLiteral("The open workspace as Platemaker holds it now, unsaved changes included: its file, its projects (uid, name, pages, objects on the strip) and "
                              "its canvas and output profiles. Start here: the other tools name a project as this "
                              "one lists it."),
               noArguments(), McpTools::Kind::Read, [this](const QJsonObject&, const McpTools::Peer&) {
                   if (m_workspacePath.isEmpty())
                       return McpTools::text(QStringLiteral("No workspace is open."));
                   QJsonArray projects;
                   for (const auto& p : m_workspace.projectItems)
                       projects.append(QJsonObject{{"uid", QString::fromStdString(p.uid)},
                                                   {"name", QString::fromStdString(p.name)},
                                                   {"pages", int(p.getInputImages().size())},
                                                   {"objects", int(p.getStripOverlays().size())}});
                   QJsonArray canvas, output;
                   for (const auto& c : m_workspace.canvasProfiles())
                       canvas.append(QString::fromStdString(c.name));
                   for (const auto& o : m_workspace.outputProfiles())
                       output.append(QString::fromStdString(o.name));
                   return McpTools::text(compact({{"file", m_workspacePath},
                                                  {"projects", projects},
                                                  {"canvasProfiles", canvas},
                                                  {"outputProfiles", output}}));
               }});

    tools.add({QStringLiteral("project"), tr("read a project"),
               QStringLiteral("One project's outline: its pages in strip order, each with how many objects are on "
                              "it and those objects in drawing order (uid, kind, place as fractions of the strip's width, the text of "
                              "its words); objects on no page come last. The object tool gives one object whole."),
               projectArgument(), McpTools::Kind::Read,
               [this, unknown](const QJsonObject& a, const McpTools::Peer&) {
                   const QString asked = a.value("project").toString();
                   const int     i     = projectIndexForAssistant(asked);
                   if (i < 0)
                       return unknown(asked);
                   const auto& p = m_workspace.projectItems[std::size_t(i)];
                   const Composition::Map compositions =
                       m_overlayCompositions.compositions(QString::fromStdString(p.uid));

                   std::vector<const Platemaker::Models::InputFile*> inputs;
                   for (const auto& f : p.getInputImages())
                       inputs.push_back(&f);
                   std::ranges::sort(inputs, {}, &Platemaker::Models::InputFile::order);

                   QHash<QString, QJsonArray> onPage;   // page uid → its objects; "" for none of the pages
                   for (const auto& o : p.getStripOverlays()) {
                       const auto it = compositions.constFind(QString::fromStdString(o.uid));
                       onPage[QString::fromStdString(o.anchorInputUid)].append(
                           outlineOf(o, it == compositions.cend() ? nullptr : &*it));
                   }
                   QJsonArray pages;
                   for (const auto* f : inputs) {
                       const QString    uid     = QString::fromStdString(f->uid);
                       const QJsonArray objects = onPage.take(uid);
                       // The count is given, not left to be counted: models miscount a long array.
                       pages.append(QJsonObject{{"uid", uid},
                                                {"file", QFileInfo(QString::fromStdString(f->filePath)).fileName()},
                                                {"count", objects.size()},
                                                {"objects", objects}});
                   }
                   QJsonArray onNoPage;   // unanchored, or anchored to a page that is gone
                   for (const QJsonArray& rest : std::as_const(onPage))
                       for (const QJsonValue& v : rest)
                           onNoPage.append(v);
                   QJsonObject outline{{"uid", QString::fromStdString(p.uid)},
                                       {"name", QString::fromStdString(p.name)},
                                       {"pages", pages}};
                   if (!onNoPage.isEmpty())
                       outline.insert("onNoPage", onNoPage);
                   return McpTools::text(compact(outline));
               }});

    tools.add({QStringLiteral("object"), tr("read an object"),
               QStringLiteral("One object of a project whole, as the workspace file keeps it: its placement and its "
                              "content (a balloon's shapes, tails and style, its words with their lettering, a "
                              "picture, a mask's regions). The project tool lists the objects' uids."),
               QJsonDocument::fromJson(R"({"type":"object","properties":{
                   "project":{"type":"string","description":"The project: its name, as the workspace tool lists it, or its uid."},
                   "object":{"type":"string","description":"The object's uid, as the project tool lists it."}},
                   "required":["project","object"]})").object(),
               McpTools::Kind::Read, [this, unknown](const QJsonObject& a, const McpTools::Peer&) {
                   const QString asked = a.value("project").toString();
                   const int     i     = projectIndexForAssistant(asked);
                   if (i < 0)
                       return unknown(asked);
                   // The library's own form of the object: the snapshot is the one public writer of it.
                   const QJsonObject project = QJsonDocument::fromJson(QByteArray::fromStdString(
                       Platemaker::Infrastructure::ProjectEditor(m_workspace.projectItems[std::size_t(i)]).snapshot()))
                                                   .object();
                   const QString uid = a.value("object").toString();
                   for (const QJsonValue& v : project.value("stripOverlays").toArray())
                       if (v.toObject().value("uid").toString() == uid)
                           return McpTools::text(compact(v.toObject()));
                   return McpTools::text(QStringLiteral("No object \"%1\" in \"%2\"; the project tool lists them.")
                                             .arg(uid, asked),
                                         true);
               }});

    tools.add({QStringLiteral("script_read"), tr("read the script"),
               QStringLiteral("A project's script (its manuscript: pages, who says what) as Platemaker's XML; "
                              "script_schema gives the schema it follows, script_write replaces it."),
               projectArgument(), McpTools::Kind::Read,
               [this, unknown](const QJsonObject& a, const McpTools::Peer&) {
                   const QString asked = a.value("project").toString();
                   const int     i     = projectIndexForAssistant(asked);
                   if (i < 0)
                       return unknown(asked);
                   const QString uid = QString::fromStdString(m_workspace.projectItems[std::size_t(i)].uid);
                   return McpTools::text(QString::fromUtf8(Script::write(m_scripts.document(uid))));
               }});

    tools.add({QStringLiteral("script_write"), tr("wrote the script"),
               QStringLiteral("Replaces a project's script with the XML given, in script_schema's form: what "
                              "script_read gives, changed. One step the author can undo. A text you add has no id: an "
                              "id binds a text to a balloon's words, and only Platemaker writes it. Lines the format "
                              "does not have are left out and named in the answer; XML that is no script changes "
                              "nothing."),
               QJsonDocument::fromJson(R"({"type":"object","properties":{
                   "project":{"type":"string","description":"The project: its name, as the workspace tool lists it, or its uid."},
                   "script":{"type":"string","description":"The whole script, as XML."}},
                   "required":["project","script"]})").object(),
               McpTools::Kind::Write, [this, unknown](const QJsonObject& a, const McpTools::Peer&) {
                   const QString asked = a.value("project").toString();
                   const int     i     = projectIndexForAssistant(asked);
                   if (i < 0)
                       return unknown(asked);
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

                   QList<std::pair<int, int>> changed;   // added, changed or moved: lit up (C29)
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
                       showScriptChange(i, changed, m_assistantControl->sessionColour(), markMs());

                   QString answer = QStringLiteral("The script was written: %1 text(s) added or changed, %2 removed.")
                                        .arg(changed.size())
                                        .arg(removed.size());
                   if (!removed.isEmpty())
                       answer += QStringLiteral("\nRemoved:\n") + removed.join(QLatin1Char('\n'));
                   if (const QStringList problems = scriptProblems(reading.problems); !problems.isEmpty())
                       answer += QStringLiteral("\nSome lines may not say what was meant:\n")
                               + problems.join(QLatin1Char('\n'));
                   return McpTools::text(answer);
               }});

    tools.add({QStringLiteral("view"), tr("looked where the author is"),
               QStringLiteral("Where the author is: the open chapters, the one in front and its page in front (pages, "
                              "workflow, strip or script), and the objects selected on its strip. Ask it when the "
                              "author says \"this balloon\" or \"this page\"."),
               noArguments(), McpTools::Kind::Read, [this](const QJsonObject&, const McpTools::Peer&) {
                   if (m_workspacePath.isEmpty())
                       return McpTools::text(QStringLiteral("No workspace is open."));
                   QJsonArray open;
                   for (int p = 0; p < int(m_workspace.projectItems.size()); ++p)
                       if (isProjectOpen(p))
                           open.append(QString::fromStdString(m_workspace.projectItems[std::size_t(p)].name));
                   QJsonObject where{{"open", open}};
                   const int     i  = currentProjectIndex();
                   const Project* pw = projectWidget(i);
                   if (i < 0 || !pw || !pw->isVisible()) {   // its tab behind another: the Workspace's
                       where.insert("front", QStringLiteral("workspace"));
                       return McpTools::text(compact(where));
                   }
                   where.insert("front", QString::fromStdString(m_workspace.projectItems[std::size_t(i)].name));
                   where.insert("view", frontViewName(i));
                   const QDockWidget* dock = dockForStripEditor(i);
                   if (const auto* strip = dock ? qobject_cast<StripEdit::Editor*>(dock->widget()) : nullptr)
                       where.insert("selected", QJsonArray::fromStringList(strip->pickedObjects()));
                   return McpTools::text(compact(where));
               }});

    tools.add({QStringLiteral("show"), tr("showed a view"),
               QStringLiteral("Brings a chapter's page to the front for the author: pages, workflow, strip or script. "
                              "Objects named by uid are shown on the strip, scrolled to, lit up and framed in your "
                              "colour; the author's selection is left as it is. The frame stays until the author "
                              "clicks or types (until_click), so one call is enough to point at something: use it "
                              "whenever you talk about particular objects. Only while you are in control."),
               QJsonDocument::fromJson(R"({"type":"object","properties":{
                   "project":{"type":"string","description":"The project: its name, as the workspace tool lists it, or its uid."},
                   "view":{"type":"string","enum":["pages","workflow","strip","script"],"description":"The page to show; the strip when objects are given, else pages."},
                   "objects":{"type":"array","items":{"type":"string"},"description":"Optional: uids of objects to show on the strip, as the project tool lists them."},
                   "until_click":{"type":"boolean","description":"Keep their frame until the author clicks or types (default true); false: for the time the author set in Preferences."}},
                   "required":["project"]})").object(),
               McpTools::Kind::Write,   // not Control: only in a session, as every change of the author's screen (C8)
               [this, unknown](const QJsonObject& a, const McpTools::Peer&) {
                   const QString asked = a.value("project").toString();
                   const int     i     = projectIndexForAssistant(asked);
                   if (i < 0)
                       return unknown(asked);
                   const QColor colour = m_assistantControl->sessionColour();
                   QStringList  uids;
                   for (const QJsonValue& v : a.value("objects").toArray())
                       uids << v.toString();
                   QStringList missing = uids;
                   for (const auto& o : m_workspace.projectItems[std::size_t(i)].getStripOverlays())
                       missing.removeAll(QString::fromStdString(o.uid));
                   if (!missing.isEmpty())
                       return McpTools::text(QStringLiteral("No object %1 in this project; the project tool lists them.")
                                                 .arg(missing.join(QStringLiteral(", "))),
                                             true);

                   const QString view = a.value("view").toString(uids.isEmpty() ? QStringLiteral("pages")
                                                                                : QStringLiteral("strip"));
                   const int frame = a.value("until_click").toBool(true) ? Flash::k_untilInput : markMs();
                   if (view == QLatin1String("strip"))
                       showStripChange(i, uids, colour, frame);
                   else if (view == QLatin1String("script"))
                       showScriptChange(i, {}, colour, markMs());
                   else if (view == QLatin1String("pages") || view == QLatin1String("workflow")) {
                       openProjectDock(i);
                       const QList<QWidget*> own = projectWidget(i)->ownPages();   // Pages, Workflow
                       projectWidget(i)->showOwnPage(own.value(view == QLatin1String("pages") ? 0 : 1)->objectName());
                   } else
                       return McpTools::text(QStringLiteral("No view \"%1\": pages, workflow, strip or script.").arg(view),
                                             true);
                   return McpTools::text(QStringLiteral("Shown: %1, %2.")
                                             .arg(QString::fromStdString(m_workspace.projectItems[std::size_t(i)].name), view));
               }});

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

    tools.add({QStringLiteral("strip_from_script"), tr("gave the script to the strip"),
               QStringLiteral("Letters the strip from the script, as Sync strip's All \u2190 does: every balloon's "
                              "words become what the script says, and each text of a page bound to the strip that "
                              "has no balloon gets one, fitted to it and placed clear of the others. The script "
                              "stands beside the strip, and what changed lights up. One step the author can undo."),
               projectArgument(), McpTools::Kind::Write, [this, unknown, besideStrip](const QJsonObject& a, const McpTools::Peer&) {
                   const QString asked = a.value("project").toString();
                   const int     i     = projectIndexForAssistant(asked);
                   if (i < 0)
                       return unknown(asked);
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
                   showStripChange(i, changed, m_assistantControl->sessionColour(), markMs());
                   return McpTools::text(QStringLiteral("%1 text(s) given to the strip; objects made or changed: %2.")
                                             .arg(texts)
                                             .arg(changed.isEmpty() ? QStringLiteral("none (the workspace may need "
                                                                                     "saving first)")
                                                                    : changed.join(QStringLiteral(", "))));
               }});

    tools.add({QStringLiteral("script_from_strip"), tr("took the strip into the script"),
               QStringLiteral("Brings the script up to the strip, as Sync strip's All \u2192 does: every text takes "
                              "what its balloon says, and words on the strip the script lacks are added on their "
                              "page. The script stands beside the strip, and what changed lights up. One step the "
                              "author can undo."),
               projectArgument(), McpTools::Kind::Write, [this, unknown, besideStrip](const QJsonObject& a, const McpTools::Peer&) {
                   const QString asked = a.value("project").toString();
                   const int     i     = projectIndexForAssistant(asked);
                   if (i < 0)
                       return unknown(asked);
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
                   showScriptChange(i, changed, m_assistantControl->sessionColour(), markMs());
                   return McpTools::text(QStringLiteral("%1 text(s) taken into the script.").arg(texts));
               }});

    // ---- The strip's objects -------------------------------------------------------------------------------------
    // Every edit goes through the project's own doors (createOverlay(), applyOverlays(), deleteOverlays()), one undo
    // step each, as a hand edit; what changed lights up on the strip.

    // Why nothing may be written now; empty when it may. Asked first: the doors would raise a dialog instead, which
    // the author cannot answer while the session's lock holds.
    const auto unwritable = [this]() -> QString {
        if (m_workspacePath.isEmpty())
            return QStringLiteral("Save the workspace first: objects are stored in a folder beside its file.");
        if (m_lock && !m_lock->stillOurs())
            return QStringLiteral("The workspace folder was taken over on another computer: nothing can be written.");
        return {};
    };
    // The project's widget, the door to its objects, opened if it is not.
    const auto projectDoor = [this](int i) {
        if (!projectWidget(i))
            openProjectDock(i);
        return projectWidget(i);
    };
    // Project @p i's page named by its uid or its file name; empty when none is.
    const auto pageOf = [this](int i, const QString& asked) -> QString {
        for (const auto& f : m_workspace.projectItems[std::size_t(i)].getInputImages())
            if (QString::fromStdString(f.uid) == asked
                || QFileInfo(QString::fromStdString(f.filePath)).fileName() == asked)
                return QString::fromStdString(f.uid);
        return {};
    };
    // The uids of @p asked that project @p i does not have.
    const auto missingIn = [this](int i, QStringList asked) {
        for (const auto& o : m_workspace.projectItems[std::size_t(i)].getStripOverlays())
            asked.removeAll(QString::fromStdString(o.uid));
        return asked;
    };
    const auto uidsOf = [](const QJsonValue& v) {
        QStringList uids;
        for (const QJsonValue& u : v.toArray())
            uids << u.toString();
        return uids;
    };
    // Changes project @p i's objects as @p change says, on copies, then applies them as one step named @p undoText
    // and lights up @p shown.
    const auto edit = [this, projectDoor](int i, const QString& undoText,
                                          const std::function<void(std::vector<Platemaker::Models::StripOverlay>&,
                                                                   Composition::Map&)>& change,
                                          const QStringList& shown) {
        const auto& item         = m_workspace.projectItems[std::size_t(i)];
        auto        overlays     = item.getStripOverlays();
        auto        compositions = m_overlayCompositions.compositions(QString::fromStdString(item.uid));
        change(overlays, compositions);
        projectDoor(i)->applyOverlays(overlays, compositions, item.getOverlayGroups(), undoText);
        showStripChange(i, shown, m_assistantControl->sessionColour(), markMs());
    };
    const QString objectsHint = QStringLiteral("; the project tool lists them.");

    tools.add({QStringLiteral("balloon_add"), tr("added a balloon"),
               QStringLiteral("Adds a balloon saying the text on a page, as the Balloon tool makes it: fitted to its "
                              "words and placed clear of what the page has. level: how far down the page, 0 its top "
                              "to 1 its bottom. preset: a preset's name (the presets tool lists them) for its look. "
                              "Move it after with object_move if it must stand elsewhere."),
               QJsonDocument::fromJson(R"({"type":"object","properties":{
                   "project":{"type":"string","description":"The project: its name or uid."},
                   "page":{"type":"string","description":"The page: its uid or its file name, as the project tool lists it."},
                   "text":{"type":"string","description":"What the balloon says; lines separated by a newline."},
                   "level":{"type":"number","description":"How far down the page, 0 (top, the default) to 1 (bottom)."},
                   "preset":{"type":"string","description":"Optional: the name of a preset to give it."}},
                   "required":["project","page","text"]})").object(),
               McpTools::Kind::Write,
               [this, unknown, unwritable, projectDoor, pageOf, objectsHint](const QJsonObject& a, const McpTools::Peer&) {
                   const QString asked = a.value("project").toString();
                   const int     i     = projectIndexForAssistant(asked);
                   if (i < 0)
                       return unknown(asked);
                   if (const QString why = unwritable(); !why.isEmpty())
                       return McpTools::text(why, true);
                   const QString page = pageOf(i, a.value("page").toString());
                   if (page.isEmpty())
                       return McpTools::text(QStringLiteral("No page \"%1\"%2").arg(a.value("page").toString(), objectsHint), true);
                   std::optional<StripEdit::BubblePreset> preset;
                   if (const QString name = a.value("preset").toString(); !name.isEmpty()) {
                       for (const StripEdit::BubblePreset& p : m_presets->presets())
                           if (p.name.compare(name, Qt::CaseInsensitive) == 0)
                               preset = p;
                       if (!preset)
                           return McpTools::text(QStringLiteral("No preset \"%1\"; the presets tool lists them.").arg(name), true);
                   }
                   openStripEditorDock(i);   // the balloon is made and placed as the strip shows the page
                   const QDockWidget* dock  = dockForStripEditor(i);
                   const auto*        strip = dock ? qobject_cast<StripEdit::Editor*>(dock->widget()) : nullptr;
                   const auto balloon = strip ? strip->balloonSaying(a.value("text").toString(), page,
                                                                     std::clamp(a.value("level").toDouble(0.0), 0.0, 1.0))
                                              : std::nullopt;
                   if (!balloon)
                       return McpTools::text(QStringLiteral("That page is not on the strip yet (render the project first?)."), true);
                   const Composition made = preset ? StripEdit::PresetStore::applied(*preset, balloon->composition, false)
                                                   : balloon->composition;
                   QSet<std::string> before;
                   for (const auto& o : m_workspace.projectItems[std::size_t(i)].getStripOverlays())
                       before.insert(o.uid);
                   projectDoor(i)->createOverlay(made, balloon->at.xFrac, balloon->at.yFrac, balloon->at.wFrac,
                                                 balloon->at.anchor);
                   QString added;
                   for (const auto& o : m_workspace.projectItems[std::size_t(i)].getStripOverlays())
                       if (!before.contains(o.uid))
                           added = QString::fromStdString(o.uid);
                   if (added.isEmpty())
                       return McpTools::text(QStringLiteral("The balloon could not be written."), true);
                   showStripChange(i, {added}, m_assistantControl->sessionColour(), markMs());
                   return McpTools::text(QStringLiteral("Added %1.").arg(added));
               }});

    tools.add({QStringLiteral("object_move"), tr("moved objects"),
               QStringLiteral("Moves objects: x and y set where an object's top-left stands, dx and dy move it by so "
                              "much; all in fractions of the strip's width, measured from its page's top-left, as the "
                              "project tool gives them. page moves it onto another page, at the same place there."),
               QJsonDocument::fromJson(R"({"type":"object","properties":{
                   "project":{"type":"string","description":"The project: its name or uid."},
                   "objects":{"type":"array","items":{"type":"string"},"description":"The objects' uids."},
                   "x":{"type":"number"},"y":{"type":"number"},"dx":{"type":"number"},"dy":{"type":"number"},
                   "page":{"type":"string","description":"Optional: the page to move them onto, its uid or file name."}},
                   "required":["project","objects"]})").object(),
               McpTools::Kind::Write,
               [this, unknown, unwritable, pageOf, missingIn, uidsOf, edit, objectsHint](const QJsonObject& a, const McpTools::Peer&) {
                   const QString asked = a.value("project").toString();
                   const int     i     = projectIndexForAssistant(asked);
                   if (i < 0)
                       return unknown(asked);
                   if (const QString why = unwritable(); !why.isEmpty())
                       return McpTools::text(why, true);
                   const QStringList uids = uidsOf(a.value("objects"));
                   if (const QStringList missing = missingIn(i, uids); !missing.isEmpty() || uids.isEmpty())
                       return McpTools::text(QStringLiteral("No object %1%2").arg(missing.join(QStringLiteral(", ")), objectsHint), true);
                   QString page;
                   if (a.contains("page") && (page = pageOf(i, a.value("page").toString())).isEmpty())
                       return McpTools::text(QStringLiteral("No page \"%1\".").arg(a.value("page").toString()), true);
                   edit(i, tr("Move objects"), [&](auto& overlays, auto&) {
                       for (auto& o : overlays) {
                           if (!uids.contains(QString::fromStdString(o.uid)))
                               continue;
                           if (!page.isEmpty())
                               o.anchorInputUid = page.toStdString();
                           o.xFrac = a.value("x").toDouble(o.xFrac) + a.value("dx").toDouble(0.0);
                           o.yFrac = a.value("y").toDouble(o.yFrac) + a.value("dy").toDouble(0.0);
                       }
                   }, uids);
                   return McpTools::text(QStringLiteral("Moved %1.").arg(uids.join(QStringLiteral(", "))));
               }});

    tools.add({QStringLiteral("text_set"), tr("changed a text"),
               QStringLiteral("Gives an object's words a new text, their lettering kept where its characters are. "
                              "words: which of the object's texts, counted from 0 as the project tool lists them."),
               QJsonDocument::fromJson(R"({"type":"object","properties":{
                   "project":{"type":"string","description":"The project: its name or uid."},
                   "object":{"type":"string","description":"The object's uid."},
                   "text":{"type":"string","description":"The new text; lines separated by a newline."},
                   "words":{"type":"integer","description":"Which of its texts, from 0 (the default)."}},
                   "required":["project","object","text"]})").object(),
               McpTools::Kind::Write,
               [this, unknown, unwritable, edit, objectsHint](const QJsonObject& a, const McpTools::Peer&) {
                   const QString asked = a.value("project").toString();
                   const int     i     = projectIndexForAssistant(asked);
                   if (i < 0)
                       return unknown(asked);
                   if (const QString why = unwritable(); !why.isEmpty())
                       return McpTools::text(why, true);
                   const QString uid   = a.value("object").toString();
                   const int     which = a.value("words").toInt(0);
                   const Composition c = m_overlayCompositions.compositions(
                       QString::fromStdString(m_workspace.projectItems[std::size_t(i)].uid)).value(uid);
                   if (which < 0 || which >= c.words.size())
                       return McpTools::text(QStringLiteral("Object %1 has no text %2 (it has %3)%4")
                                                 .arg(uid).arg(which).arg(c.words.size()).arg(objectsHint), true);
                   edit(i, tr("Change a text"), [&](auto&, Composition::Map& compositions) {
                       Script::retext(compositions[uid].words[which].text, a.value("text").toString());
                   }, {uid});
                   return McpTools::text(QStringLiteral("Changed the text of %1.").arg(uid));
               }});

    tools.add({QStringLiteral("object_delete"), tr("deleted objects"),
               QStringLiteral("Deletes objects from the strip. One step the author can undo."),
               QJsonDocument::fromJson(R"({"type":"object","properties":{
                   "project":{"type":"string","description":"The project: its name or uid."},
                   "objects":{"type":"array","items":{"type":"string"},"description":"The objects' uids."}},
                   "required":["project","objects"]})").object(),
               McpTools::Kind::Write,
               [this, unknown, unwritable, projectDoor, missingIn, uidsOf, objectsHint](const QJsonObject& a, const McpTools::Peer&) {
                   const QString asked = a.value("project").toString();
                   const int     i     = projectIndexForAssistant(asked);
                   if (i < 0)
                       return unknown(asked);
                   if (const QString why = unwritable(); !why.isEmpty())
                       return McpTools::text(why, true);
                   const QStringList uids = uidsOf(a.value("objects"));
                   if (const QStringList missing = missingIn(i, uids); !missing.isEmpty() || uids.isEmpty())
                       return McpTools::text(QStringLiteral("No object %1%2").arg(missing.join(QStringLiteral(", ")), objectsHint), true);
                   openStripEditorDock(i);   // the author sees where they were
                   projectDoor(i)->deleteOverlays(uids, tr("Delete objects"));
                   return McpTools::text(QStringLiteral("Deleted %1.").arg(uids.join(QStringLiteral(", "))));
               }});

    tools.add({QStringLiteral("object_order"), tr("reordered an object"),
               QStringLiteral("Changes where an object is drawn among the others: front (over all), back (under all), "
                              "up or down (past the next one)."),
               QJsonDocument::fromJson(R"({"type":"object","properties":{
                   "project":{"type":"string","description":"The project: its name or uid."},
                   "object":{"type":"string","description":"The object's uid."},
                   "to":{"type":"string","enum":["front","back","up","down"]}},
                   "required":["project","object","to"]})").object(),
               McpTools::Kind::Write,
               [this, unknown, unwritable, missingIn, edit, objectsHint](const QJsonObject& a, const McpTools::Peer&) {
                   const QString asked = a.value("project").toString();
                   const int     i     = projectIndexForAssistant(asked);
                   if (i < 0)
                       return unknown(asked);
                   if (const QString why = unwritable(); !why.isEmpty())
                       return McpTools::text(why, true);
                   const QString uid = a.value("object").toString();
                   if (!missingIn(i, {uid}).isEmpty())
                       return McpTools::text(QStringLiteral("No object %1%2").arg(uid, objectsHint), true);
                   const QString to = a.value("to").toString();
                   if (!QStringList{"front", "back", "up", "down"}.contains(to))
                       return McpTools::text(QStringLiteral("to: front, back, up or down."), true);
                   edit(i, tr("Reorder an object"), [&](auto& overlays, auto&) {
                       // Drawn in their order: the last is over all.
                       const auto at = std::find_if(overlays.begin(), overlays.end(),
                                                    [&](const auto& o) { return QString::fromStdString(o.uid) == uid; });
                       const auto moved = *at;
                       const std::ptrdiff_t from = at - overlays.begin();
                       overlays.erase(at);
                       const std::ptrdiff_t last = std::ptrdiff_t(overlays.size());
                       const std::ptrdiff_t place = to == QLatin1String("front") ? last
                                                  : to == QLatin1String("back")  ? 0
                                                  : to == QLatin1String("up")    ? std::min(from + 1, last)
                                                                                  : std::max<std::ptrdiff_t>(from - 1, 0);
                       overlays.insert(overlays.begin() + place, moved);
                   }, {uid});
                   return McpTools::text(QStringLiteral("Moved %1 %2.").arg(uid, to));
               }});

    tools.add({QStringLiteral("object_write"), tr("wrote an object"),
               QStringLiteral("Writes an object whole, in the form the object tool reads: change what object gave and "
                              "write it back (a tail's angle, a body's shape, a style). Placement keys left out keep "
                              "their value. Without a uid it is a new object, and content is needed. For the everyday, "
                              "balloon_add, object_move and text_set are simpler."),
               QJsonDocument::fromJson(R"({"type":"object","properties":{
                   "project":{"type":"string","description":"The project: its name or uid."},
                   "object":{"type":"object","description":"The object as the object tool gives it: uid, anchorInputUid, xFrac, yFrac, wFrac, enabled, content."}},
                   "required":["project","object"]})").object(),
               McpTools::Kind::Write,
               [this, unknown, unwritable, projectDoor, missingIn, edit, objectsHint](const QJsonObject& a, const McpTools::Peer&) {
                   const QString asked = a.value("project").toString();
                   const int     i     = projectIndexForAssistant(asked);
                   if (i < 0)
                       return unknown(asked);
                   if (const QString why = unwritable(); !why.isEmpty())
                       return McpTools::text(why, true);
                   const QJsonObject o   = a.value("object").toObject();
                   const QString     uid = o.value("uid").toString();
                   const auto place = [&o](Platemaker::Models::StripOverlay& s) {   // what the object gives, else kept
                       s.anchorInputUid = o.value("anchorInputUid").toString(QString::fromStdString(s.anchorInputUid)).toStdString();
                       s.xFrac   = o.value("xFrac").toDouble(s.xFrac);
                       s.yFrac   = o.value("yFrac").toDouble(s.yFrac);
                       s.wFrac   = o.value("wFrac").toDouble(s.wFrac);
                       s.enabled = o.value("enabled").toBool(s.enabled);
                   };
                   const bool hasContent = o.value("content").isObject();
                   if (uid.isEmpty()) {
                       if (!hasContent)
                           return McpTools::text(QStringLiteral("A new object needs its content."), true);
                       const auto& item = m_workspace.projectItems[std::size_t(i)];
                       auto        overlays = item.getStripOverlays();
                       Platemaker::Models::StripOverlay made;   // no uid: made from the composition given with it
                       place(made);
                       overlays.push_back(made);
                       QSet<std::string> before;
                       for (const auto& s : item.getStripOverlays())
                           before.insert(s.uid);
                       openStripEditorDock(i);
                       projectDoor(i)->applyOverlays(overlays, m_overlayCompositions.compositions(QString::fromStdString(item.uid)),
                                                     item.getOverlayGroups(), tr("Add an object"),
                                                     {compositionFromJson(o.value("content").toObject())});
                       QString added;
                       for (const auto& s : m_workspace.projectItems[std::size_t(i)].getStripOverlays())
                           if (!before.contains(s.uid))
                               added = QString::fromStdString(s.uid);
                       if (added.isEmpty())
                           return McpTools::text(QStringLiteral("The object could not be written."), true);
                       showStripChange(i, {added}, m_assistantControl->sessionColour(), markMs());
                       return McpTools::text(QStringLiteral("Added %1.").arg(added));
                   }
                   if (!missingIn(i, {uid}).isEmpty())
                       return McpTools::text(QStringLiteral("No object %1%2").arg(uid, objectsHint), true);
                   edit(i, tr("Change an object"), [&](auto& overlays, Composition::Map& compositions) {
                       for (auto& s : overlays)
                           if (QString::fromStdString(s.uid) == uid)
                               place(s);
                       if (hasContent)
                           compositions[uid] = compositionFromJson(o.value("content").toObject());
                   }, {uid});
                   return McpTools::text(QStringLiteral("Wrote %1.").arg(uid));
               }});

    tools.add({QStringLiteral("script_schema"), tr("read the script's schema"),
               QStringLiteral("The XML Schema (XSD) a script follows: what script_read gives, and what a script must "
                              "be to be written."),
               noArguments(), McpTools::Kind::Read, [](const QJsonObject&, const McpTools::Peer&) {
                   QFile xsd(QStringLiteral(":/script/script.xsd"));
                   return xsd.open(QIODevice::ReadOnly) ? McpTools::text(QString::fromUtf8(xsd.readAll()))
                                                        : McpTools::text(QStringLiteral("The schema is missing."), true);
               }});
}
