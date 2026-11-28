#ifndef STRIPEDIT_CENSOREDITOR_HPP
#define STRIPEDIT_CENSOREDITOR_HPP

#include "properties/propertygroupeditor.hpp"

class QComboBox;
class QDoubleSpinBox;
class QFormLayout;
class QPushButton;

namespace StripEdit {

/**
 * \brief A censor's effect (Censor): Solid in a colour, or Pixelate or Blur by a size.
 *
 * Solid's colour is the balloon's fill colour, written here and nowhere else for a censor (its Fill section is not
 * shown). Its shape is the Shape section's. applyTo() writes nothing to a composition that is not a censor.
 */
class CensorEditor : public PropertyGroupEditor
{
    Q_OBJECT

public:
    explicit CensorEditor(QWidget* parent = nullptr);

    [[nodiscard]] PropertyGroup group() const override { return PropertyGroup::Censor; }

    void bind(const Subjects& subjects) override;
    void applyTo(Composition& target) const override;

    //! The effect and size shown, whatever was bound: what the Censor tool's next censor takes.
    [[nodiscard]] const Censor& censor() const { return m_censor; }
    //! Solid's colour shown.
    [[nodiscard]] QColor colour() const { return m_colour; }

private:
    void showRows();   //!< The size for Pixelate and Blur, named for the effect; the colour for Solid.

    QFormLayout*    m_form   = nullptr;
    QComboBox*      m_effect = nullptr;
    QDoubleSpinBox* m_size   = nullptr;
    QPushButton*    m_swatch = nullptr;
    Censor          m_censor;
    QColor          m_colour = Qt::black;
    bool            m_populating = false;
};

}  // namespace StripEdit

#endif // STRIPEDIT_CENSOREDITOR_HPP
