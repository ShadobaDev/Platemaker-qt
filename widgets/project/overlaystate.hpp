#ifndef OVERLAYSTATE_HPP
#define OVERLAYSTATE_HPP

#include <vector>

#include <platemaker/models/strip_overlay.hpp>

#include "composition.hpp"

/**
 * \brief A project's text & bubbles, whole — the strip editor's half of the document: the overlays, their
 *        compositions and the groups they are gathered in.
 *
 * The two halves travel together and are never split from each other: the overlay says *which*
 * file renders, its composition says what that file contains, and restoring one without the other would
 * leave the strip showing text the render does not bake.
 *
 * Typed rather than serialised, unlike the project-scope snapshot next door. That one is JSON because
 * the library owns its format and hands it over as a string; this one is ours at both ends, so there is
 * nothing to be gained by turning it into text and back.
 */
struct OverlayState
{
    std::vector<Platemaker::Models::StripOverlay> overlays;     //!< The strip's overlays, in the order they are drawn.
    Composition::Map                              compositions;    //!< The compositions of those overlays, keyed by `StripOverlay::uid`.
    std::vector<Platemaker::Models::OverlayGroup> groups;          //!< The groups the overlays name.

    /**
     * \brief Compares two overlay states for equality.
     * \param o The other overlay state to compare with.
     * \return True if the overlay states are equal, false otherwise.
     */
    [[nodiscard]] bool operator==(const OverlayState& o) const
    {
        return overlays == o.overlays && compositions == o.compositions && groups == o.groups;
    }
    /**
     * \brief Compares two overlay states for inequality.
     * \param o The other overlay state to compare with.
     * \return True if the overlay states are not equal, false otherwise.
     */
    [[nodiscard]] bool operator!=(const OverlayState& o) const { return !(*this == o); }
};

#endif // OVERLAYSTATE_HPP
