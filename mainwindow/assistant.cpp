// MainWindow — the work of the tools an AI assistant may call, which mcp/tools.json declares: here what the groups
// share, the reading tools and showing the author something; the script's in assistant_script.cpp, the strip's
// objects' in assistant_objects.cpp. The protocol, the socket and the control session live in mcp/.

#include "assistant.hpp"
#include "editor.hpp"
#include "flash.hpp"
#include "geometry.hpp"
#include "mainwindow.hpp"
#include "mcpcontrol.hpp"
#include "mcpserver.hpp"
#include "project.hpp"
#include "workspacelock.hpp"

#include <algorithm>
#include <utility>

#include <platemaker/infrastructure/project_editor/project_editor.hpp>

#include <QApplication>
#include <QDir>
#include <QImage>
#include <QPainter>
#include <QBuffer>
#include <QDockWidget>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>

using Assistant::compact;

namespace {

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
//! page_picture: its longer side, in pixels (a model scales a larger picture down anyway), and its grid: tenths, in a
//! colour no page is drawn in, labelled at the top and the left.
constexpr int    k_pagePictureSide = 1200;
constexpr int    k_pageGridSteps   = 10;
constexpr int    k_pageGridLabel   = 14;
const QColor     k_pageGridColour{0xd0, 0x20, 0xd0};

//! One object of the project tool: its place in fractions of @p page (its page's area, assistantPageAreas()), the
//! drawing's top-left, width and height; with no page, in the strip's own fractions as stored.
QJsonObject outlineOf(const Platemaker::Models::StripOverlay& o, const Composition* c, const QRectF* page)
{
    const QRectF in = page ? *page : QRectF(0.0, 0.0, 1.0, 1.0);
    QJsonObject  j{{"uid", QString::fromStdString(o.uid)}, {"kind", kindOf(o, c)},
                  {"x", (o.xFrac - in.left()) / in.width()}, {"y", (o.yFrac - in.top()) / in.height()},
                  {"w", o.wFrac / in.width()}};
    if (c) {
        const QRectF drawn = Geometry::bounds(*c);
        if (drawn.width() > 0.0 && o.wFrac > 0.0)
            j.insert("h", drawn.height() / drawn.width() * o.wFrac / in.height());
    }
    if (!o.enabled)
        j.insert("enabled", false);
    if (!o.groupUid.empty())
        j.insert("group", QString::fromStdString(o.groupUid));
    if (c && !c->preset.isEmpty())
        j.insert("preset", c->preset.name);
    if (c && c->balloon) {
        const auto tails = std::ranges::count_if(c->balloon->tails, [](const BalloonTail& t) { return !t.isBridge(); });
        if (tails > 0)
            j.insert("tails", int(tails));
    }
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

QJsonObject MainWindow::assistantUnknown(const QString& asked) const
{
    QStringList names;
    for (const auto& p : m_workspace.projectItems)
        names << QString::fromStdString(p.name);
    return McpTools::text(names.isEmpty() ? QStringLiteral("No project is open.")
                                          : QStringLiteral("No project \"%1\". The projects: %2.")
                                                .arg(asked, names.join(QStringLiteral(", "))),
                          true);
}

QString MainWindow::assistantUnwritable() const
{
    if (m_workspacePath.isEmpty())
        return QStringLiteral("Save the workspace first: objects are stored in a folder beside its file.");
    if (m_lock && !m_lock->stillOurs())
        return QStringLiteral("The workspace folder was taken over on another computer: nothing can be written.");
    return {};
}

Project* MainWindow::assistantDoor(int projectIndex)
{
    if (!projectWidget(projectIndex))
        openProjectDock(projectIndex);
    return projectWidget(projectIndex);
}

QString MainWindow::assistantPage(int projectIndex, const QString& asked) const
{
    for (const auto& f : m_workspace.projectItems[std::size_t(projectIndex)].getInputImages())
        if (QString::fromStdString(f.uid) == asked || QFileInfo(QString::fromStdString(f.filePath)).fileName() == asked)
            return QString::fromStdString(f.uid);
    return {};
}

QHash<QString, QRectF> MainWindow::assistantPageAreas(int projectIndex) const
{
    const auto& project = m_workspace.projectItems[std::size_t(projectIndex)];
    std::vector<Platemaker::Core::PagePreviewGeometry> pages;
    try {
        pages = Platemaker::Core::ProcessingPipeline::layoutPagesFromHeaders(
            project.inputsInOrder(), resolveOutputProfileFor(project), m_workspace.canvasProfiles(),
            project.canvasProfileIds());
    } catch (const std::exception&) {
        return {};
    }
    // As the strip stacks them (StripLayout::build()): from its left edge, it as wide as its widest page.
    int width = 0;
    for (const auto& g : pages)
        if (g.readable)
            width = std::max(width, g.width);
    QHash<QString, QRectF> out;
    for (const auto& g : pages)
        if (g.readable && g.width > 0 && g.height > 0 && width > 0)
            out.insert(QString::fromStdString(g.inputUid), QRectF(0.0, 0.0, double(g.width) / width,
                                                                  double(g.height) / width));
    return out;
}

QImage MainWindow::assistantPagePicture(int projectIndex, const QString& uid, int width) const
{
    using Platemaker::Core::ProcessingPipeline;
    const auto& project = m_workspace.projectItems[std::size_t(projectIndex)];
    auto        inputs  = project.inputsInOrder();
    std::erase_if(inputs, [&](const auto& input) { return input.uid != uid.toStdString(); });
    if (inputs.empty() || width < 1)
        return {};
    Platemaker::Models::OutputProfile wide;
    wide.targetWidth = width;
    try {
        const auto page = ProcessingPipeline::layoutPagesFromHeaders(inputs, wide, m_workspace.canvasProfiles(), project.canvasProfileIds()).front();
        if (!page.readable)
            return {};
        QImage picture(page.width, page.height, QImage::Format_RGBA8888);
        ProcessingPipeline::decodePageToRgba(inputs.front(), wide, m_workspace.canvasProfiles(), project.canvasProfileIds(), picture.bits(), page.width, page.height);
        return picture;
    } catch (const std::exception&) {
        return {};
    }
}

QStringList MainWindow::assistantMissing(int projectIndex, QStringList uids) const
{
    for (const auto& o : m_workspace.projectItems[std::size_t(projectIndex)].getStripOverlays())
        uids.removeAll(QString::fromStdString(o.uid));
    return uids;
}

void MainWindow::assistantEdit(int projectIndex, const QString& undoText, const ObjectsChange& change,
                               const QStringList& shown)
{
    const auto& item         = m_workspace.projectItems[std::size_t(projectIndex)];
    auto        overlays     = item.getStripOverlays();
    auto        compositions = m_overlayCompositions.compositions(QString::fromStdString(item.uid));
    const auto  before       = compositions;
    change(overlays, compositions);
    // An overlay's placement is its drawing's top-left and width, and a changed drawing (a tail, a heavier line) grows
    // or shrinks from where it is: placed again by as much, so the balloon stays where it was, as a hand edit's
    // ObjectController::writePlacement() does. wFrac 0 is "its own size", which no assistant edit makes.
    for (auto& o : overlays) {
        const QString uid = QString::fromStdString(o.uid);
        const auto    was = before.constFind(uid);
        const auto    now = compositions.constFind(uid);
        if (was == before.cend() || now == compositions.cend() || *was == *now || o.wFrac <= 0.0)
            continue;
        const QRectF b0 = Geometry::bounds(*was);
        const QRectF b1 = Geometry::bounds(*now);
        if (b0.width() <= 0.0)
            continue;
        const double perPixel = o.wFrac / b0.width();   // strip-width fraction per pixel of the drawing
        o.xFrac += (b1.left() - b0.left()) * perPixel;
        o.yFrac += (b1.top() - b0.top()) * perPixel;
        o.wFrac = b1.width() * perPixel;
    }
    assistantDoor(projectIndex)->applyOverlays(overlays, compositions, item.getOverlayGroups(), undoText);
    showStripChange(projectIndex, shown, m_assistantControl->sessionColour(), McpSettings::load().markMs());
}

void MainWindow::registerAssistantTools()
{
    McpTools& tools = m_assistant->tools();
    tools.setProblems([this] { return std::exchange(m_filesUnwritten, {}); });

    tools.bind(QStringLiteral("workspace"), [this](const QJsonObject&, const McpTools::Peer&) {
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
    });

    // Outside a session: opening closes the workspace a session's step would be undone in. No dialog waits on anyone:
    // what the opening would ask the author (a folder held elsewhere, several workspaces in one) is refused, with why.
    tools.bind(QStringLiteral("workspace_open"), [this](const QJsonObject& a, const McpTools::Peer&) {
        if (m_assistantControl->inSession())
            return McpTools::text(QStringLiteral("Release control first: opening a workspace closes the one your "
                                                 "job would be undone in."), true);
        if (QApplication::activeModalWidget())
            return McpTools::text(QStringLiteral("Platemaker is busy: a dialog is open."), true);
        if (m_rendering)
            return McpTools::text(QStringLiteral("A render is running: open the workspace once it is done."), true);
        const QString path = assistantPath(a.value("path").toString(), false, nullptr);
        if (!QFileInfo(path).isFile())
            return McpTools::text(QStringLiteral("No file %1.").arg(QDir::toNativeSeparators(path)), true);
        if (isWorkspaceModified() && !a.value("discard").toBool(false))
            return McpTools::text(QStringLiteral("The open workspace has unsaved changes: ask the author, then "
                                                 "discard: true drops them."), true);
        QString refused;
        loadWorkspace(path, &refused);
        if (!refused.isEmpty())
            return McpTools::text(refused, true);
        if (QFileInfo(m_workspacePath) != QFileInfo(path))
            return McpTools::text(QStringLiteral("%1 was not opened; the action log says why.")
                                      .arg(QDir::toNativeSeparators(path)), true);
        return McpTools::text(QStringLiteral("Opened %1: %2 project(s); the workspace tool lists them.")
                                  .arg(QDir::toNativeSeparators(m_workspacePath))
                                  .arg(m_workspace.projectItems.size()));
    });

    tools.bind(QStringLiteral("project"), [this](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        const auto& p = m_workspace.projectItems[std::size_t(i)];
        const Composition::Map compositions =
            m_overlayCompositions.compositions(QString::fromStdString(p.uid));

        std::vector<const Platemaker::Models::InputFile*> inputs;
        for (const auto& f : p.getInputImages())
            inputs.push_back(&f);
        std::ranges::sort(inputs, {}, &Platemaker::Models::InputFile::order);

        const QHash<QString, QRectF> areas = assistantPageAreas(i);
        QHash<QString, QJsonArray> onPage;   // page uid → its objects; "" for none of the pages
        for (const auto& o : p.getStripOverlays()) {
            const QString page = QString::fromStdString(o.anchorInputUid);
            const auto    it   = compositions.constFind(QString::fromStdString(o.uid));
            const auto    area = areas.constFind(page);
            onPage[page].append(outlineOf(o, it == compositions.cend() ? nullptr : &*it,
                                          area == areas.cend() ? nullptr : &*area));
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
    });

    tools.bind(QStringLiteral("object"), [this](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        // The library's own form of the object: the snapshot is the one public writer of it.
        const QJsonObject project = QJsonDocument::fromJson(QByteArray::fromStdString(
            Platemaker::Infrastructure::ProjectEditor(m_workspace.projectItems[std::size_t(i)]).snapshot()))
                                        .object();
        const QString uid = a.value("object").toString();
        for (const QJsonValue& v : project.value("stripOverlays").toArray())
            if (QJsonObject o = v.toObject(); o.value("uid").toString() == uid) {
                if (o.contains("content"))
                    o.insert("content", Assistant::withIdsAsText(o.value("content")));
                return McpTools::text(compact(o));
            }
        return McpTools::text(QStringLiteral("No object \"%1\" in \"%2\"; the project tool lists them.")
                                  .arg(uid, asked),
                              true);
    });

    // The page as the strip shows it, over a grid in tenths of its width and height: what tail_set's x and y are in.
    tools.bind(QStringLiteral("page_picture"), [this](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        const QString page = assistantPage(i, a.value("page").toString());
        if (page.isEmpty())
            return McpTools::text(QStringLiteral("No page \"%1\"%2").arg(a.value("page").toString(), Assistant::k_objectsHint), true);
        const QDockWidget* dock  = dockForStripEditor(i);   // reading opens nothing: the author may be working
        const auto*        strip = dock ? qobject_cast<StripEdit::Editor*>(dock->widget()) : nullptr;
        QImage picture = strip ? strip->pagePicture(page, k_pagePictureSide) : QImage();
        if (picture.isNull())
            return McpTools::text(QStringLiteral("That page is not on an open strip: show it (view strip) first."), true);
        QPainter p(&picture);
        QFont    font = p.font();
        font.setPixelSize(k_pageGridLabel);
        p.setFont(font);
        for (int n = 1; n < k_pageGridSteps; ++n) {
            const double f = double(n) / k_pageGridSteps;
            const int    x = qRound(f * picture.width());
            const int    y = qRound(f * picture.height());
            p.setPen(QPen(k_pageGridColour, 1));
            p.drawLine(x, 0, x, picture.height());
            p.drawLine(0, y, picture.width(), y);
            const QString label = QString::number(f, 'f', 1);
            for (const QRect& at : {QRect(x + 2, 2, k_pageGridLabel * 2, k_pageGridLabel + 2),
                                    QRect(2, y + 2, k_pageGridLabel * 2, k_pageGridLabel + 2)}) {
                p.fillRect(at, Qt::white);
                p.setPen(k_pageGridColour);
                p.drawText(at, Qt::AlignCenter, label);
            }
        }
        p.end();
        QByteArray png;
        QBuffer    buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        picture.save(&buffer, "PNG");
        return McpTools::image(png);
    });

    tools.bind(QStringLiteral("view"), [this](const QJsonObject&, const McpTools::Peer&) {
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
    });

    tools.bind(QStringLiteral("show"), [this](const QJsonObject& a, const McpTools::Peer&) {
        // A window of the application's own, not a project's: opened and left open (assistantShowWindow()).
        if (const QString view = a.value("view").toString();
            view == QLatin1String("profiles") || view == QLatin1String("presets") || view == QLatin1String("fonts")) {
            const QString why = assistantShowWindow(view, a.value("item").toString());
            return why.isEmpty() ? McpTools::text(QStringLiteral("Shown: the %1 window.").arg(view))
                                 : McpTools::text(why, true);
        }
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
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
        const int frame = a.value("until_click").toBool(true) ? Flash::k_untilInput : McpSettings::load().markMs();
        if (view == QLatin1String("strip"))
            showStripChange(i, uids, colour, frame);
        else if (view == QLatin1String("script"))
            showScriptChange(i, {}, colour, McpSettings::load().markMs());
        else if (view == QLatin1String("storyboard") || view == QLatin1String("pages") || view == QLatin1String("workflow")) {
            openProjectDock(i);
            projectWidget(i)->showOwnPage(QLatin1StringView(view == QLatin1String("storyboard") ? Project::k_storyboardPage
                                                            : view == QLatin1String("pages") ? Project::k_pagesPage
                                                                                             : Project::k_workflowPage));
        } else
            return McpTools::text(QStringLiteral("No view \"%1\": storyboard, pages, workflow, strip, script, profiles, presets or "
                                                 "fonts.").arg(view),
                                  true);
        return McpTools::text(QStringLiteral("Shown: %1, %2.")
                                  .arg(QString::fromStdString(m_workspace.projectItems[std::size_t(i)].name), view));
    });

    registerAssistantScriptTools();
    registerAssistantObjectTools();
    registerAssistantStyleTools();
    registerAssistantPageTools();
    registerAssistantProfileTools();
    registerAssistantSceneTools();
}
