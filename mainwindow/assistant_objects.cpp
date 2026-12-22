// MainWindow — the AI assistant's tools on the strip's objects; see assistant.cpp. Every edit goes through the
// project's own doors (createOverlay(), applyOverlays(), deleteOverlays()), one undo step each, as a hand edit; what
// changed lights up on the strip.

#include "assistant.hpp"
#include "editor.hpp"
#include "geometry.hpp"
#include "objects/document.hpp"
#include "mainwindow.hpp"
#include "mcpcontrol.hpp"
#include "mcpserver.hpp"
#include "presetstore.hpp"
#include "project.hpp"
#include "retext.hpp"

#include <algorithm>

#include <QDockWidget>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonObject>
#include <QSet>

using Assistant::k_objectsHint;
using Assistant::uidsOf;

void MainWindow::registerAssistantObjectTools()
{
    McpTools& tools = m_assistant->tools();

    tools.bind(QStringLiteral("balloon_add"), [this](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        if (const QString why = assistantUnwritable(); !why.isEmpty())
            return McpTools::text(why, true);
        const QString page = assistantPage(i, a.value("page").toString());
        if (page.isEmpty())
            return McpTools::text(QStringLiteral("No page \"%1\"%2").arg(a.value("page").toString(), k_objectsHint), true);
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
        assistantDoor(i)->createOverlay(made, balloon->at.xFrac, balloon->at.yFrac, balloon->at.wFrac,
                                      balloon->at.anchor);
        QString added;
        for (const auto& o : m_workspace.projectItems[std::size_t(i)].getStripOverlays())
            if (!before.contains(o.uid))
                added = QString::fromStdString(o.uid);
        if (added.isEmpty())
            return McpTools::text(QStringLiteral("The balloon could not be written."), true);
        showStripChange(i, {added}, m_assistantControl->sessionColour(), McpSettings::load().markMs());
        return McpTools::text(QStringLiteral("Added %1.").arg(added));
    });

    tools.bind(QStringLiteral("object_move"), [this](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        if (const QString why = assistantUnwritable(); !why.isEmpty())
            return McpTools::text(why, true);
        const QStringList uids = uidsOf(a.value("objects"));
        if (const QStringList missing = assistantMissing(i, uids); !missing.isEmpty() || uids.isEmpty())
            return McpTools::text(QStringLiteral("No object %1%2").arg(missing.join(QStringLiteral(", ")), k_objectsHint), true);
        QString page;
        if (a.contains("page") && (page = assistantPage(i, a.value("page").toString())).isEmpty())
            return McpTools::text(QStringLiteral("No page \"%1\".").arg(a.value("page").toString()), true);
        assistantEdit(i, tr("Move objects"), [&](auto& overlays, auto&) {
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
    });

    tools.bind(QStringLiteral("text_set"), [this](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        if (const QString why = assistantUnwritable(); !why.isEmpty())
            return McpTools::text(why, true);
        const QString uid   = a.value("object").toString();
        const int     which = a.value("words").toInt(0);
        const Composition c = m_overlayCompositions.compositions(
            QString::fromStdString(m_workspace.projectItems[std::size_t(i)].uid)).value(uid);
        if (which < 0 || which >= c.words.size())
            return McpTools::text(QStringLiteral("Object %1 has no text %2 (it has %3)%4")
                                      .arg(uid).arg(which).arg(c.words.size()).arg(k_objectsHint), true);
        assistantEdit(i, tr("Change a text"), [&](auto&, Composition::Map& compositions) {
            Script::retext(compositions[uid].words[which].text, a.value("text").toString());
        }, {uid});
        return McpTools::text(QStringLiteral("Changed the text of %1.").arg(uid));
    });

    tools.bind(QStringLiteral("object_delete"), [this](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        if (const QString why = assistantUnwritable(); !why.isEmpty())
            return McpTools::text(why, true);
        const QStringList uids = uidsOf(a.value("objects"));
        if (const QStringList missing = assistantMissing(i, uids); !missing.isEmpty() || uids.isEmpty())
            return McpTools::text(QStringLiteral("No object %1%2").arg(missing.join(QStringLiteral(", ")), k_objectsHint), true);
        openStripEditorDock(i);   // the author sees where they were
        assistantDoor(i)->deleteOverlays(uids, tr("Delete objects"));
        return McpTools::text(QStringLiteral("Deleted %1.").arg(uids.join(QStringLiteral(", "))));
    });

    tools.bind(QStringLiteral("object_order"), [this](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        if (const QString why = assistantUnwritable(); !why.isEmpty())
            return McpTools::text(why, true);
        const QString uid = a.value("object").toString();
        if (!assistantMissing(i, {uid}).isEmpty())
            return McpTools::text(QStringLiteral("No object %1%2").arg(uid, k_objectsHint), true);
        const QString to = a.value("to").toString();
        if (!QStringList{"front", "back", "up", "down"}.contains(to))
            return McpTools::text(QStringLiteral("to: front, back, up or down."), true);
        assistantEdit(i, tr("Reorder an object"), [&](auto& overlays, auto&) {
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
    });

    tools.bind(QStringLiteral("object_write"), [this](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        if (const QString why = assistantUnwritable(); !why.isEmpty())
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
            assistantDoor(i)->applyOverlays(overlays, m_overlayCompositions.compositions(QString::fromStdString(item.uid)),
                                          item.getOverlayGroups(), tr("Add an object"),
                                          {compositionFromJson(o.value("content").toObject())});
            QString added;
            for (const auto& s : m_workspace.projectItems[std::size_t(i)].getStripOverlays())
                if (!before.contains(s.uid))
                    added = QString::fromStdString(s.uid);
            if (added.isEmpty())
                return McpTools::text(QStringLiteral("The object could not be written."), true);
            showStripChange(i, {added}, m_assistantControl->sessionColour(), McpSettings::load().markMs());
            return McpTools::text(QStringLiteral("Added %1.").arg(added));
        }
        if (!assistantMissing(i, {uid}).isEmpty())
            return McpTools::text(QStringLiteral("No object %1%2").arg(uid, k_objectsHint), true);
        assistantEdit(i, tr("Change an object"), [&](auto& overlays, Composition::Map& compositions) {
            for (auto& s : overlays)
                if (QString::fromStdString(s.uid) == uid)
                    place(s);
            if (hasContent)
                compositions[uid] = compositionFromJson(o.value("content").toObject());
        }, {uid});
        return McpTools::text(QStringLiteral("Wrote %1.").arg(uid));
    });

    tools.bind(QStringLiteral("tail_set"), [this](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        if (const QString why = assistantUnwritable(); !why.isEmpty())
            return McpTools::text(why, true);
        const QString uid = a.value("object").toString();
        const auto&   item = m_workspace.projectItems[std::size_t(i)];
        const auto    overlay = std::ranges::find(item.getStripOverlays(), uid.toStdString(),
                                                  &Platemaker::Models::StripOverlay::uid);
        if (overlay == item.getStripOverlays().end())
            return McpTools::text(QStringLiteral("No object %1%2").arg(uid, k_objectsHint), true);
        Composition c = m_overlayCompositions.compositions(QString::fromStdString(item.uid)).value(uid);
        if (!c.balloon || c.balloon->bodies.isEmpty())
            return McpTools::text(QStringLiteral("%1 is no balloon: a tail grows from a balloon.").arg(uid), true);

        // A tail is counted among the tails, not the bridges that join a chain's bubbles.
        QList<int> tails;
        for (int t = 0; t < c.balloon->tails.size(); ++t)
            if (!c.balloon->tails.at(t).isBridge())
                tails.append(t);
        const bool given = a.contains("tail");
        const int  which = a.value("tail").toInt(-1);
        if (given && (which < 0 || which >= tails.size()))
            return McpTools::text(QStringLiteral("%1 has no tail %2 (it has %3, counted from 0).")
                                      .arg(uid).arg(which).arg(tails.size()), true);
        if (a.value("remove").toBool(false)) {
            if (!given)
                return McpTools::text(QStringLiteral("Say which tail to remove."), true);
            c.balloon->tails.removeAt(tails.at(which));
            assistantEdit(i, tr("Remove a tail"), [&](auto&, Composition::Map& m) { m[uid] = c; }, {uid});
            return McpTools::text(QStringLiteral("Removed tail %1 of %2.").arg(which).arg(uid));
        }
        if (!a.contains("x") || !a.contains("y"))
            return McpTools::text(QStringLiteral("Say where the tail points: x and y."), true);

        // Where it points: from its page's fractions (page_picture's grid) to the strip-width fractions the balloon is
        // placed in, then into the balloon's own pixels: the drawing's top-left (its bounds) is where the overlay
        // stands, wFrac of the strip wide.
        openStripEditorDock(i);
        const QDockWidget* dock  = dockForStripEditor(i);
        const auto*        strip = dock ? qobject_cast<StripEdit::Editor*>(dock->widget()) : nullptr;
        const auto area = strip ? strip->pageArea(QString::fromStdString(overlay->anchorInputUid)) : std::nullopt;
        const QRectF bounds = Geometry::bounds(c);
        if (!area || overlay->wFrac <= 0.0 || bounds.width() <= 0.0)
            return McpTools::text(QStringLiteral("%1 is on no page of the strip.").arg(uid), true);
        const QPointF onStrip(area->left() + a.value("x").toDouble() * area->width(),
                              a.value("y").toDouble() * area->height());
        const double  perPixel = overlay->wFrac / bounds.width();
        const QPointF tip      = bounds.topLeft() + (onStrip - QPointF(overlay->xFrac, overlay->yFrac)) / perPixel;
        const int at = given ? tails.at(which) : StripEdit::Edits::addTail(c);   // a new one in the balloon's tail look
        if (at < 0)
            return McpTools::text(QStringLiteral("%1 cannot grow a tail.").arg(uid), true);
        c.balloon->tails[at].tail.tip = tip;
        assistantEdit(i, given ? tr("Aim a tail") : tr("Add tail"), [&](auto&, Composition::Map& m) { m[uid] = c; },
                      {uid});
        return McpTools::text(given ? QStringLiteral("Aimed tail %1 of %2.").arg(which).arg(uid)
                                    : QStringLiteral("Added tail %1 to %2.").arg(tails.size()).arg(uid));
    });
}
