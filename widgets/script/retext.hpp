#pragma once

#include <QString>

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

}  // namespace Script
