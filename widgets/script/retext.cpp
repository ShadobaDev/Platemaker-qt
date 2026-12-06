#include "retext.hpp"

#include "composition.hpp"
#include "lcs.hpp"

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
        r.from   = int(first);
        r.length = int(last - first + 1);
        runs.append(r);
    }
    t.body = body;
    t.runs = runs;
    tidyRuns(t);
}

}  // namespace Script
