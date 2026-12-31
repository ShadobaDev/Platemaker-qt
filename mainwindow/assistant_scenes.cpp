// MainWindow — the AI assistant's tools on the 3D scenes and what the storyboard's panels show of them; see assistant.cpp.

#include "assistant.hpp"
#include "mainwindow.hpp"
#include "mcpserver.hpp"
#include "panelpainter.hpp"
#include "programfile.hpp"
#include "scenestore.hpp"
#include "scriptfile.hpp"
#include "storyboard.hpp"

#include <glbsketch/drawing.hpp>

#include <QBuffer>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImage>
#include <QJsonArray>
#include <QJsonObject>
#include <QStandardPaths>

#include <algorithm>
#include <cmath>
#include <exception>
#include <vector>

using Assistant::compact;

namespace {

constexpr int    k_pictureSide = 1500;    //!< storyboard_picture's longer side, in pixels: a model scales a larger one down anyway.
constexpr int    k_mostThings  = 300;     //!< Told of one scene.
constexpr double k_toldMetres  = 1000.0;  //!< Parts of a metre a place is told in.
//! Across a frame and down it: where it is asked what is seen there; fewer in a large scene, as each look goes through all of its triangles and
//! the window waits. ponytail: a function of glbsketch that answers many at once, when a large scene has to be told as finely.
constexpr int    k_mostLooks   = 20, k_leastLooks = 5;
constexpr double k_mostLooked  = 4e7;     //!< Triangles gone through for all looks together.

//! Blender on this computer, or empty. Its Windows installer leaves the PATH alone, a folder for each version.
QString blenderHere()
{
    QString found = QStandardPaths::findExecutable(QStringLiteral("blender"));
#ifdef Q_OS_WIN
    const QDir versions(qEnvironmentVariable("ProgramFiles") + QStringLiteral("/Blender Foundation"));
    for (const QString& version : versions.entryList(QDir::Dirs | QDir::NoDotAndDotDot, QDir::Name | QDir::Reversed))
        if (const QString program = versions.filePath(version + QStringLiteral("/blender.exe")); found.isEmpty() && QFileInfo(program).isFile())
            found = program;
#endif
    return QDir::fromNativeSeparators(found);
}

QJsonArray placeOf(const glbsketch::Vec3& p)
{
    QJsonArray out;
    for (const float v : {p.x, p.y, p.z})
        out.append(std::round(double(v) * k_toldMetres) / k_toldMetres);
    return out;
}

//! @p scene as a script's element, its camera in numbers: as a panel's of a frame @p aspect wide by high sees @p model.
QString elementOf(Script::Scene scene, const glbsketch::Scene& model, double aspect)
{
    Storyboard::setShot(scene, Storyboard::shotOf(scene, model, aspect), model);
    Script::Text panel;
    panel.panel = true;
    panel.scene = scene;
    const QString     written = QString::fromUtf8(Script::write({{}, {{{}, {panel}}}}));
    const qsizetype   from    = written.indexOf(QLatin1StringView("<scene"));
    const qsizetype   panelTo = written.indexOf(QLatin1StringView("</panel>"), from);
    return written.sliced(from, panelTo - from).trimmed();
}

//! What of @p model is in @p panel's frame, the largest first: how much of it, and from where to where; then what is not, and why.
QString seenIn(const Script::Text& panel, const glbsketch::Scene& model)
{
    const int looks = std::clamp(int(std::sqrt(k_mostLooked / double(model.triangleCount()))), k_leastLooks, k_mostLooks);
    struct Place
    {
        std::size_t object = 0;
        int         looks = 0, left = k_mostLooks, top = k_mostLooks, right = 0, bottom = 0;
    };
    const auto            frame = Storyboard::frameOf(panel);
    const QRectF          area  = Storyboard::areaOf(panel);
    const auto            shot  = Storyboard::shotOf(panel.scene, model, area.width() / area.height());
    const auto&           all   = model.objects();
    std::vector<Place>    places(all.size());
    for (std::size_t o = 0; o < all.size(); ++o)
        places[o].object = o;
    for (int down = 0; down < looks; ++down) {
        for (int across = 0; across < looks; ++across) {
            const double x    = ((across + 0.5) / looks * frame.width - area.x()) / area.width();
            const double y    = ((down + 0.5) / looks * frame.height - area.y()) / area.height();
            const auto   seen = glbsketch::seenAt(model, shot, float(area.width() / area.height()), float(x), float(y));
            if (!seen)
                continue;
            Place& p = places[seen->object];
            ++p.looks;
            p.left   = std::min(p.left, across);
            p.right  = std::max(p.right, across + 1);
            p.top    = std::min(p.top, down);
            p.bottom = std::max(p.bottom, down + 1);
        }
    }
    std::stable_sort(places.begin(), places.end(), [](const Place& a, const Place& b) { return a.looks > b.looks; });
    const auto  percent = [](int part, int of) { return qRound(100.0 * part / of); };
    const auto  drawn   = glbsketch::drawnObjects(model, shot);
    QStringList in, out, left;
    for (const Place& p : places) {
        const glbsketch::Object& thing = all[p.object];
        const QString name = QString::fromStdString(thing.version.empty() ? thing.name : thing.name + '@' + thing.version);
        if (p.looks == 0)
            (std::ranges::find(drawn, p.object) != drawn.end() ? out : left).append(name);
        else if (in.size() < k_mostThings)
            in.append(name + QStringLiteral(" %1 %, across %2 to %3, down %4 to %5").arg(percent(p.looks, looks * looks))
                          .arg(percent(p.left, looks)).arg(percent(p.right, looks)).arg(percent(p.top, looks)).arg(percent(p.bottom, looks)));
    }
    const auto listed = [](const QString& what, const QStringList& names) {
        return names.isEmpty() ? QString() : what.arg(names.mid(0, k_mostThings).join(QStringLiteral(", ")));
    };
    return QStringLiteral("\nSeen in the frame, how much of it each thing takes and where, in per cent from its left and top: %1.").arg(in.isEmpty() ? QStringLiteral("nothing") : in.join(QStringLiteral("; ")))
           + listed(QStringLiteral("\nNot seen, outside the frame, behind something or tiny: %1."), out)
           + listed(QStringLiteral("\nLeft out of this panel, hidden, or another version is shown (a version element picks it), or the camera stands in it: %1."), left);
}

//! The scene element @p xml says; why it is none in @p why.
Script::Scene sceneIn(const QString& xml, QString& why)
{
    const Script::Reading reading = Script::read(QByteArray("<script><page><panel>") + xml.toUtf8() + "</panel></page></script>");
    const QList<Storyboard::Placed> panels = Storyboard::layOut(reading.document);
    if (!reading.error.isEmpty())
        why = QStringLiteral("Not a scene element: %1").arg(reading.error);
    else if (panels.size() != 1 || reading.document.pages[panels[0].page].texts[panels[0].text].scene.file().isEmpty())
        why = QStringLiteral("No scene element with a file in it: <scene file=\"kitchen.glb\" start=\"low\"/>.");
    else if (!reading.problems.isEmpty())
        why = QStringLiteral("Something in the scene element is not as script_schema has it: nothing was drawn. "
                             "In it may be <version of=\"door\">open</version> and <hidden>left wall</hidden>.");
    return why.isEmpty() ? reading.document.pages[panels[0].page].texts[panels[0].text].scene : Script::Scene{};
}

} // namespace

QString Assistant::sceneMakers()
{
    const auto told = [](const QString& name, const QString& program) {
        return program.isEmpty() ? QStringLiteral("%1: not found.").arg(name) : QStringLiteral("%1: `%2`.").arg(name, program);
    };
    return told(QStringLiteral("Blender"), blenderHere()) + QLatin1Char(' ')
         + told(QStringLiteral("Sculta"), QDir::fromNativeSeparators(QStandardPaths::findExecutable(QStringLiteral("sculta"))));
}

QString Assistant::sceneGuide()
{
    QFile guide(QStringLiteral(":/mcp/scene-guide.md"));
    return !guide.open(QIODevice::ReadOnly) ? QString()
                                            : QString::fromUtf8(guide.readAll())
                                                  .replace(QStringLiteral("{found}"), sceneMakers())
                                                  .replace(QStringLiteral("{folder}"), programFile(QStringLiteral("assistant")));
}

void MainWindow::registerAssistantSceneTools()
{
    McpTools& tools = m_assistant->tools();

    tools.bind(QStringLiteral("scenes"), [this](const QJsonObject& a, const McpTools::Peer&) {
        const QString folder = scenesFolder();
        if (folder.isEmpty())
            return McpTools::text(QStringLiteral("The workspace is not saved yet: scenes are kept in a folder beside its file."), true);

        if (const QString name = a.value("file").toString(); !name.isEmpty()) {
            const SceneStore::Read read = SceneStore::readFile(Storyboard::scenePath(folder, name), name);
            if (!read.model)
                return McpTools::text(read.problem, true);
            QJsonArray  things;
            const auto& objects = read.model->objects();
            const QStringList characters = Storyboard::marked(*read.model, Storyboard::Mark::Character), lights = Storyboard::marked(*read.model, Storyboard::Mark::Light);
            for (std::size_t o = 0; o < objects.size() && o < k_mostThings; ++o) {
                QJsonObject thing{{"name", QString::fromStdString(objects[o].name)}, {"from", placeOf(objects[o].box.low)}, {"to", placeOf(objects[o].box.high)}};
                if (!objects[o].version.empty())
                    thing.insert("version", QString::fromStdString(objects[o].version));
                if (characters.contains(thing["name"].toString()))
                    thing.insert("character", true);
                if (lights.contains(thing["name"].toString()))
                    thing.insert("light", true);
                things.append(thing);
            }
            QJsonObject out{{"file", name}, {"things", things}};
            if (objects.size() > k_mostThings)
                out.insert("moreThings", int(objects.size() - k_mostThings));
            return McpTools::text(compact(out));
        }

        QHash<QString, QJsonArray> shown;   // by the scene's file: the projects whose panels show it, and which
        for (const auto& item : m_workspace.projectItems) {
            const Script::Document&         script = m_scripts.document(QString::fromStdString(item.uid));
            const QList<Storyboard::Placed> panels = Storyboard::layOut(script);
            QHash<QString, QJsonArray>      here;
            for (qsizetype p = 0; p < panels.size(); ++p)
                if (const QString file = script.pages[panels[p].page].texts[panels[p].text].scene.file(); !file.isEmpty())
                    here[file].append(p + 1);
            for (auto it = here.cbegin(); it != here.cend(); ++it)
                shown[it.key()].append(QJsonObject{{"project", QString::fromStdString(item.name)}, {"panels", *it}});
        }
        QJsonArray files, missing;
        for (const QString& name : SceneStore::filesIn(folder)) {
            QJsonObject file{{"file", name}};
            if (const QJsonArray by = shown.take(name); !by.isEmpty())
                file.insert("shownBy", by);
            files.append(file);
        }
        for (auto it = shown.cbegin(); it != shown.cend(); ++it)
            missing.append(QJsonObject{{"file", it.key()}, {"shownBy", *it}});
        QJsonObject out{{"folder", folder}, {"scenes", files}};
        if (!missing.isEmpty())
            out.insert("notThere", missing);
        return McpTools::text(compact(out));
    });

    tools.bind(QStringLiteral("scene_guide"), [](const QJsonObject&, const McpTools::Peer&) {
        const QString guide = Assistant::sceneGuide();
        return guide.isEmpty() ? McpTools::text(QStringLiteral("The guide is missing."), true) : McpTools::text(guide);
    });

    tools.bind(QStringLiteral("storyboard_picture"), [this](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        Script::Document script = m_scripts.document(QString::fromStdString(m_workspace.projectItems[std::size_t(i)].uid));
        Script::follow(script, storyboardStripOf(i));   // as the author sees it
        const QList<Storyboard::Placed> panels = Storyboard::layOut(script);
        const int first = a.value("panel").toInt() - 1, last = a.value("to").toInt(first + 1) - 1;
        if (first < 0 || last < first || last >= panels.size())
            return McpTools::text(QStringLiteral("No such panels: the script of \"%1\" has %2, counted from 1.").arg(asked).arg(panels.size()), true);

        Script::Text& panel = script.pages[panels[first].page].texts[panels[first].text];
        const bool    tried = a.contains("scene");
        if (tried) {
            QString why = last > first ? QStringLiteral("A scene is tried in one panel: leave out \"to\".") : QString();
            if (why.isEmpty())
                panel.scene = sceneIn(a.value("scene").toString(), why);
            if (!why.isEmpty())
                return McpTools::text(why, true);
        }

        QHash<QString, SceneStore::Read> read;   // each file once
        const auto modelOf = [&](const QString& name) -> const SceneStore::Read& {
            auto it = read.constFind(name);
            if (it == read.cend())
                it = read.insert(name, SceneStore::readFile(Storyboard::scenePath(scenesFolder(), name), name));
            return *it;
        };
        bool       lit     = true;   // the last scene drawn
        const auto sceneOf = [&](const Script::Text& shown, double width) -> Storyboard::ScenePicture {
            const SceneStore::Read& scene = modelOf(shown.scene.file());
            if (!scene.model)
                return {{}, {}, scene.problem};
            const auto   frame = Storyboard::frameOf(shown);
            const QSizeF size(frame.width, frame.height);
            const QRectF area = Storyboard::areaOf(shown);
            try {
                return {Storyboard::pictureOf(Storyboard::shotOf(shown.scene, *scene.model, area.width() / area.height()), *scene.model, area, size,
                                              int(std::ceil(width)), {.grid = Storyboard::gridOf(shown.scene), .occlusion = Storyboard::occlusionOf(shown.scene),
                                               .colours = Storyboard::coloursOf(script, &shown)}, {}, &lit),
                        QRectF({0.0, 0.0}, size), {}};
            } catch (const std::exception&) {   // no memory left for it
                return {{}, {}, tr("%1 is too large for this computer.").arg(shown.scene.file())};
            }
        };
        // A page that is drawn is seen as its picture, as the author sees it, but where a scene is tried on it.
        const auto pageOf = [&](const Script::Page& page, double width) {
            return assistantPagePicture(i, Script::valueOf(page.meta, Script::k_pageId), int(std::ceil(width)));
        };
        const QImage picture = Storyboard::pictureOf(script, first, last, k_pictureSide, font(), sceneOf, tried ? std::function<QImage(const Script::Page&, double)>() : pageOf);
        QByteArray   png;
        QBuffer      buffer(&png);
        buffer.open(QIODevice::WriteOnly);
        picture.save(&buffer, "PNG");

        QString said = last > first ? QStringLiteral("Panels %1 to %2 of %3.").arg(first + 1).arg(last + 1).arg(panels.size())
                                    : QStringLiteral("Panel %1 of %2.").arg(first + 1).arg(panels.size());
        if (tried)
            said += QStringLiteral(" The scene was only tried: script_write keeps it.");
        QStringList done;   // the panels asked for on pages that are drawn
        for (int p = first; p <= last; ++p)
            if (panels[p].fixed)
                done << QString::number(p + 1);
        if (!done.isEmpty() && !tried)
            said += QStringLiteral("\nOn pages already drawn, seen as their pictures, their frames fixed: panel %1.").arg(done.join(QStringLiteral(", ")));
        if (last == first && !panel.scene.file().isEmpty()) {
            if (const SceneStore::Read& scene = modelOf(panel.scene.file()); scene.model) {
                const QRectF area = Storyboard::areaOf(panel);
                said += QStringLiteral("\nThe scene as it is drawn, its camera in numbers:\n") + elementOf(panel.scene, *scene.model, area.width() / area.height()) + seenIn(panel, *scene.model);
                if (!lit)
                    said += QStringLiteral("\nNo light reaches anything in it, so it is drawn without shadow.");
                if (const QStringList missing = Storyboard::missingFrom(panel.scene, *scene.model); !missing.isEmpty())
                    said += QStringLiteral("\nNot in %1: %2.").arg(panel.scene.file(), missing.join(QStringLiteral(", ")));
            } else {
                said += u'\n' + scene.problem;
            }
        }
        return McpTools::image(png, said);
    });
}
