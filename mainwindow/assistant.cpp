// MainWindow — what an AI assistant may call: the tools on m_assistant that reach this window's state. The
// protocol, the socket and the control session live in mcp/; these are the application's side of it.

#include "importdiff.hpp"
#include "mainwindow.hpp"
#include "mcpcontrol.hpp"
#include "mcpserver.hpp"
#include "project.hpp"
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

    tools.add({QStringLiteral("script_schema"), tr("read the script's schema"),
               QStringLiteral("The XML Schema (XSD) a script follows: what script_read gives, and what a script must "
                              "be to be written."),
               noArguments(), McpTools::Kind::Read, [](const QJsonObject&, const McpTools::Peer&) {
                   QFile xsd(QStringLiteral(":/script/script.xsd"));
                   return xsd.open(QIODevice::ReadOnly) ? McpTools::text(QString::fromUtf8(xsd.readAll()))
                                                        : McpTools::text(QStringLiteral("The schema is missing."), true);
               }});
}
