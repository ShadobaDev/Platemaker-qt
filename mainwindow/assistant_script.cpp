// MainWindow — the AI assistant's tools on the script, and on the script beside the strip (Sync strip); see
// assistant.cpp.

#include "importdiff.hpp"
#include "assistant.hpp"
#include "mainwindow.hpp"
#include "mcpcontrol.hpp"
#include "mcpserver.hpp"
#include "scriptfile.hpp"
#include "editor.hpp"
#include "storyboard.hpp"
#include "stripdiff.hpp"

#include <QDockWidget>
#include <QFile>
#include <QHash>
#include <QJsonObject>
#include <QSet>

#include <algorithm>
#include <initializer_list>

namespace {

//! @p entries by their keys: the order a file writes them in says nothing. Comments keep theirs.
Script::Entries byKey(Script::Entries entries)
{
    std::stable_sort(entries.begin(), entries.end(), [](const Script::Entry& a, const Script::Entry& b) { return a.key < b.key; });
    return entries;
}

bool sameScene(Script::Scene a, Script::Scene b)
{
    a.meta = byKey(a.meta);
    b.meta = byKey(b.meta);
    return a == b;
}

bool sameFrame(const Script::Text& a, const Script::Text& b)
{
    const std::initializer_list<QLatin1StringView> keys{Script::k_gap, Script::k_left, Script::k_width, Script::k_height, Script::k_border,
                                                   Script::k_stack};
    return std::all_of(keys.begin(), keys.end(), [&](QLatin1StringView key) { return Script::valueOf(a.meta, key) == Script::valueOf(b.meta, key); });
}

//! Where a gap of @p script was edited beside the own-gap that @p before had there, it is the author's now, not a cut's.
void ownEditedGaps(Script::Document& script, const Script::Document& before)
{
    QHash<QString, QSet<QString>> cut;   // the gaps there were for each own-gap
    for (const Script::Page& page : before.pages)
        for (const Script::Text& text : page.texts)
            cut[Script::valueOf(text.meta, Script::k_ownGap)].insert(Script::valueOf(text.meta, Script::k_gap));
    for (Script::Page& page : script.pages)
        for (Script::Text& text : page.texts)
            if (const auto had = cut.constFind(Script::valueOf(text.meta, Script::k_ownGap));
                had != cut.cend() && !had->contains(Script::valueOf(text.meta, Script::k_gap)))
                Script::setValue(text.meta, Script::k_ownGap, {}, 0);
}

/**
 * Page @p page of @p doc (and its text @p text, or none for -1) as the script editor counts it beside @p strip: the
 * script as it follows the strip (Script::follow() reorders it), which is what giveToStrip(), wordsFromScript() and
 * Script::bind() take. Found by a mark only a copy carries; @p shown is that copy, followed, the mark taken out.
 * {-1, -1} when it is not there.
 */
std::pair<int, int> shownIndexOf(Script::Document& shown, const Script::Document& doc, const Script::Strip& strip,
                                 int page, int text)
{
    const QString mark = QStringLiteral("assistant-mark");
    shown              = doc;
    Script::Entries& marked = text < 0 ? shown.pages[page].meta : shown.pages[page].texts[text].meta;
    marked.append({Script::Entry::Kind::Comment, {}, mark});
    Script::follow(shown, strip);
    for (int p = 0; p < shown.pages.size(); ++p) {
        if (text < 0 && Script::commentsOf(shown.pages[p].meta).contains(mark)) {
            shown.pages[p].meta.removeLast();
            return {p, -1};
        }
        for (int t = 0; text >= 0 && t < shown.pages[p].texts.size(); ++t)
            if (Script::commentsOf(shown.pages[p].texts[t].meta).contains(mark)) {
                shown.pages[p].texts[t].meta.removeLast();
                return {p, t};
            }
    }
    return {-1, -1};
}

//! Where @p page's text element @p nth (from 0, its panels not counted) stands among its text-boxes; -1 when it has none.
int textElement(const Script::Page& page, int nth)
{
    for (int t = 0; nth >= 0 && t < page.texts.size(); ++t)
        if (!page.texts[t].panel && nth-- == 0)
            return t;
    return -1;
}

//! The text-boxes of @p script, followed beside @p strip, bound to words none of @p before's texts was bound to.
QList<std::pair<int, int>> newlyBound(const Script::Document& before, Script::Document script, const Script::Strip& strip)
{
    QSet<quint64> had;
    for (const Script::Page& page : before.pages)
        for (const Script::Text& text : page.texts)
            if (const ElementId id = Script::idOf(text); !id.isNull())
                had.insert(id.value());
    Script::follow(script, strip);
    QList<std::pair<int, int>> out;
    for (int p = 0; p < script.pages.size(); ++p)
        for (int t = 0; t < script.pages[p].texts.size(); ++t)
            if (const ElementId id = Script::idOf(script.pages[p].texts[t]); !id.isNull() && !had.contains(id.value()))
                out.append({p, t});
    return out;
}

} // namespace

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
        Script::Reading reading = Script::read(a.value("script").toString().toUtf8());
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
        ownEditedGaps(reading.document, before);
        Script::follow(before, scriptStripOf(i));
        replaceScript(uid, reading.document, tr("Script written by the AI assistant"));
        const Script::Document       after = m_scripts.document(uid);
        const Script::ImportComparison c     = Script::compareImport(before, after);

        const QList<Storyboard::Placed> panels = Storyboard::layOut(after);
        QList<std::pair<int, int>> changed;         // added, changed or moved: lit up
        QList<int>                 lit;             // the panels among them, by their number from 0
        QStringList                frames, scenes;  // the panels whose frame or scene is another, by the number the author sees
        for (int p = 0; p < c.texts.size(); ++p)
            for (int t = 0; t < c.texts[p].size(); ++t) {
                const Script::ImportPair& pair = c.texts[p][t];
                const Script::Text&       now  = after.pages[p].texts[t];
                const Script::Text        was  = pair.project.isNull() ? Script::Text{} : before.pages[pair.project.page].texts[pair.project.text];
                const bool                same = sameScene(was.scene, now.scene);
                if (!pair.project.isNull() && !pair.textDiffers && !pair.pageDiffers && same && byKey(was.meta) == byKey(now.meta))
                    continue;
                changed.append({p, t});
                if (!now.panel)
                    continue;
                lit.append(Storyboard::panelAt(panels, p, t));
                if (!sameFrame(was, now))
                    frames << QString::number(lit.last() + 1);
                if (!same)
                    scenes << QString::number(lit.last() + 1);
            }
        QStringList removed;   // gone: nothing left to light up, so named
        for (int p = 0; p < c.project.size(); ++p)
            for (int t = 0; t < c.project[p].size(); ++t)
                if (c.project[p][t].isNull())
                    removed << QStringLiteral("page %1: \"%2\"").arg(p + 1).arg(before.pages[p].texts[t].text);
        if (!frames.isEmpty() || !scenes.isEmpty())
            showStoryboardChange(i, lit, changed, m_assistantControl->sessionColour(), McpSettings::load().markMs());
        else if (!changed.isEmpty())
            showScriptChange(i, changed, m_assistantControl->sessionColour(), McpSettings::load().markMs());

        QString answer = QStringLiteral("The script was written: %1 text(s) and panel(s) added or changed, %2 removed.")
                             .arg(changed.size())
                             .arg(removed.size());
        if (!frames.isEmpty())
            answer += QStringLiteral("\nAnother frame: panel %1.").arg(frames.join(QStringLiteral(", ")));
        if (!scenes.isEmpty())
            answer += QStringLiteral("\nAnother scene, or seen otherwise: panel %1. Nobody has looked at them yet: call storyboard_picture for each, and aim again "
                                     "those where the one the panel is about is not seen, small in a corner or cut. When you are done, tell the user "
                                     "three things: what you made the scene with (Blender, Sculta or Platemaker's script) and why that; which panels are "
                                     "not yet as the script has them; and what would make the next scene better. On this computer: %2 If Blender is "
                                     "not found, advise them to install it, or Sculta, and say what for: both are free, Blender does the most, Sculta is made "
                                     "for assistants.")
                          .arg(scenes.join(QStringLiteral(", ")), Assistant::sceneMakers());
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

    // A free page-box dragged onto a strip page, as the author binds one (Bind to page): its texts then have a page to
    // be lettered on.
    tools.bind(QStringLiteral("script_bind"), [this, besideStrip](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        if (const QString why = assistantUnwritable(); !why.isEmpty())
            return McpTools::text(why, true);
        const QString          uid  = projectUidAt(i);
        const Script::Document doc  = m_scripts.document(uid);
        const int              page = a.value("page").toInt(-1);
        if (page < 0 || page >= doc.pages.size())
            return McpTools::text(QStringLiteral("No page %1 in the script: counted from 0, as script_read gives "
                                                 "them.").arg(page), true);
        const QString onto = assistantPage(i, a.value("strip_page").toString());
        if (onto.isEmpty())
            return McpTools::text(QStringLiteral("No strip page \"%1\"; the project tool lists them.")
                                      .arg(a.value("strip_page").toString()), true);
        if (const QString why = besideStrip(i); !why.isEmpty())   // the author sees the page-box land
            return McpTools::text(why, true);
        const Script::Strip shownStrip = scriptStripOf(i, nullptr, true);
        Script::Document    shown;
        const int           box    = shownIndexOf(shown, doc, shownStrip, page, -1).first;
        const int           target = int(shownStrip.pages.indexOf(onto));
        if (box < 0 || !Script::pagesToBind(shown, shownStrip, box).contains(target))
            return McpTools::text(QStringLiteral("That page cannot be bound there: only a page bound to nothing yet, "
                                                 "onto a strip page no other script page with texts is bound to."),
                                  true);
        editShownScript(uid, tr("Bind script page"), [&](Script::Document& script) {
            Script::follow(script, shownStrip);
            Script::bind(script, shownStrip, box, target);
        });
        Script::Document bound;
        const int        at = shownIndexOf(bound, m_scripts.document(uid), shownStrip, page, -1).first;
        QList<std::pair<int, int>> lit;
        for (int t = 0; at >= 0 && t < bound.pages[at].texts.size(); ++t)
            lit.append({at, t});
        showScriptChange(i, lit, m_assistantControl->sessionColour(), McpSettings::load().markMs());
        return McpTools::text(QStringLiteral("Bound page %1 of the script to %2.").arg(page).arg(a.value("strip_page").toString()));
    });

    // A text-box dragged from the script onto the strip, as the author drops one: onto a page, a balloon of its own
    // there (giveToStrip()); onto a balloon, said in it beside what it says (wordsFromScript()), so one balloon may
    // hold several of the script's texts. Either way its id is written into the script, one step.
    tools.bind(QStringLiteral("script_place"), [this, besideStrip](const QJsonObject& a, const McpTools::Peer&) {
        const QString asked = a.value("project").toString();
        const int     i     = projectIndexForAssistant(asked);
        if (i < 0)
            return assistantUnknown(asked);
        if (const QString why = assistantUnwritable(); !why.isEmpty())
            return McpTools::text(why, true);
        const QString          uid  = projectUidAt(i);
        const Script::Document doc  = m_scripts.document(uid);
        const int              page = a.value("page").toInt(-1);
        const int              asText = a.value("text").toInt(-1);
        const int              text   = page < 0 || page >= doc.pages.size() ? -1 : textElement(doc.pages[page], asText);
        if (text < 0)
            return McpTools::text(QStringLiteral("No text %1 on page %2 of the script: both counted from 0, as "
                                                 "script_read gives them.").arg(asText).arg(page), true);
        const QString into = a.value("balloon").toString();
        if (into.isEmpty() && (!a.contains("x") || !a.contains("y")))
            return McpTools::text(QStringLiteral("Say where: x and y on its page, or a balloon to say it in."), true);

        // The script beside the strip, as the author drags from it: the text-box and its balloon both in view, and
        // the balloon made level with its text-box as the editor lays it out.
        if (const QString why = besideStrip(i); !why.isEmpty())
            return McpTools::text(why, true);
        const QDockWidget* dock  = dockForStripEditor(i);
        const auto*        strip = dock ? qobject_cast<StripEdit::Editor*>(dock->widget()) : nullptr;
        if (!strip)
            return McpTools::text(QStringLiteral("The strip could not be opened."), true);

        const Script::Strip shownStrip = scriptStripOf(i, nullptr, true);
        Script::Document    shown;
        const auto [p, t] = shownIndexOf(shown, doc, shownStrip, page, text);
        if (p < 0)
            return McpTools::text(QStringLiteral("That text could not be found beside the strip."), true);
        if (Script::compare(shown, shownStrip).texts[p][t].words >= 0)
            return McpTools::text(QStringLiteral("That text is on the strip already."), true);

        QSet<QString> before;
        for (const auto& o : m_workspace.projectItems[std::size_t(i)].getStripOverlays())
            before.insert(QString::fromStdString(o.uid));
        QString shownUid = into;
        if (!into.isEmpty()) {
            const Composition c = m_overlayCompositions.compositions(uid).value(into);
            if (!c.balloon || c.balloon->bodies.isEmpty())
                return McpTools::text(QStringLiteral("No balloon %1; the project tool lists them.").arg(into), true);
            wordsFromScript(i, shownStrip, p, t, {into, c.balloon->bodies.first().id});
            if (m_overlayCompositions.compositions(uid).value(into).words == c.words)
                shownUid.clear();   // refused: nothing said
        } else {
            const auto onPage = Script::balloonPage(shown, shownStrip, p, t);
            if (!onPage)
                return McpTools::text(QStringLiteral("That text's page is bound to no page of the strip (script_bind "
                                                     "binds it), or the text is kept out of the script."), true);
            const auto centre = strip->pagePoint(*onPage, {a.value("x").toDouble(), a.value("y").toDouble()});
            if (!centre)
                return McpTools::text(QStringLiteral("That text's page is not on the strip yet (render first?)."), true);
            giveToStrip(i, shownStrip, {}, tr("Make a balloon from the script"), {{p, t}}, centre);
            for (const auto& o : m_workspace.projectItems[std::size_t(i)].getStripOverlays())
                if (!before.contains(QString::fromStdString(o.uid)))
                    shownUid = QString::fromStdString(o.uid);
        }
        if (shownUid.isEmpty())
            return McpTools::text(QStringLiteral("The text could not be placed."), true);
        showStripChange(i, {shownUid}, m_assistantControl->sessionColour(), McpSettings::load().markMs());
        showScriptChange(i, newlyBound(doc, m_scripts.document(uid), shownStrip), m_assistantControl->sessionColour(),
                         McpSettings::load().markMs());
        return McpTools::text(into.isEmpty() ? QStringLiteral("Made %1 saying it.").arg(shownUid)
                                             : QStringLiteral("Said it in %1 too.").arg(shownUid));
    });
}
