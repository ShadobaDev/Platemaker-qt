#include "retext.hpp"

#include "composition.hpp"
#include "lcs.hpp"

#include <QRegularExpression>

namespace Script {

void retext(TextProperties& t, const QString& body)
{
    const QList<qsizetype> at = lcs(t.body, body);
    QList<TextRun>         runs;
    for (TextRun r : std::as_const(t.runs)) {
        qsizetype first = -1, last = -1;   // where its first and last characters still there stand
        for (qsizetype i = r.from; i < r.from + r.length && i < at.size(); ++i) {
            if (at[i] < 0)
                continue;
            if (first < 0)
                first = at[i];
            last = at[i];
        }
        if (first < 0)
            continue;
        // Never half a character: an emoji kept by its first UTF-16 unit only is changed, and the run takes it whole.
        // ponytail: a cluster of several characters (a family emoji, a flag) may still be lettered in part.
        if (first > 0 && body[first].isLowSurrogate() && body[first - 1].isHighSurrogate())
            --first;
        if (last + 1 < body.size() && body[last].isHighSurrogate() && body[last + 1].isLowSurrogate())
            ++last;
        r.from   = int(first);
        r.length = int(last - first + 1);
        runs.append(r);
    }
    t.body = body;
    t.runs = runs;
    tidyRuns(t);
}

QList<std::pair<qsizetype, qsizetype>> changedWords(const QString& text, const QString& other)
{
    static const QRegularExpression word(QStringLiteral("\\S+"));
    QList<std::pair<qsizetype, qsizetype>> where;   // each of the text's words
    const auto words = [&](const QString& s, bool mine) {
        QStringList out;
        for (auto m = word.globalMatch(s); m.hasNext();) {
            const QRegularExpressionMatch w = m.next();
            out << w.captured();
            if (mine)
                where.append({w.capturedStart(), w.capturedLength()});
        }
        return out;
    };
    const QStringList      mine = words(text, true);
    const QList<qsizetype> at   = lcs(mine, words(other, false));
    QList<std::pair<qsizetype, qsizetype>> out;
    for (qsizetype i = 0; i < at.size(); ++i) {
        if (at[i] >= 0)
            continue;
        if (i > 0 && at[i - 1] < 0)   // the one before is marked: one span
            out.last().second = where[i].first + where[i].second - out.last().first;
        else
            out.append(where[i]);
    }
    return out;
}

}  // namespace Script
