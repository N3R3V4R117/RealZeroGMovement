#pragma once

#include "flight.hpp"

namespace rzg {
// Apply the shortest rotation between two unit directions to all three
// axes. Keep the origin, scale and relative alignment of adjacent rays.
inline void turnAxes(Pose& pose,Vec axis,Vec corrected) {
    // A close contact can be beside or behind the shifted origin.
    // Taking the sum first preserves precision near a half turn.
    const float c=std::clamp(axis.dot(corrected),-1.f,1.f);
    const auto k=axis.cross(c<0 ? axis+corrected : corrected);
    const auto helper=std::abs(axis.z)<.8f ? Vec{0,0,1} : Vec{0,1,0};
    const auto normal=(k.dot(k)>1.e-12f ? k : axis.cross(helper)).unit();
    const auto rotate=[&](Vec v) {
        return v*c+k.cross(v)+normal*(normal.dot(v)*(1.f-c));
    };
    pose.right=rotate(pose.right);
    pose.forward=rotate(pose.forward);
    pose.up=rotate(pose.up);
}

// Two native poses observed on the same frame define the space conversion.
// In EVA, source may be the scene camera and destination its staged copy.
inline Vec mapPoint(const Pose& source,const Pose& destination,Vec point) {
    return destination.position+destination.world(source.local(point-source.position))*
           (destination.scale/source.scale);
}
inline Pose mapPose(const Pose& source,const Pose& destination,const Pose& pose) {
    Pose mapped=rebase(destination,source,pose);
    mapped.position=mapPoint(source,destination,pose.position);
    mapped.scale=pose.scale*(destination.scale/source.scale);
    return mapped;
}

// Starfield submits its standard first-person rig with a zero origin
// and the native pitch in its axes. The other pass uses room coordinates.
inline bool localArmRoot(const Pose& root) {
    return root.position.dot(root.position)<1.e-8f;
}

struct EyePair { Pose arms, camera; };

// The native first-person camera is sampled from the animated arm tree
// after that tree submits its meshes. Keep the two raw poses as a pair.
// Reapply the measured eye offset to the new rig without editing its bones.
inline Pose armEye(const Pose& arms,const Pose& scene,const std::optional<EyePair>& pair,
                   float height) {
    Pose eye=scene;
    if (pair && pair->arms.valid() && pair->camera.valid() &&
        localArmRoot(pair->arms)==localArmRoot(arms)) {
        const auto predicted=mapPose(pair->arms,arms,pair->camera);
        if (predicted.valid()) eye=predicted;
    }
    const auto fallback=arms.position+arms.world({0,-.02516f,height})*arms.scale;
    const auto gap=eye.position-fallback;
    // The origin-pinned arm pass only shares an orientation with the
    // scene eye. Even near the cell origin the two positions are unrelated.
    if (localArmRoot(arms) || !eye.position.finite() || gap.dot(gap)>.64f*arms.scale*arms.scale)
        eye.position=fallback;
    return eye;
}

// Keep the projected head above the player's native foot plane. This is
// a visual translation, shared by all player meshes, effects and the boom.
// Never translate the physics controller, change normal gravity or hide hair.
struct HeadClearance {
    float center{};
    Vec lift{};
};
inline HeadClearance headClearance(const Pose& source,const Pose& target,
                                   Vec relative,float pivotHeight,float scale) {
    const Vec pivot{0,0,pivotHeight};
    const Vec drawn=pivot+target.world(source.local(relative-pivot));
    if (!drawn.finite() || !std::isfinite(scale)) return {};
    const float margin=.34f*std::clamp(scale,.8f,1.25f);
    return {drawn.z,{0,0,std::clamp(margin-drawn.z,0.f,.5f)}};
}

// Preserve the original shoulder offset, including zoom and any shortening
// of the camera boom. Changing only orientation makes the shoulder orbit
// the reticle when the user rolls. Both translations rotate about one pivot.
inline Pose orbit(const Pose& current,const Pose& target,Vec pivot) {
    auto pose=target;
    pose.position=pivot+target.world(current.local(current.position-pivot));
    pose.scale=current.scale;
    return pose;
}
}
