#ifndef STRIPEDIT_PROPERTYGROUPSET_HPP
#define STRIPEDIT_PROPERTYGROUPSET_HPP

#include <QList>
#include <QObject>

#include "properties/propertygroupeditor.hpp"

namespace StripEdit {

class ShapeEditor;
class SkinEditor;
class StyleEditor;
class TextEditor;

/**
 * \brief The four editors of a balloon's look, and the two rules about applying them.
 *
 * Both surfaces that show a balloon's properties own one of these: the panel describing the selected
 * object, and the panel describing what the next object will be. Neither lays the editors out the same
 * way, and neither should — but *collecting* them must be identical, because two rules live there and
 * both are the kind that drifts when written out twice:
 *
 * - **Shape is applied before the tails**, since a tails editor reads the shape to decide whether a tail
 *   is possible at all. Nothing else can collide: no property has two owners.
 * - **The style seed is topped up afterwards.** It belongs to no group precisely so that no editor and
 *   no preset can copy it, which leaves exactly one place responsible for minting one when a bubble
 *   first becomes styled.
 *
 * **Tails are not in the set, because the two surfaces edit different things.** The next object has one
 * tail to set up; an existing balloon has a list, each member of which is an object of its own. So each
 * surface brings its own tails editor and hands it to collect(), which still owns the order.
 *
 * Not a widget. It owns the editors as children of whatever widget hosts them, and hands them out for
 * placement; where they go is the surface's business, and none of them is ever told which surface it
 * ended up in.
 */
class EffectsEditor;
class TextureEditor;

class PropertyGroupSet
{
public:
    //! Builds the four, parented to \p host — which is where they will be laid out.
    explicit PropertyGroupSet(QWidget* host);

    [[nodiscard]] ShapeEditor* shape() const { return m_shape; }
    [[nodiscard]] SkinEditor*  skin()  const { return m_skin; }
    [[nodiscard]] StyleEditor* style() const { return m_style; }
    [[nodiscard]] TextureEditor* texture() const { return m_texture; }
    [[nodiscard]] EffectsEditor* effects() const { return m_effects; }
    [[nodiscard]] TextEditor*  text()  const { return m_text; }

    //! All four, in the order a panel should show them.
    [[nodiscard]] QList<PropertyGroupEditor*> all() const;

    //! Names each editor but the shape's as a part of its own (an accessible name), where the host shows them with no
    //! section round each: their controls' names repeat from one to the next.
    void nameParts() const;

    //! Shows \p a in every editor. Emits nothing, by the editors' own contract.
    void bind(const Composition& a) const;

    /**
     * \brief Writes every group into \p a in the one order that matters, then tops up the seed.
     *
     * \param tails The surface's own tails editor, applied after the shape it reads; none, for a caller
     *              whose subject has no tails to write.
     */
    void collect(Composition& a, const PropertyGroupEditor* tails = nullptr) const;

private:
    ShapeEditor* m_shape = nullptr;
    SkinEditor*  m_skin  = nullptr;
    StyleEditor* m_style = nullptr;
    TextureEditor* m_texture = nullptr;
    EffectsEditor* m_effects = nullptr;
    TextEditor*  m_text  = nullptr;
};

}  // namespace StripEdit

#endif // STRIPEDIT_PROPERTYGROUPSET_HPP
