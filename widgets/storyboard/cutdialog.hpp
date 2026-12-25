#pragma once

#include "cutting.hpp"
#include "storyboardstrip.hpp"

#include <QDialog>

class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QSpinBox;

/**
 * \brief *Cut into pages…*: how tall the pages should be and what the drawing program takes, with what comes of it said as
 *        it is set.
 *
 * It cuts a script of its own and says it when accepted; the script given is left alone. The limits and the freedom of the
 * gaps are the author's, whatever the chapter, and are remembered.
 */
class CutDialog : public QDialog
{
    Q_OBJECT
public:
    CutDialog(const Script::Document& script, const Storyboard::Drawing& drawing, QWidget* parent = nullptr);

    //! The script cut, or (removed()) with its cuts taken away.
    [[nodiscard]] const Script::Document& script() const { return m_cut; }
    [[nodiscard]] bool                    removed() const { return m_removed; }

    //! The rules last used, for @p drawing.
    [[nodiscard]] static Storyboard::PageRules savedRules(const Storyboard::Drawing& drawing);

private:
    [[nodiscard]] Storyboard::PageRules rules() const;
    void                                preview();
    void                                save() const;

    const Script::Document    m_script;
    const Storyboard::Drawing m_drawing;
    Script::Document          m_cut;
    bool                      m_removed = false;
    QSpinBox *                m_height, *m_gaps, *m_side;
    QDoubleSpinBox*           m_megapixels;
    QLabel*                   m_says;
    QPushButton*              m_ok;
};
