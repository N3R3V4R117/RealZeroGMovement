#pragma once

#include "flight.hpp"

namespace rzg {
// Store the shortest turn from the native view to the displayed one
// once. Recomputing this axis every frame can flip it at a half turn.
struct ViewCorrection {
    Vec spin{};
    float angle{};

    static ViewCorrection between(const Pose& native,const Pose& drawn) {
        const auto x=native.local(drawn.right);
        const auto y=native.local(drawn.forward);
        const auto z=native.local(drawn.up);
        // Extract the quaternion scaled by a stable component. This
        // also works at 180 degrees, where the skew part vanishes.
        const float trace=x.x+y.y+z.z;
        Vec v;
        float w;
        if (trace>0) {
            w=1+trace;
            v={y.z-z.y,z.x-x.z,x.y-y.x};
        } else if (x.x>=y.y && x.x>=z.z) {
            w=y.z-z.y;
            v={1+x.x-y.y-z.z,x.y+y.x,x.z+z.x};
        } else if (y.y>=z.z) {
            w=z.x-x.z;
            v={x.y+y.x,1+y.y-x.x-z.z,y.z+z.y};
        } else {
            w=x.y-y.x;
            v={x.z+z.x,y.z+z.y,1+z.z-x.x-y.y};
        }
        const float size=std::sqrt(v.dot(v));
        if (size<1.e-7f) return {};
        const float angle=2.f*std::atan2(size,std::abs(w));
        return {v*((w < -1.e-6f ? -angle : angle)/size),angle};
    }

    Pose apply(const Pose& native,float remaining) const {
        const auto s=spin*remaining;
        return turnView(native,-s.z,s.x,s.y);
    }
};

struct GravityReturn {
    ViewCorrection body,lens;
    float duration{},elapsed{};
    // With PitchBody=0 the visible body omits pitch. Preserve the
    // independent flight direction for a mid-turn return to zero G.
    std::optional<ViewCorrection> heading{};

    static GravityReturn start(const Pose& native,const Pose& bodyView,const Pose& lensView) {
        const auto body=ViewCorrection::between(native,bodyView);
        const auto lens=ViewCorrection::between(native,lensView);
        const float angle=std::max(body.angle,lens.angle);
        // Skip imperceptible tracking error. A quarter roll takes 240 ms
        // and a full inversion takes 340 ms, independent of frame rate.
        const float seconds=angle<.1f*degrees ? 0.f : .14f+.20f*angle/pi;
        return {body,lens,seconds,0};
    }

    float remaining() const {
        if (!(elapsed<duration)) return 0.f;
        const float t=elapsed/duration;
        return 1.f-t*t*(3.f-2.f*t);
    }
};
}
