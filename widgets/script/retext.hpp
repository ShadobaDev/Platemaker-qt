#pragma once

#include <QList>
#include <QString>

#include <utility>

struct TextProperties;

namespace Script {

/**
 * \brief Gives @p t the text @p body, its lettering kept where its characters are: what → does to words whose text
 *        the script changed.
 *
 * The old text and the new are compared character by character (their longest common subsequence). A run keeps the
 * characters of it still there, and what is typed between two of them; it shrinks by what was deleted and goes when
 * nothing of it is left. What is typed at a run's edge is the words' own lettering. tidyRuns() then tidies the result.
 */
void retext(TextProperties& t, const QString& body);

/**
 * \brief Where @p text says what @p other does not: each a span of @p text (where it starts, how long), in order.
 *
 * A word diff, as Meld shows one: words (runs of characters between white space) compared whole by their longest
 * common subsequence, so a word changed by one letter is marked whole; neighbouring words marked are one span, the
 * space between them with them.
 */
[[nodiscard]] QList<std::pair<qsizetype, qsizetype>> changedWords(const QString& text, const QString& other);

}  // namespace Script
