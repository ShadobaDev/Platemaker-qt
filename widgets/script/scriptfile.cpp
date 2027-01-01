#include "scriptfile.hpp"

#include <QRegularExpression>
#include <QSet>
#include <QStringList>
#include <QXmlStreamReader>

#include <algorithm>
#include <array>
#include <initializer_list>
#include <optional>

namespace Script {

namespace {

constexpr QLatin1StringView k_script("script"), k_pageElement("page"), k_textElement("text"),
    k_panelElement("panel"), k_note("note"), k_sceneElement("scene"), k_versionElement("version"), k_hiddenElement("hidden"), k_unlitElement("unlit"),
    k_characterElement("character");
constexpr QLatin1StringView k_xsi("http://www.w3.org/2001/XMLSchema-instance");

// Each element's keys, in the order write() puts them.
constexpr std::initializer_list<QLatin1StringView> k_scriptKeys{k_chapter, k_pageSize, k_pageMargins, k_pageDpi, k_guideColour, k_placeColour};
constexpr std::initializer_list<QLatin1StringView> k_characterKeys{k_name, k_line, k_fill};
constexpr std::initializer_list<QLatin1StringView> k_pageKeys{k_page, k_file, k_pageId, k_cut, k_template};
constexpr std::initializer_list<QLatin1StringView> k_textKeys{k_speaker, k_keptOut, k_id};
constexpr std::initializer_list<QLatin1StringView> k_panelKeys{k_gap, k_ownGap, k_left, k_width, k_height, k_border, k_stack, k_background};
constexpr std::initializer_list<QLatin1StringView> k_sceneKeys{k_file, k_start, k_at, k_yaw, k_pitch, k_roll, k_lens, k_takesIn,
                                                               k_verticals, k_sun, k_occlusion, k_grid, k_area};

//! Whether @p value is one a scene's @p key can have.
bool isSceneValue(QLatin1StringView key, const QString& value)
{
    const auto among = [&](const auto& words) {
        return std::ranges::any_of(words, [&](QLatin1StringView w) { return value.compare(w, Qt::CaseInsensitive) == 0; });
    };
    if (key == k_file)
        return true;
    if (key == k_start)
        return among(k_starts);
    if (key == k_lens)
        return among(k_lenses);
    if (key == k_verticals)
        return among(std::array{k_yes, k_no});
    if (key == k_sun && among(std::array{k_no}))
        return true;
    return sceneNumbersOf(key, value).has_value();
}

bool isBlank(const QString& line)
{
    return line.trimmed().isEmpty();
}

//! The spaces and tabs @p line starts with.
QString indentOf(const QString& line)
{
    qsizetype n = 0;
    while (n < line.size() && (line[n] == u' ' || line[n] == u'\t'))
        ++n;
    return line.left(n);
}

//! The spaces every line of @p lines that is not blank starts with, when they all start alike; none otherwise.
std::optional<QString> commonIndent(const QStringList& lines)
{
    std::optional<QString> common;
    for (const QString& line : lines) {
        if (isBlank(line))
            continue;
        const QString indent = indentOf(line);
        if (common && *common != indent)
            return std::nullopt;
        common = indent;
    }
    return common.value_or(QString());
}

//! @p raw, an element's characters, as its text: blank lines at either end dropped, and the indentation its lines
//! share (a blank line then emptied); lines that start differently kept as written.
QString unindented(const QString& raw)
{
    QStringList lines = raw.split(u'\n');
    while (!lines.isEmpty() && isBlank(lines.first()))
        lines.removeFirst();
    while (!lines.isEmpty() && isBlank(lines.last()))
        lines.removeLast();
    if (const std::optional<QString> indent = commonIndent(lines); indent && !indent->isEmpty())
        for (QString& line : lines)
            line = isBlank(line) ? QString() : line.mid(indent->size());
    return lines.join(u'\n');
}

class Reader
{
public:
    explicit Reader(const QByteArray& bytes) : m_xml(bytes) {}

    Reading read()
    {
        if (m_xml.readNextStartElement()) {
            if (ours(k_script))
                readScript();
            else
                m_xml.raiseError(QStringLiteral("The file's element is <%1>, not <script>.").arg(m_xml.name()));
        }
        while (!m_xml.atEnd())
            m_xml.readNext();   // what follows the script must be well-formed too
        if (m_xml.hasError()) {
            const int line = int(m_xml.lineNumber());
            return {{}, {}, m_xml.errorString(), line};
        }
        return std::move(m_out);
    }

private:
    QXmlStreamReader m_xml;
    Reading          m_out;
    QSet<ElementId>  m_ids;       // as numbers: `7F` and `07f` are one id
    QSet<QString>    m_pageIds;   // in lower case

    //! Whether the current element is @p name, in the script's namespace or none (written without one).
    bool ours(QLatin1StringView name) const
    {
        return m_xml.name() == name && (m_xml.namespaceUri().isEmpty() || m_xml.namespaceUri() == k_namespace);
    }

    void problem(Problem::Kind kind) { m_out.problems.append({int(m_xml.lineNumber()), kind}); }

    //! The current element, unknown here: told and passed over with all it holds.
    void unknown()
    {
        problem(Problem::Kind::Unknown);
        m_xml.skipCurrentElement();
    }

    //! The current element's next child; false at its end. Words between children are not this element's.
    bool nextChild()
    {
        while (!m_xml.atEnd()) {
            switch (m_xml.readNext()) {
            case QXmlStreamReader::StartElement: return true;
            case QXmlStreamReader::EndElement: return false;
            case QXmlStreamReader::Characters:
                if (!m_xml.isWhitespace())
                    problem(Problem::Kind::Unknown);
                break;
            default: break;   // a comment, a processing instruction
            }
        }
        return false;
    }

    //! The current element's attributes that are @p keys, into @p meta in that order; the schema's own are no key.
    void readKeys(Entries& meta, std::initializer_list<QLatin1StringView> keys)
    {
        const QXmlStreamAttributes attributes = m_xml.attributes();
        for (const QXmlStreamAttribute& a : attributes) {
            const bool known = a.namespaceUri().isEmpty()
                            && std::any_of(keys.begin(), keys.end(), [&](QLatin1StringView k) { return a.name() == k; });
            if (!known && a.namespaceUri() != k_xsi)
                problem(Problem::Kind::Unknown);
        }
        for (const QLatin1StringView k : keys)
            if (const QString value = attributes.value(k).toString(); !value.isEmpty())
                meta.append({Entry::Kind::Pair, QString(k), value});
    }

    //! Tells of the measures @p keys of @p meta that are none, and leaves them out.
    void dropUnmeasured(Entries& meta, std::initializer_list<QLatin1StringView> keys)
    {
        for (const QLatin1StringView k : keys)
            if (const QString value = valueOf(meta, k); !value.isEmpty() && !measureOf(value)) {
                problem(Problem::Kind::NotAMeasure);
                setValue(meta, k, {}, 0);
            }
    }

    //! Tells of the colours @p keys of @p meta that are none, and leaves them out.
    void dropUncoloured(Entries& meta, std::initializer_list<QLatin1StringView> keys)
    {
        for (const QLatin1StringView k : keys)
            if (const QString value = valueOf(meta, k); !value.isEmpty() && !isColour(value)) {
                problem(Problem::Kind::NotAMeasure);
                setValue(meta, k, {}, 0);
            }
    }

    //! The current element's words to its end, its `<note>`s into @p notes and its `<scene>` into @p scene; none are
    //! allowed when those are null.
    QString readWords(Entries* notes, Scene* scene = nullptr)
    {
        QString raw;
        while (!m_xml.atEnd()) {
            const QXmlStreamReader::TokenType token = m_xml.readNext();
            if (token == QXmlStreamReader::Characters)
                raw += m_xml.text();
            else if (token == QXmlStreamReader::EndElement)
                break;
            else if (token == QXmlStreamReader::StartElement && notes && ours(k_note))
                notes->append({Entry::Kind::Comment, {}, readWords(nullptr)});
            else if (token == QXmlStreamReader::StartElement && scene && scene->file().isEmpty() && ours(k_sceneElement))
                readScene(*scene);
            else if (token == QXmlStreamReader::StartElement)
                unknown();
        }
        return unindented(raw);
    }

    void readScript()
    {
        Document& doc = m_out.document;
        readKeys(doc.chapter, k_scriptKeys);
        for (const QLatin1StringView k : {k_pageSize, k_pageMargins, k_pageDpi})
            if (const QString value = valueOf(doc.chapter, k); !value.isEmpty() && !pageNumbersOf(k, value)) {
                problem(Problem::Kind::NotAMeasure);
                setValue(doc.chapter, k, {}, 0);
            }
        dropUncoloured(doc.chapter, {k_guideColour, k_placeColour});
        while (nextChild()) {
            if (ours(k_note))
                doc.chapter.append({Entry::Kind::Comment, {}, readWords(nullptr)});
            else if (ours(k_characterElement))
                readCharacter();
            else if (ours(k_pageElement))
                readPage();
            else
                unknown();
        }
    }

    //! One with no name, or a name another has, is none: told, and left out.
    void readCharacter()
    {
        Entries meta;
        readKeys(meta, k_characterKeys);
        dropUncoloured(meta, {k_line});
        const bool unfilled = valueOf(meta, k_fill).compare(k_no, Qt::CaseInsensitive) == 0;
        if (!unfilled)
            dropUncoloured(meta, {k_fill});
        const Character    read{valueOf(meta, k_name).trimmed(), valueOf(meta, k_line), unfilled ? QString(k_no) : valueOf(meta, k_fill)};
        QList<Character>&  all = m_out.document.characters;
        if (read.name.isEmpty() || std::any_of(all.cbegin(), all.cend(), [&](const Character& c) { return c.name == read.name; }))
            problem(Problem::Kind::Unknown);
        else
            all.append(read);
        while (nextChild())
            unknown();
    }

    void readPage()
    {
        Page& page = m_out.document.pages.emplace_back();
        readKeys(page.meta, k_pageKeys);
        dropUnmeasured(page.meta, {k_cut});
        if (const QString id = valueOf(page.meta, k_pageId).toLower(); !id.isEmpty()) {
            if (m_pageIds.contains(id))
                problem(Problem::Kind::DuplicatePageId);
            m_pageIds.insert(id);
        }
        while (nextChild()) {
            if (ours(k_note))
                page.meta.append({Entry::Kind::Comment, {}, readWords(nullptr)});
            else if (ours(k_textElement))
                readText(page);
            else if (ours(k_panelElement))
                readPanel(page);
            else
                unknown();
        }
    }

    void readPanel(Page& page)
    {
        Text& panel = page.texts.emplace_back();
        panel.panel = true;
        readKeys(panel.meta, k_panelKeys);
        dropUnmeasured(panel.meta, {k_gap, k_ownGap, k_left, k_width, k_height});
        bool number = true;
        if (const QString stack = valueOf(panel.meta, k_stack); !stack.isEmpty())
            stack.toShort(&number);
        if (!number) {
            problem(Problem::Kind::NotAMeasure);
            setValue(panel.meta, k_stack, {}, 0);
        }
        dropUncoloured(panel.meta, {k_background});
        panel.text = readWords(&panel.meta, &panel.scene);
    }

    //! One with no file is none: told, and left out.
    void readScene(Scene& scene)
    {
        Scene read;
        readKeys(read.meta, k_sceneKeys);
        for (const QLatin1StringView k : k_sceneKeys)
            if (const QString value = valueOf(read.meta, k); !value.isEmpty() && !isSceneValue(k, value)) {
                problem(Problem::Kind::NotAMeasure);
                setValue(read.meta, k, {}, 0);
            }
        if (read.file().isEmpty())
            problem(Problem::Kind::Unknown);
        while (nextChild()) {
            if (ours(k_versionElement)) {
                const QString of = m_xml.attributes().value(k_of).toString().trimmed(), version = readWords(nullptr).trimmed();
                if (!of.isEmpty() && !version.isEmpty())
                    read.versions.append({of, version});
                else
                    problem(Problem::Kind::Unknown);
            } else if (ours(k_hiddenElement) || ours(k_unlitElement)) {
                QStringList& things = ours(k_hiddenElement) ? read.hidden : read.unlit;
                if (const QString thing = readWords(nullptr).trimmed(); !thing.isEmpty())
                    things.append(thing);
            } else {
                unknown();
            }
        }
        if (!read.file().isEmpty())
            scene = read;
    }

    void readText(Page& page)
    {
        Text text;
        readKeys(text.meta, k_textKeys);
        if (const QString value = valueOf(text.meta, k_id); !value.isEmpty()) {
            const ElementId id = ElementId::fromHex(value);
            if (!id)
                problem(Problem::Kind::NotAnId);
            else if (m_ids.contains(id))
                problem(Problem::Kind::DuplicateId);
            m_ids.insert(id);
        }
        text.text = readWords(&text.meta);
        if (!text.meta.isEmpty() || !text.text.isEmpty())
            page.texts.append(text);
    }
};

//! @p s as XML character data, or (@p attribute) an attribute's value; a control character XML cannot hold left out.
QString escaped(const QString& s, bool attribute)
{
    QString out;
    out.reserve(s.size());
    for (const QChar c : s) {
        switch (c.unicode()) {
        case u'<': out += QLatin1StringView("&lt;"); break;
        case u'>': out += QLatin1StringView("&gt;"); break;
        case u'&': out += QLatin1StringView("&amp;"); break;
        case u'"': out += attribute ? QStringLiteral("&quot;") : QStringLiteral("\""); break;
        case u'\n':
        case u'\t': out += attribute ? QStringLiteral("&#%1;").arg(int(c.unicode())) : QString(c); break;
        default:
            if (c.unicode() >= u' ')
                out += c;
        }
    }
    return out;
}

//! @p meta's Pairs that are @p keys, as attributes in that order, each after a space.
QString attributesOf(const Entries& meta, std::initializer_list<QLatin1StringView> keys)
{
    QString out;
    for (const QLatin1StringView k : keys)
        if (const QString value = valueOf(meta, k); !value.isEmpty())
            out += u' ' + QString(k) + QStringLiteral("=\"") + escaped(value, true) + u'"';
    return out;
}

class Writer
{
public:
    QStringList lines;

    //! Element @p name at @p depth: on one line when it holds no note, no @p scene and no line break, else those, then its
    //! words below it, a level deeper, by the rule unindented() reads them back with.
    void element(int depth, QLatin1StringView name, const QString& attributes, const Entries& meta, const QString& words,
                 const Scene& scene = {})
    {
        const QString indent(depth * k_indent, u' ');
        const QString open = indent + u'<' + name + attributes;
        const bool    noted = !commentsOf(meta).isEmpty() || !scene.file().isEmpty();
        if (!noted && !words.contains(u'\n')) {
            lines << (words.isEmpty() ? open + QStringLiteral("/>")
                                      : open + u'>' + escaped(words, false) + QStringLiteral("</") + name + u'>');
            return;
        }
        lines << open + u'>';
        notes(depth + 1, meta);
        this->scene(depth + 1, scene);
        if (!words.isEmpty()) {
            const QStringList    split  = words.split(u'\n');
            const bool           alike  = commonIndent(split).has_value();
            const QString        inner((depth + 1) * k_indent, u' ');
            for (const QString& line : split)
                lines << (isBlank(line) ? QString() : (alike ? inner : QString()) + escaped(line, false));
        }
        lines << indent + QStringLiteral("</") + name + u'>';
    }

    void notes(int depth, const Entries& meta)
    {
        for (const QString& note : commentsOf(meta))
            element(depth, k_note, {}, {}, note);
    }

    void scene(int depth, const Scene& scene)
    {
        if (scene.file().isEmpty())
            return;
        const QString indent(depth * k_indent, u' '), open = indent + u'<' + k_sceneElement + attributesOf(scene.meta, k_sceneKeys);
        if (scene.versions.isEmpty() && scene.hidden.isEmpty() && scene.unlit.isEmpty()) {
            lines << open + QStringLiteral("/>");
            return;
        }
        lines << open + u'>';
        for (const Scene::Version& v : scene.versions)
            element(depth + 1, k_versionElement, attributesOf({{Entry::Kind::Pair, QString(k_of), v.of}}, {k_of}), {}, v.version);
        for (const QString& thing : scene.hidden)
            element(depth + 1, k_hiddenElement, {}, {}, thing);
        for (const QString& thing : scene.unlit)
            element(depth + 1, k_unlitElement, {}, {}, thing);
        lines << indent + QStringLiteral("</") + k_sceneElement + u'>';
    }
};

}  // namespace

QString valueOf(const Entries& entries, QLatin1StringView key)
{
    for (const Entry& e : entries)
        if (e.kind == Entry::Kind::Pair && e.key.compare(key, Qt::CaseInsensitive) == 0)
            return e.value;
    return {};
}

void setValue(Entries& entries, QLatin1StringView key, const QString& value, qsizetype first)
{
    const auto same = [key](const Entry& e) {
        return e.kind == Entry::Kind::Pair && e.key.compare(key, Qt::CaseInsensitive) == 0;
    };
    const auto at = std::find_if(entries.begin(), entries.end(), same);
    if (value.isEmpty()) {
        entries.removeIf(same);
    } else if (at != entries.end()) {
        at->value = value;
        entries.erase(std::remove_if(at + 1, entries.end(), same), entries.end());
    } else {
        entries.insert(std::min(first, entries.size()), {Entry::Kind::Pair, QString(key), value});
    }
}

bool setComment(Entries& entries, qsizetype nth, const QString& value)
{
    const QString said = value.trimmed();
    qsizetype     seen = 0;
    for (qsizetype i = 0; i < entries.size(); ++i) {
        if (entries[i].kind != Entry::Kind::Comment || seen++ != nth)
            continue;
        if (entries[i].value == said)
            return false;
        if (said.isEmpty())
            entries.removeAt(i);
        else
            entries[i].value = said;
        return true;
    }
    if (said.isEmpty() || nth != seen)
        return false;
    entries.append({Entry::Kind::Comment, {}, said});
    return true;
}

std::optional<double> measureOf(const QString& value)
{
    static const QRegularExpression percent(QStringLiteral(R"(^\s*(-?\d{1,5}(?:\.\d+)?)\s*%\s*$)"));
    const QRegularExpressionMatch   m = percent.match(value);
    return m.hasMatch() ? std::optional(m.captured(1).toDouble() / 100.0) : std::nullopt;
}

namespace {

//! @p number to @p decimals places at most, no zeros at its end.
QString shortest(double number, int decimals)
{
    QString s = QString::number(number, 'f', decimals);
    while (s.endsWith(u'0'))
        s.chop(1);
    if (s.endsWith(u'.'))
        s.chop(1);
    return s == QLatin1StringView("-0") ? QStringLiteral("0") : s;
}

}  // namespace

QString measured(double fraction)
{
    return shortest(fraction * 100.0, 2) + u'%';
}

std::optional<QList<int>> pageNumbersOf(QLatin1StringView key, const QString& value)
{
    // Up to five digits, as a measure's: past any canvas. Only a margin may be nothing.
    static const QRegularExpression size(QStringLiteral(R"(^\s*([1-9]\d{0,4})\s*x\s*([1-9]\d{0,4})\s*$)")),
        margins(QStringLiteral(R"(^\s*(\d{1,5})\s+(\d{1,5})\s+(\d{1,5})\s+(\d{1,5})\s*$)")),
        dpi(QStringLiteral(R"(^\s*([1-9]\d{0,4})\s*$)"));
    const QRegularExpressionMatch m = (key == k_pageSize ? size : key == k_pageMargins ? margins : dpi).match(value);
    if (!m.hasMatch())
        return std::nullopt;
    QList<int> numbers;
    for (int n = 1; n <= m.lastCapturedIndex(); ++n)
        numbers.append(m.captured(n).toInt());
    return numbers;
}

std::optional<QList<double>> sceneNumbersOf(QLatin1StringView key, const QString& value)
{
    static const QRegularExpression k_number(QStringLiteral(R"(^-?\d{1,6}(?:\.\d+)?$)"));
    const QStringList               parts = value.simplified().split(u' ');
    const int                       count = key == k_at ? 3 : key == k_sun ? 2 : key == k_area ? 4 : 1;
    if (parts.size() != count)
        return std::nullopt;
    QList<double> numbers;
    for (const QString& part : parts) {
        const std::optional<double> number = key == k_area                       ? measureOf(part)
                                             : k_number.match(part).hasMatch() ? std::optional(part.toDouble())
                                                                               : std::nullopt;
        if (!number)
            return std::nullopt;
        numbers.append(*number);
    }
    if ((key == k_area && (numbers[2] <= 0 || numbers[3] <= 0)) || (key == k_grid && numbers[0] <= 0)
        || (key == k_occlusion && (numbers[0] < 0 || numbers[0] > k_mostOcclusion)))
        return std::nullopt;
    return numbers;
}

QString sceneNumbers(QLatin1StringView key, const QList<double>& numbers)
{
    QStringList parts;
    for (const double n : numbers)
        parts << (key == k_area ? measured(n) : shortest(n, key == k_at ? 3 : 2));
    return parts.join(u' ');
}

bool isColour(const QString& value)
{
    static const QRegularExpression k_colour(QStringLiteral("^#[0-9A-Fa-f]{6}$"));
    return k_colour.match(value).hasMatch();
}

QStringList commentsOf(const Entries& entries)
{
    QStringList comments;
    for (const Entry& e : entries)
        if (e.kind == Entry::Kind::Comment)
            comments << e.value;
    return comments;
}

ElementId idOf(const Text& text)
{
    return ElementId::fromHex(valueOf(text.meta, k_id));
}

Reading read(const QByteArray& bytes)
{
    return Reader(bytes).read();
}

namespace {

//! Moves @p list's item @p from before its item now at @p before, the end when @p before is its size.
template <typename T>
bool moveBefore(QList<T>& list, int from, int before)
{
    if (from < 0 || from >= list.size() || before < 0 || before > list.size())
        return false;
    const int to = before > from ? before - 1 : before;   // where it stands once taken out
    if (to == from)
        return false;
    list.move(from, to);
    return true;
}

}  // namespace

bool movePage(Document& document, int from, int before)
{
    return moveBefore(document.pages, from, before);
}

int panelSize(const Page& page, int panel)
{
    int size = 1;
    while (panel + size < page.texts.size() && !page.texts[panel + size].panel)
        ++size;
    return size;
}

int panelPlace(const Page& page, int before)
{
    while (before < page.texts.size() && !page.texts[before].panel)
        ++before;
    return before;
}

namespace {

//! moveText() of a panel, its texts with it.
bool movePanel(Document& document, int page, int panel, int toPage, int before)
{
    QList<Text>& from = document.pages[page].texts;
    const int    size = panelSize(document.pages[page], panel);
    int          to   = panelPlace(document.pages[toPage], before);
    if (page == toPage && to >= panel && to <= panel + size)
        return false;   // its own place
    const QList<Text> run = from.mid(panel, size);
    from.remove(panel, size);
    if (page == toPage && to > panel)
        to -= size;
    for (int i = 0; i < size; ++i)
        document.pages[toPage].texts.insert(to + i, run[i]);
    return true;
}

}  // namespace

bool moveText(Document& document, int page, int text, int toPage, int before)
{
    const int pages = int(document.pages.size());
    if (page < 0 || page >= pages || toPage < 0 || toPage >= pages)
        return false;
    QList<Text>& from = document.pages[page].texts;
    QList<Text>& to   = document.pages[toPage].texts;
    if (text < 0 || text >= from.size() || before < 0 || before > to.size())
        return false;
    if (from[text].panel)
        return movePanel(document, page, text, toPage, before);
    if (page == toPage)
        return moveBefore(from, text, before);
    to.insert(before, from.takeAt(text));
    return true;
}

std::pair<int, int> stepText(Document& document, int page, int text, bool down)
{
    if (page < 0 || page >= document.pages.size() || text < 0 || text >= document.pages[page].texts.size())
        return {-1, -1};
    const Page& here  = document.pages[page];
    const bool  panel = here.texts[text].panel;
    const int   size  = panel ? panelSize(here, text) : 1;
    int         above = text - 1;   // what it goes above, going up: a panel, the panel before it
    while (panel && above >= 0 && !here.texts[above].panel)
        --above;
    const bool out = down ? text + size == here.texts.size() : above < 0;
    const int  to  = out ? (down ? page + 1 : page - 1) : page;
    if (to < 0 || to >= document.pages.size())
        return {-1, -1};
    if (panel) {
        const Page& there  = document.pages[to];
        const int   next   = !out && down ? panelSize(here, text + size) : 0;   // the panel it goes below
        const int   before = out ? (down ? 0 : int(there.texts.size())) : down ? text + size + next : above;
        const int   at     = out ? panelPlace(there, before) : down ? text + next : above;
        return moveText(document, page, text, to, before) ? std::pair{to, at} : std::pair{-1, -1};
    }
    const int at = !out ? (down ? text + 1 : text - 1) : down ? 0 : int(document.pages[to].texts.size());
    // moveText() counts where it lands among the texts as they are, this one still in its place.
    if (!moveText(document, page, text, to, !out && down ? text + 2 : at))
        return {-1, -1};
    return {to, at};
}

QByteArray write(const Document& document)
{
    const QString head = QStringLiteral("<script xmlns=\"%1\"").arg(k_namespace);
    const QString hang(head.indexOf(u' ') + 1, u' ');   // the root's attributes one under another
    Writer        w;
    w.lines << QStringLiteral("<?xml version=\"1.0\" encoding=\"UTF-8\"?>") << head
            << hang + QStringLiteral("xmlns:xsi=\"%1\"").arg(k_xsi)
            << hang + QStringLiteral("xsi:schemaLocation=\"%1 %2\"").arg(k_namespace, k_schemaUrl);
    if (const QString chapter = attributesOf(document.chapter, k_scriptKeys); !chapter.isEmpty())
        w.lines << hang + chapter.mid(1);
    w.lines.last() += u'>';
    w.notes(1, document.chapter);
    for (const Character& c : document.characters)
        w.element(1, k_characterElement,
                  attributesOf({{Entry::Kind::Pair, QString(k_name), c.name}, {Entry::Kind::Pair, QString(k_line), c.line}, {Entry::Kind::Pair, QString(k_fill), c.fill}}, k_characterKeys),
                  {}, {});
    for (const Page& page : document.pages) {
        w.lines << QString();
        const QString attributes = attributesOf(page.meta, k_pageKeys);
        QList<const Text*> texts;
        for (const Text& t : page.texts)   // one with nothing to write would read back as none
            if (t.panel || !attributesOf(t.meta, k_textKeys).isEmpty() || !commentsOf(t.meta).isEmpty()
                || !t.text.isEmpty())
                texts << &t;
        if (texts.isEmpty() && commentsOf(page.meta).isEmpty()) {
            w.lines << QString(k_indent, u' ') + u'<' + k_pageElement + attributes + QStringLiteral("/>");
            continue;
        }
        w.lines << QString(k_indent, u' ') + u'<' + k_pageElement + attributes + u'>';
        w.notes(2, page.meta);
        for (const Text* t : std::as_const(texts))
            w.element(2, t->panel ? k_panelElement : k_textElement,
                      attributesOf(t->meta, t->panel ? k_panelKeys : k_textKeys), t->meta, t->text, t->scene);
        w.lines << QString(k_indent, u' ') + QStringLiteral("</") + k_pageElement + u'>';
    }
    w.lines << QStringLiteral("</script>") << QString();   // the file ends with its last line's newline
    return w.lines.join(u'\n').toUtf8();
}

}  // namespace Script
