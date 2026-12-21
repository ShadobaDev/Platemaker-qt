// MainWindow — what an AI assistant may call: the tools on m_assistant that reach this window's state. The
// protocol, the socket and the control session live in mcp/; these are the application's side of it.

#include "mainwindow.hpp"
#include "mcpserver.hpp"
#include "scriptfile.hpp"

#include <algorithm>

#include <platemaker/infrastructure/project_editor/project_editor.hpp>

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
               QStringLiteral("The open workspace: its file, its projects (uid, name, pages, objects on the strip) and "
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
                              "script_schema gives the schema it follows."),
               projectArgument(), McpTools::Kind::Read,
               [this, unknown](const QJsonObject& a, const McpTools::Peer&) {
                   const QString asked = a.value("project").toString();
                   const int     i     = projectIndexForAssistant(asked);
                   if (i < 0)
                       return unknown(asked);
                   const QString uid = QString::fromStdString(m_workspace.projectItems[std::size_t(i)].uid);
                   return McpTools::text(QString::fromUtf8(Script::write(m_scripts.document(uid))));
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
