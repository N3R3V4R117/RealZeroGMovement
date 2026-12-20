#pragma once

#include "flight.hpp"

namespace rzg {
// The orbit is relative to the pilot, never a second world-space heading.
// The camera and its collision sweep use this lens. The player, movement
// and save data keep using Flight::view, including any roll while looking.
struct FreeOrbit {
    std::optional<Pose> offset{};

    void reset() { offset.reset(); }

    void step(bool active, Axes& axes, float dt, float speed) {
        if (!active || !axes.valid() || !std::isfinite(dt) || !std::isfinite(speed) || speed<=0)
            return reset();
        const float radians=std::clamp(dt,0.f,.1f)*speed;
        const auto next=turnView(offset.value_or(Pose{}),axes.lookRight*radians,axes.lookUp*radians,0);
        if (!next.valid()) return reset();
        offset=next;
        axes.lookRight=axes.lookUp=0;
    }

    std::optional<Pose> lens(const Pose& flight) const {
        if (!offset || !flight.valid()) return {};
        const auto view=rebase(flight,{},*offset);
        if (!view.valid()) return {};
        return view;
    }
};
}
