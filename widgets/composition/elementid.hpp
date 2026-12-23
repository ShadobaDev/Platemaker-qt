#ifndef ELEMENTID_HPP
#define ELEMENTID_HPP

#include <QHashFunctions>
#include <QString>
#include <QtGlobal>

/**
 * @file
 * \brief What names one element of a composition (a bubble, a tail, a bridge, words, a picture, a mask, a region
 *        or a hole), and nothing else.
 */

/**
 * \brief An element's identity: unique in its project, kept for the element's whole life, and meaning nothing but
 *        which element it is.
 *
 * An element keeps its id when it moves to another composition (a join, a split), so whatever names it, a selection
 * or a script, still finds it. Its value is random (mint()), so an element can be made anywhere, in a preset, a
 * duplicate or a file from another workspace, without asking a counter; the project keeps ids unique where
 * compositions come in (reissueIds()). Nothing may be derived from the value: a look dealt from an id would change
 * whenever an id is given anew.
 *
 * A type of its own, not an `int`: an id is not a count or a position, and the compiler keeps the two apart. The
 * default is **none** (0), what a words with no seat or a tail that is no bridge holds.
 */
class ElementId
{
public:
    constexpr ElementId() noexcept = default;
    //! The id saved as @p value (toJson()); 0 is none.
    constexpr explicit ElementId(qint64 value) noexcept : m_value(value) {}

    //! What it is saved as; never anything to compute with.
    [[nodiscard]] constexpr qint64 value() const noexcept { return m_value; }
    //! As text: the whole number in hex. What a script binds by, and what an AI assistant is told: many of its clients
    //! read JSON's numbers as doubles, which round a number this long.
    [[nodiscard]] QString toHex() const { return QString::number(m_value, 16); }
    //! @p text (toHex()) as an id: hex digits only (no sign, no `0x`), a positive number that fits; none otherwise.
    [[nodiscard]] static ElementId fromHex(const QString& text);
    [[nodiscard]] constexpr bool   isNull() const noexcept { return m_value == 0; }
    constexpr explicit operator bool() const noexcept { return m_value != 0; }

    friend constexpr bool operator==(ElementId a, ElementId b) noexcept { return a.m_value == b.m_value; }
    friend constexpr bool operator!=(ElementId a, ElementId b) noexcept { return a.m_value != b.m_value; }

    /**
     * \brief A new id: a random positive 63-bit number, never none. Among a hundred thousand elements two alike are
     *        about one chance in a billion, and reissueIds() mends one anyway.
     */
    [[nodiscard]] static ElementId mint();

private:
    qint64 m_value = 0;
};

[[nodiscard]] inline size_t qHash(ElementId id, size_t seed = 0) noexcept
{
    return qHash(id.value(), seed);
}

/**
 * \brief A random 32-bit number from the same source as mint(): what a new element deals its own look from (a tail's
 *        edge stream), so the look is the element's data and not its id.
 */
[[nodiscard]] quint32 mintStream();

/**
 * \brief Starts mint() and mintStream() over from @p seed, so what a test makes is the same every run (the golden
 *        file). The application never calls it: its source is seeded by the system the first time it is used.
 */
void seedElementIds(quint32 seed);

#endif // ELEMENTID_HPP
