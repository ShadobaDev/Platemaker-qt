#ifndef STRIPEDIT_CENSORTOOLOPTIONS_HPP
#define STRIPEDIT_CENSORTOOLOPTIONS_HPP

#include <QWidget>

#include "composition.hpp"

namespace StripEdit {

class CensorEditor;
class ShapeEditor;

/**
 * \brief Options for the Censor tool: **what the next censor will be** — its shape, from the balloon's tiles drawn
 *        with no tail, and its effect (CensorEditor). It describes an object that does not exist yet, so it emits
 *        nothing; prototype() is read when a censor is placed.
 */
class CensorToolOptions : public QWidget
{
    Q_OBJECT

public:
    explicit CensorToolOptions(QWidget* parent = nullptr);

    //! A censor of the shape and effect picked, at the default object size (the placement resizes it).
    [[nodiscard]] Composition prototype() const;

private:
    ShapeEditor*  m_shape  = nullptr;
    CensorEditor* m_effect = nullptr;
};

}  // namespace StripEdit

#endif // STRIPEDIT_CENSORTOOLOPTIONS_HPP
