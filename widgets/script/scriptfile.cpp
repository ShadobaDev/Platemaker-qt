#include "scriptfile.hpp"

#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>
#include <QStringList>

#include <algorithm>

namespace Script {

namespace {

//! @p bytes as the lines of a text: in the encoding its BOM says (UTF-8, UTF-16 or UTF-32), UTF-8 without one; split
//! at every line ending an editor writes (LF, CRLF, a lone CR).
QStringList linesOf(const QByteArray& bytes)
{
    QStringDecoder decode(QStringConverter::encodingForData(bytes).value_or(QStringConverter::Utf8));
    QString        text = decode(bytes);   // the BOM is not text
    text.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    text.replace(u'\r', u'\n');
    return text.split(u'\n');
}

constexpr int k_pageHashes = 5;   //!< The fewest `#` that make a page separator.
constexpr int k_textDashes = 3;   //!< The fewest `-` between the `+` of a text separator.

//! A comment's brackets: around it on its line, or alone after the prefix on the lines that open and close one of
//! several lines.
constexpr QLatin1StringView k_openComment("[["), k_closeComment("]]");

//! What a line is, before the block it stands in says what it means.
enum class Line { Blank, PageSeparator, TextSeparator, ChapterMeta, PageMeta, TextMeta, Other };

//! Where the reader is: the chapter's own lines, a page-box's, a text-box's.
enum class Where { Chapter, Page, Text };

bool isTextSeparator(const QString& line)
{
    if (line.size() < k_textDashes + 2 || !line.startsWith(u'+') || !line.endsWith(u'+'))
        return false;
    for (qsizetype i = 1; i + 1 < line.size(); ++i)
        if (line[i] != u'-')
            return false;
    return true;
}

Line kindOf(const QString& line)
{
    if (line.trimmed().isEmpty())
        return Line::Blank;
    QString bare = line;   // trailing spaces are nobody's: "## file: p004.png  "
    while (bare.back().isSpace())
        bare.chop(1);
    qsizetype hashes = 0;
    while (hashes < bare.size() && bare[hashes] == u'#')
        ++hashes;
    if (hashes >= k_pageHashes && hashes == bare.size())
        return Line::PageSeparator;
    if (hashes == 1)
        return Line::ChapterMeta;
    if (hashes == 2)
        return Line::PageMeta;
    if (hashes > 0)
        return Line::Other;
    if (bare.startsWith(u'+'))
        return isTextSeparator(bare) ? Line::TextSeparator : Line::TextMeta;
    return Line::Other;
}

//! The metadata lines a block of @p where holds, and how many characters their prefix is.
Line metaOf(Where where)
{
    return where == Where::Chapter ? Line::ChapterMeta : where == Where::Page ? Line::PageMeta : Line::TextMeta;
}

qsizetype prefixOf(Line meta)
{
    return meta == Line::PageMeta ? 2 : 1;
}

bool isKnown(const QString& lowerKey)
{
    for (const QLatin1StringView k : {k_chapter, k_page, k_file, k_pageId, k_id, k_speaker, k_script})
        if (lowerKey == k)
            return true;
    return false;
}

//! @p rest, a metadata line without its prefix, as an entry.
Entry entryOf(const QString& rest)
{
    constexpr qsizetype k_brackets = k_openComment.size();
    if (rest.size() >= 2 * k_brackets && rest.startsWith(k_openComment) && rest.endsWith(k_closeComment))
        return {Entry::Kind::Comment, {}, rest.mid(k_brackets, rest.size() - 2 * k_brackets).trimmed()};
    static const QRegularExpression pair(QStringLiteral("^([A-Za-z][A-Za-z0-9_-]*)\\s*:\\s*(.*)$"));
    if (const QRegularExpressionMatch m = pair.match(rest); m.hasMatch()) {
        const QString key = m.captured(1);
        return {Entry::Kind::Pair, isKnown(key.toLower()) ? key.toLower() : key, m.captured(2).trimmed()};
    }
    return {Entry::Kind::Note, {}, rest};
}

bool isSeparator(Line kind)
{
    return kind == Line::PageSeparator || kind == Line::TextSeparator;
}

//! @p value as an id: hex digits only (no sign, no `0x`), a positive number that fits; none otherwise.
ElementId idFrom(const QString& value)
{
    for (const QChar c : value)
        if (!c.isDigit() && !(c.toLower() >= u'a' && c.toLower() <= u'f'))
            return {};
    bool         ok = false;
    const qint64 v  = value.toLongLong(&ok, 16);
    return ok && v > 0 ? ElementId(v) : ElementId();
}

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
    return idFrom(valueOf(text.meta, k_id));
}

QString idValue(ElementId id)
{
    return QString::number(id.value(), 16);
}

Reading read(const QByteArray& bytes)
{
    const QStringList lines = linesOf(bytes);

    Reading   out;
    Document& doc     = out.document;
    Where     where   = Where::Chapter;
    bool      inBlock = true;    // the chapter's lines are the file's first: a block of their own
    bool      inText  = false;   // a text-box is open, its lines in body
    int       commentLine = 0;   // the line of an open comment's `[[`, its lines in comment; 0 when none is
    QStringList   body, comment;
    QSet<QString> blockKeys;     // the known keys of the block being read
    QSet<ElementId> ids;         // as numbers: `7F` and `07f` are one id
    QSet<QString>   pageIds;     // in lower case

    const auto block = [&]() -> Entries& {
        return where == Where::Chapter ? doc.chapter
             : where == Where::Page    ? doc.pages.last().meta
                                       : doc.pages.last().texts.last().meta;
    };
    const auto closeText = [&] {
        if (!inText)
            return;
        while (!body.isEmpty() && body.first().trimmed().isEmpty())
            body.removeFirst();
        while (!body.isEmpty() && body.last().trimmed().isEmpty())
            body.removeLast();
        Text& t = doc.pages.last().texts.last();
        t.text  = body.join(u'\n');
        body.clear();
        inText = false;
        if (t.meta.isEmpty() && t.text.isEmpty())
            doc.pages.last().texts.removeLast();
    };
    const auto openText = [&] {
        if (doc.pages.isEmpty())
            doc.pages.append(Page{});   // text before any page separator: a first, free page-box
        doc.pages.last().texts.append(Text{});
        inText = true;
        where  = Where::Text;
    };
    const auto problem = [&out](int line, Problem::Kind kind) { out.problems.append({line, kind}); };
    const auto closeComment = [&] {
        while (!comment.isEmpty() && comment.first().trimmed().isEmpty())
            comment.removeFirst();
        while (!comment.isEmpty() && comment.last().trimmed().isEmpty())
            comment.removeLast();
        block().last().value = comment.join(u'\n');
        comment.clear();
        commentLine = 0;
    };

    for (qsizetype i = 0; i < lines.size(); ++i) {
        const int line = int(i) + 1;
        const QString& text = lines[i];
        const Line     kind = kindOf(text);

        if (commentLine != 0) {
            if (kind == metaOf(where) && text.mid(prefixOf(kind)).trimmed() == k_closeComment) {
                closeComment();
                continue;
            }
            if (!isSeparator(kind)) {
                comment.append(text);
                continue;
            }
            problem(commentLine, Problem::Kind::UnclosedComment);
            closeComment();
        }

        if (isSeparator(kind)) {
            // Glued to text on both sides, as a line of it would be; under it, its own metadata would mean a box.
            const bool textAbove = inText && !body.isEmpty() && !body.last().trimmed().isEmpty();
            const Line below     = i + 1 < lines.size() ? kindOf(lines[i + 1]) : Line::Blank;
            const Line ownMeta   = kind == Line::PageSeparator ? Line::PageMeta : Line::TextMeta;
            if (textAbove && below != Line::Blank && below != ownMeta && !isSeparator(below))
                problem(line, Problem::Kind::SeparatorInText);
            closeText();
            if (kind == Line::PageSeparator) {
                doc.pages.append(Page{});
                where = Where::Page;
            } else {
                openText();
            }
            inBlock = true;
            blockKeys.clear();
            continue;
        }
        if (inBlock) {
            if (kind == Line::Blank) {
                inBlock = false;
                continue;
            }
            if (kind == metaOf(where)) {
                const QString rest = text.mid(prefixOf(kind)).trimmed();
                if (rest == k_openComment) {
                    block().append({Entry::Kind::Comment, {}, {}});
                    commentLine = line;
                    continue;
                }
                const Entry e = entryOf(rest);
                if (e.kind == Entry::Kind::Pair && isKnown(e.key)) {
                    if (blockKeys.contains(e.key)) {
                        problem(line, Problem::Kind::DuplicateKey);
                    } else if (e.key == k_id) {
                        const ElementId id = idFrom(e.value);
                        if (!id)
                            problem(line, Problem::Kind::NotAnId);
                        else if (ids.contains(id))
                            problem(line, Problem::Kind::DuplicateId);
                        ids.insert(id);
                    } else if (e.key == k_pageId) {
                        if (pageIds.contains(e.value.toLower()))
                            problem(line, Problem::Kind::DuplicatePageId);
                        pageIds.insert(e.value.toLower());
                    }
                    blockKeys.insert(e.key);
                }
                block().append(e);
                continue;
            }
            inBlock = false;
            if (kind == Line::ChapterMeta || kind == Line::PageMeta || kind == Line::TextMeta)
                problem(line, Problem::Kind::MisplacedMetadata);
        }
        if (!inText) {
            if (kind == Line::Blank)
                continue;   // between text-boxes
            openText();
        }
        body.append(text.startsWith(k_textEscape) ? text.mid(k_textEscape.size()) : text);
    }
    if (commentLine != 0) {
        problem(commentLine, Problem::Kind::UnclosedComment);
        closeComment();
    }
    closeText();
    return out;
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

bool moveText(Document& document, int page, int text, int toPage, int before)
{
    const int pages = int(document.pages.size());
    if (page < 0 || page >= pages || toPage < 0 || toPage >= pages)
        return false;
    if (page == toPage)
        return moveBefore(document.pages[page].texts, text, before);
    QList<Text>& from = document.pages[page].texts;
    QList<Text>& to   = document.pages[toPage].texts;
    if (text < 0 || text >= from.size() || before < 0 || before > to.size())
        return false;
    to.insert(before, from.takeAt(text));
    return true;
}

std::pair<int, int> stepText(Document& document, int page, int text, bool down)
{
    if (page < 0 || page >= document.pages.size() || text < 0 || text >= document.pages[page].texts.size())
        return {-1, -1};
    const bool out = down ? text + 1 == document.pages[page].texts.size() : text == 0;
    const int  to  = out ? (down ? page + 1 : page - 1) : page;
    if (to < 0 || to >= document.pages.size())
        return {-1, -1};
    const int at = !out ? (down ? text + 1 : text - 1) : down ? 0 : int(document.pages[to].texts.size());
    // moveText() counts where it lands among the texts as they are, this one still in its place.
    if (!moveText(document, page, text, to, !out && down ? text + 2 : at))
        return {-1, -1};
    return {to, at};
}

bool divisible(const Document& document)
{
    bool broken = false;
    for (const Page& page : document.pages) {
        if (page.texts.size() > 1)
            return false;
        for (const Text& t : page.texts) {
            if (!t.meta.isEmpty())
                return false;
            broken = broken || t.text.contains(u'\n');
        }
    }
    return broken;
}

void divide(Document& document, Division how)
{
    if (how == Division::Whole)
        return;
    for (Page& page : document.pages) {
        QList<Text> parts;
        for (const Text& t : std::as_const(page.texts)) {
            QStringList pieces;
            if (how == Division::EachLine) {
                pieces = t.text.split(u'\n');
            } else {
                QStringList paragraph;
                for (const QString& line : t.text.split(u'\n')) {
                    if (line.trimmed().isEmpty()) {
                        pieces << paragraph.join(u'\n');
                        paragraph.clear();
                    } else {
                        paragraph << line;
                    }
                }
                pieces << paragraph.join(u'\n');
            }
            for (const QString& piece : std::as_const(pieces))
                if (!piece.trimmed().isEmpty())
                    parts.append({t.meta, piece});
        }
        page.texts = parts;
    }
}

QByteArray asText(const QByteArray& bytes, const QList<int>& lines)
{
    QStringList out = linesOf(bytes);   // numbered as read() numbers them
    for (const int line : lines)
        if (line >= 1 && line <= out.size())
            out[line - 1].prepend(k_textEscape);
    return out.join(u'\n').toUtf8();
}

QByteArray write(const Document& document)
{
    QStringList out;
    const auto meta = [&out](const Entries& entries, QLatin1StringView prefix) {
        for (const Entry& e : entries) {
            if (e.kind == Entry::Kind::Comment && e.value.contains(u'\n')) {
                out << QString(prefix + u' ' + k_openComment) << e.value.split(u'\n')
                    << QString(prefix + u' ' + k_closeComment);
                continue;
            }
            const QString content = e.kind == Entry::Kind::Comment ? QStringLiteral("[[%1]]").arg(e.value)
                                  : e.kind == Entry::Kind::Note    ? e.value
                                  : e.value.isEmpty()              ? e.key + u':'
                                                                   : e.key + QStringLiteral(": ") + e.value;
            out << (content.isEmpty() ? QString(prefix) : prefix + u' ' + content);
        }
    };

    meta(document.chapter, QLatin1StringView("#"));
    if (!document.chapter.isEmpty())
        out << QString();
    for (const Page& page : document.pages) {
        out << QString(k_separatorWidth, u'#');
        meta(page.meta, QLatin1StringView("##"));
        out << QString();
        for (const Text& t : page.texts) {
            if (t.meta.isEmpty() && t.text.isEmpty())
                continue;
            out << u'+' + QString(k_separatorWidth - 2, u'-') + u'+';
            meta(t.meta, QLatin1StringView("+"));
            out << QString();
            if (t.text.isEmpty())
                continue;
            for (const QString& line : t.text.split(u'\n'))
                out << (isSeparator(kindOf(line)) || line.startsWith(k_textEscape) ? QString(k_textEscape) + line : line);
            out << QString();
        }
    }
    return out.join(u'\n').toUtf8();   // every block ends with its blank line: the file with its last newline
}

}  // namespace Script
