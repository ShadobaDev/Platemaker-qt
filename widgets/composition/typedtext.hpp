/**
 * \file typedtext.hpp
 * \brief The text a text field holds, as typed: what the script editor and the lettering's text box store.
 */

#ifndef TYPEDTEXT_HPP
#define TYPEDTEXT_HPP

#include <QString>
#include <QTextDocument>

/**
 * \brief What @p document holds, as typed.
 *
 * QTextDocument::toPlainText() turns a no-break space into a plain one, which would undo the author's choice to keep
 * two words on one line. Only its line breaks are made line feeds.
 */
[[nodiscard]] inline QString typedText(const QTextDocument& document)
{
    QString text = document.toRawText();
    text.replace(QChar::ParagraphSeparator, QLatin1Char('\n'));
    text.replace(QChar::LineSeparator, QLatin1Char('\n'));
    return text;
}

#endif  // TYPEDTEXT_HPP
