#include "elementid.hpp"

#include <QMutex>
#include <QMutexLocker>
#include <QRandomGenerator>

#include <array>
#include <limits>

namespace {

//! How many 32-bit words of the system's randomness seed the source: its whole state, so two sessions do not share
//! one sequence of ids.
constexpr qsizetype k_seedWords = 8;

//! The one source of new ids and streams: seeded by the system, or by a test (seedElementIds()).
struct Source
{
    QMutex           lock;   //!< Minting is not tied to a thread: the generator is not safe to share without it.
    QRandomGenerator random = seeded();

    static QRandomGenerator seeded()
    {
        std::array<quint32, k_seedWords> words{};
        QRandomGenerator::system()->fillRange(words.data(), qsizetype(words.size()));
        return QRandomGenerator(words.data(), qsizetype(words.size()));
    }
};

Source& source()
{
    static Source s;
    return s;
}

}  // namespace

ElementId ElementId::mint()
{
    Source&            s = source();
    const QMutexLocker locked(&s.lock);
    // The sign bit masked off, so the value is positive as a qint64; 0 is none, so drawn again.
    qint64 value = 0;
    while (value == 0)
        value = qint64(s.random.generate64() & quint64(std::numeric_limits<qint64>::max()));
    return ElementId(value);
}

ElementId ElementId::fromHex(const QString& text)
{
    for (const QChar c : text)
        if (!c.isDigit() && !(c.toLower() >= u'a' && c.toLower() <= u'f'))
            return {};
    bool         ok = false;
    const qint64 v  = text.toLongLong(&ok, 16);
    return ok && v > 0 ? ElementId(v) : ElementId();
}

quint32 mintStream()
{
    Source&            s = source();
    const QMutexLocker locked(&s.lock);
    return s.random.generate();
}

void seedElementIds(quint32 seed)
{
    Source&            s = source();
    const QMutexLocker locked(&s.lock);
    s.random.seed(seed);
}
