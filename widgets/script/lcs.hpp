#pragma once

#include <QList>
#include <QtGlobal>

namespace Script {

/**
 * \brief Where each item of @p from stands in @p to, or -1 where it has no counterpart: their longest common
 *        subsequence, the same items in the same order. @p Sequence is a QString (characters) or a QList (items
 *        compared with ==).
 *
 * What both share at their start and end is matched first, so an edit costs only the part it touched.
 */
template<class Sequence>
QList<qsizetype> lcs(const Sequence& from, const Sequence& to)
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
    QList<int>      table((a + 1) * (b + 1), 0);   // of the middles' suffixes from (i, j)
    const auto      cell = [&](qsizetype i, qsizetype j) -> int& { return table[i * (b + 1) + j]; };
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

}  // namespace Script
