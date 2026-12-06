#include "retext.hpp"

#include "composition.hpp"

#include <QList>

namespace Script {

namespace {

/**
 * \brief Where each character of @p from stands in @p to, or -1 where it was deleted: the longest common subsequence,
 *        the same characters in the same order.
 *
 * What both share at their start and end is matched first, so an edit costs only the part it touched.
 */
QList<qsizetype> mapping(const QString& from, const QString& to)
{
    const qsizetype  n = from.size(), m = to.size();
    QList<qsizetype> at(n, -1);
    qsizetype        head = 0;
    while (head < n && head < m && from[head] == to[head]) {
        at[head] = head;
        ++head;
    }
    qsizetype tail = 0;
    while (tail < n - head && tail < m - head && from[n - 1 - tail] == to[m - 1 - tail]) {
        at[n - 1 - tail] = m - 1 - tail;
        ++tail;
    }

    // The ceiling: a table of the two middles' sizes, a few hundred characters each in a balloon; a caption rewritten
    // whole at a few thousand costs some MB for a moment. Myers' O((n+m)d) if a longer text is ever compared.
    const qsizetype a = n - head - tail, b = m - head - tail;
    QList<int>      lcs((a + 1) * (b + 1), 0);   // of the middles' suffixes from (i, j)
    const auto      cell = [&](qsizetype i, qsizetype j) -> int& { return lcs[i * (b + 1) + j]; };
    for (qsizetype i = a - 1; i >= 0; --i)
        for (qsizetype j = b - 1; j >= 0; --j)
            cell(i, j) = from[head + i] == to[head + j] ? cell(i + 1, j + 1) + 1 : qMax(cell(i + 1, j), cell(i, j + 1));
    for (qsizetype i = 0, j = 0; i < a && j < b;) {
        if (from[head + i] == to[head + j]) {
            at[head + i] = head + j;
            ++i;
            ++j;
        } else if (cell(i + 1, j) >= cell(i, j + 1)) {
            ++i;
        } else {
            ++j;
        }
    }
    return at;
}

}  // namespace

void retext(TextProperties& t, const QString& body)
{
    const QList<qsizetype> at = mapping(t.body, body);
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
        r.from   = int(first);
        r.length = int(last - first + 1);
        runs.append(r);
    }
    t.body = body;
    t.runs = runs;
    tidyRuns(t);
}

}  // namespace Script
