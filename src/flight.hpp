#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <numbers>
#include <optional>

namespace rzg {
constexpr float pi = std::numbers::pi_v<float>;
constexpr float degrees = pi / 180.f;

struct Vec {
    float x{}, y{}, z{};
    Vec operator+(Vec b) const { return {x+b.x, y+b.y, z+b.z}; }
    Vec operator-(Vec b) const { return {x-b.x, y-b.y, z-b.z}; }
    Vec operator*(float s) const { return {x*s, y*s, z*s}; }
    float dot(Vec b) const { return x*b.x + y*b.y + z*b.z; }
    Vec cross(Vec b) const { return {y*b.z-z*b.y,z*b.x-x*b.z,x*b.y-y*b.x}; }
    Vec unit() const { return *this * (1.f/std::sqrt(dot(*this))); }
    bool finite() const { return std::isfinite(x) && std::isfinite(y) && std::isfinite(z); }
};

struct Pose {
    Vec right{1,0,0}, forward{0,1,0}, up{0,0,1}, position{};
    float scale{1};
    Vec world(Vec v) const { return right*v.x + forward*v.y + up*v.z; }
    Vec local(Vec v) const { return {right.dot(v), forward.dot(v), up.dot(v)}; }
    bool valid() const {
        const auto unit = [](Vec v) { return std::abs(v.dot(v)-1.f) < .015f; };
        return unit(right) && unit(forward) && unit(up) &&
            std::abs(right.dot(forward)) < .015f && std::abs(right.dot(up)) < .015f &&
            std::abs(forward.dot(up)) < .015f && right.cross(forward).dot(up) > .975f &&
            position.finite() && scale > 0 && scale < 10;
    }
};

struct Sightline {
    Vec right;
    float elevation;
};

// Use the view's horizontal heading independently of the body's yaw. The
// player can strafe or look back over a shoulder without reversing the bank.
inline std::optional<Sightline> sightline(const Pose& view) {
    if (!view.valid()) return {};
    const auto f = view.forward;
    const float horizontal = std::hypot(f.x, f.y);
    const float elevation = std::atan2(f.z, horizontal);
    if (horizontal > .001f) return Sightline{{f.y/horizontal, -f.x/horizontal, 0}, elevation};
    // Looking vertically, the horizontal projection of forward is undefined.
    const auto r = view.right;
    const float length = std::hypot(r.x, r.y);
    if (length < .99f) return {};
    return Sightline{{r.x/length, r.y/length, 0}, elevation};
}

struct FlightMode {
    bool normalMode{};
    float normalPitch{};
    static constexpr float minPitch=-77.f*degrees;
    static constexpr float maxPitch=81.f*degrees;
};

struct Settings {
    float speed{90 * degrees};
    float deadzone{.12f};
    float eyeHeight{1.67016f};
    float bodyPivot{.92f};
    bool invertRoll{}, swapStrafe{}, pitchBody{true}, verticalThrusters{true};
    float rollDriftSeconds{.18f};
};

struct Axes {
    Vec move;
    float lookRight{}, lookUp{};
    bool valid() const {
        return move.finite() && std::abs(move.x) <= 1.01f && std::abs(move.y) <= 1.01f &&
            std::abs(move.z) <= 1.01f && std::isfinite(lookRight) && std::isfinite(lookUp);
    }
};
static_assert(sizeof(Axes) == 5 * sizeof(float));

struct Session {
    std::uintptr_t actor{}, cell{}, controller{};
    bool operator==(const Session&) const = default;
};

// Integrate the stick in the pilot's own axes. One axis-angle exponential
// handles simultaneous input without choosing an Euler rotation order.
// No horizon, pole test or inverse trigonometry enters the integration.
inline Pose turnView(Pose p, float right, float up, float roll) {
    const Vec spin{up,roll,-right};
    const float angle=std::sqrt(spin.dot(spin));
    if (angle==0) return p;
    const Vec axis=spin*(1.f/angle);
    const float c=std::cos(angle), s=std::sin(angle);
    const auto turn=[&](Vec v) {
        return p.world(v*c + axis.cross(v)*s + axis*(axis.dot(v)*(1-c)));
    };
    const Vec forward=turn({0,1,0}).unit();
    const Vec r=forward.cross(turn({0,0,1})).unit();
    p.forward=forward;
    p.right=r;
    p.up=r.cross(forward);
    return p;
}

inline Pose pivoted(Pose pose,const Pose& target,float height) {
    pose.position=pose.position+(pose.up-target.up)*(height*pose.scale);
    pose.right=target.right;
    pose.forward=target.forward;
    pose.up=target.up;
    return pose;
}

// Apply from->to in a host basis, including an EVA render-space basis.
inline Pose rebase(Pose host, const Pose& from, const Pose& to) {
    const auto turn=[&](Vec axis) { return host.world(from.local(axis)); };
    const auto right=turn(to.right), forward=turn(to.forward), up=turn(to.up);
    host.right=right;
    host.forward=forward;
    host.up=up;
    return host;
}

inline float bankOf(const Pose& view) {
    const auto line=sightline(view);
    return line ? std::atan2(view.up.dot(line->right),view.right.dot(line->right)) : 0.f;
}

// The game still orbits the player and resolves camera collision. Give it
// bounded rates toward the visible heading. Native pitch stops affect only
// this follower. The displayed orientation never reads its angles back.
inline void trackNative(Axes& axes, const Pose& scene, const Pose& view, float radians) {
    axes.lookRight=axes.lookUp=0;
    const auto source=sightline(scene);
    if (!source || radians<.00001f) return;
    const Vec f=view.forward, r=source->right;
    const float horizontal=std::hypot(f.x,f.y);
    const float yaw=horizontal<.01f ? 0.f : std::atan2(f.dot(r),f.dot({-r.y,r.x,0}));
    const float pitch=std::clamp(std::atan2(f.z,horizontal),FlightMode::minPitch,FlightMode::maxPitch);
    const auto rate=[&](float error) {
        return std::abs(error)<.0001f ? 0.f : std::clamp(.62f*error/radians,-8.f,8.f);
    };
    axes.lookRight=rate(yaw);
    axes.lookUp=rate(pitch-source->elevation);
}

// Player movement uses a horizontal heading and an explicit vertical
// component. The native controller only supplies its own pitch for zero Z.
// Subtracting the camera pitch here would undo an upwards thrust command.
inline Vec thrust(const Pose& view, Vec input, float yaw, bool pitched) {
    const Vec world=view.world(input);
    const float c=std::cos(yaw), s=std::sin(yaw);
    Vec v{c*world.x-s*world.y, s*world.x+c*world.y, world.z};
    // Avoid selecting the game's automatic pitch when the pilot has just
    // crossed level but the engine still has a tilted view. Keep idle exact.
    if (pitched && v.z==0 && v.y!=0) v.z=1.e-5f*v.y;
    const auto peak=std::max({1.f,std::abs(v.x),std::abs(v.y),std::abs(v.z)});
    return v*(1.f/peak);
}

// Native first-person look drives the arm animation. Pass only deliberate
// input, expressed in the unbanked frame. A stale or independently animated
// camera must never create additional stick input, even at a pitch stop.
inline void firstLook(Axes& axes, const Pose& before) {
    const float bank=bankOf(before);
    const float c=std::cos(bank), s=std::sin(bank);
    const float x=axes.lookRight, y=axes.lookUp;
    axes.lookRight=c*x+s*y;
    axes.lookUp=c*y-s*x;
}

enum class SideJet : std::uint8_t { none, left, right };

// Angular momentum only. A relaxing stick can cross several intermediate
// positions before centering, so let the roll slow smoothly down to the
// current command. A stronger or opposite command always wins immediately.
struct RollDrift {
    float rate{}, remaining{};

    float step(float command,float dt,float duration) {
        if (!(duration>0) || !std::isfinite(duration)) {
            *this={};
            return command*dt;
        }
        if (dt<=0) return 0;
        if (command!=0 && std::signbit(rate)!=std::signbit(command)) *this={};
        if (std::abs(command)>=std::abs(rate)) {
            rate=command;
            // Small taps need fine control. Limit a tap's extra rotation
            // to the angle driven during the tap itself.
            remaining=command==0 ? 0.f : std::min(duration,remaining+3.f*dt);
            return command*dt;
        }
        // Integrate rate * (1 - t / remaining)^2 exactly, ending at the
        // commanded speed even when that occurs partway through a frame.
        const float until=remaining*(1.f-std::sqrt(command/rate));
        const float t=std::min(dt,until);
        const float k=t/remaining;
        const float angle=rate*t*(1.f-k+k*k/3.f);
        if (t>=until) {
            rate=command;
            remaining=command==0 ? 0.f : duration;
        } else {
            rate*=(1.f-k)*(1.f-k);
            remaining-=t;
        }
        return angle+command*(dt-t);
    }
};

struct Flight {
    Session owner{};
    Pose view{};
    SideJet sideJet{};
    Vec localStrafe{};
    FlightMode mode{};
    RollDrift drift{};
    bool tiltedLock{};
    void reset() { *this = {}; }
    void stopDrift() { drift={}; }

    // Normal strafing also serves as angle lock. Only a tilted local
    // horizon keeps the weapon rotation after switching back. Recover
    // that horizon from an existing save without changing its format.
    void recoverLock() {
        const auto up=turnView(view,0,-mode.normalPitch,0).up;
        const auto delta=up-Vec{0,0,1};
        tiltedLock=mode.normalMode && delta.dot(delta)>1.e-8f;
    }
    bool rotatesWeapons() const { return !mode.normalMode || tiltedLock; }

    void switchMode() {
        stopDrift();
        mode={!mode.normalMode,0.f};
        recoverLock();
    }

    // The current screen up becomes the local vertical. Restore that
    // horizon before yaw, then apply elevation in the new direction.
    void normalLook(float yaw,float pitch) {
        const float before=mode.normalPitch;
        const float after=std::clamp(before+pitch,FlightMode::minPitch,FlightMode::maxPitch);
        if (yaw==0) view=turnView(view,0,after-before,0);
        else {
            view=turnView(view,0,-before,0);
            view=turnView(view,yaw,0,0);
            view=turnView(view,0,after,0);
        }
        mode.normalPitch=after;
    }

    bool step(Session current, Axes& axes, float seconds, bool modifier, bool level, const Settings& settings,
              const Pose& scene, float lookSpeed, bool first=false, float yaw=0.f) {
        if (!current.actor || !current.cell || !current.controller || !axes.valid() || !scene.valid() ||
            !std::isfinite(yaw) || !std::isfinite(seconds) || !std::isfinite(lookSpeed) || lookSpeed<=0) {
            reset();
            return false;
        }
        if (owner != current) {
            stopDrift();
            tiltedLock=false;
            view = {scene.right,scene.forward,scene.up};
            owner = current;
            // A fresh flight starts upright with normal strafing. Count any
            // existing look pitch against the normal limits so looking up
            // on entry does not make forward tilt the new vertical.
            // The restore path already assigned owner and the saved mode.
            const float pitch=std::atan2(view.forward.z,std::hypot(view.forward.x,view.forward.y));
            mode={true,std::clamp(pitch,FlightMode::minPitch,FlightMode::maxPitch)};
        }
        const float dt=std::clamp(seconds,0.f,.1f);
        float roll=0, drivenRoll=0;
        const bool strafe = mode.normalMode || (modifier != settings.swapStrafe);
        if (strafe || level) stopDrift();
        if (!mode.normalMode && strafe && modifier && settings.verticalThrusters) {
            axes.move.z = std::clamp(axes.move.z + axes.move.y, -1.f, 1.f);
            axes.move.y = 0;
        } else if (!strafe) {
            const float input = std::clamp(axes.move.x, -1.f, 1.f);
            const float magnitude = std::max(0.f, std::abs(input) - settings.deadzone) / (1.f - settings.deadzone);
            const float rate = std::copysign(magnitude, input) * settings.speed * (settings.invertRoll ? -1.f : 1.f);
            if (!level) {
                drivenRoll=rate*dt;
                roll=drift.step(rate,dt,settings.rollDriftSeconds);
            }
            axes.move.x = 0;
        }
        // The pack graph uses player-local axes. Capture the command after
        // modifiers, before thrust() maps a sideways input into world space.
        // Keep the original stick magnitude and the graph's strict threshold.
        localStrafe=strafe && std::abs(axes.move.x)>.4f ? axes.move : Vec{};
        // Coasting rotates the view without another burst from the pack.
        const float side=strafe ? localStrafe.x : drivenRoll;
        sideJet=side<0 ? SideJet::right : side>0 ? SideJet::left : SideJet::none;
        const float radians=dt*lookSpeed;
        const auto before=view;
        if (mode.normalMode) normalLook(axes.lookRight*radians,axes.lookUp*radians);
        else view=turnView(view,axes.lookRight*radians,axes.lookUp*radians,roll);
        if (!view.valid()) { reset(); return false; }
        if (level && !mode.normalMode) {
            if (const auto line=sightline(view)) {
                view.right=line->right;
                view.up=view.right.cross(view.forward).unit();
                view.right=view.forward.cross(view.up).unit();
                mode.normalPitch=0.f;
            }
        }
        if (mode.normalMode && axes.move.z!=0.f) {
            axes.move.y+=axes.move.z*std::sin(mode.normalPitch);
            axes.move.z*=std::cos(mode.normalPitch);
        }
        axes.move=thrust(view,axes.move,yaw,std::abs(scene.forward.z)>.0001f);
        if (first) firstLook(axes,before);
        else trackNative(axes,scene,view,radians);
        if (!axes.valid()) { reset(); return false; }
        return true;
    }
};
}
