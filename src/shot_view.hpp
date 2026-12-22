#pragma once

namespace {
namespace shot {
using Angles=void (*)(const Vec*,float*,float*);
using Location=void* (*)(void*,const Vec*,void*);
using Sight=Vec* (*)(Vec*,const Vec*);
Angles original{};
Location location{};
bool ready{};
Angles patternAngles{};
Location patternLocation{};
bool patternReady{};
Sight sight{};
thread_local bool busy{};
// The two calls belong to the same synchronous request. The direct
// angle call must use the pose that accepted its XYZ, even if the next
// camera sample has arrived. Keep no live game object.
struct Muzzle {
    std::uintptr_t key{};
    unsigned generation{};
    BodyMotion motion{};
};
thread_local Muzzle pending{};
// The late per-barrel pass runs in the opposite order. The engine owns
// the child reference, and only the two consecutive callbacks may pair.
struct Barrel {
    std::uintptr_t request{},child{};
    unsigned index{},generation{};
    Vec raw{},rotated{};
};
thread_local Barrel barrel{};
struct Guard {
    Guard() { busy=true; }
    ~Guard() { busy=false; }
};

float length2(Vec v) { return v.dot(v); }

// Both the player-only sight update and launch code need the same
// change of basis. A launch must additionally prove shooter ownership.
std::optional<BodyMotion> playerMotion(unsigned generation) {
    if (!installed.load() || menuMask.load() ||
        !published.camera.load(std::memory_order_relaxed)) return {};
    const auto f=published.snapshot();
    if (!f.rotateWeapons || f.generation!=generation || !f.activeRoot() || !f.playerPosition ||
        !f.playerPosition->finite() || !f.scene.valid()) return {};
    auto* player=RE::PlayerCharacter::GetSingleton();
    if (!player || !activeAimView(player,f)) return {};

    // Match the rendered third-person weapon, including any remaining
    // floor clearance when crossing upright. Use scene coordinates in EVA.
    if (f.third) {
        const auto m=thirdMotion(f,false);
        if (m && m->active()) return m;
        return {};
    }
    // Lens animation alone must never trigger first-person correction.
    const auto target=f.view;
    if (length2(f.scene.forward-target.forward)+length2(f.scene.up-target.up)<=1.e-10f)
        return {};
    const auto& eye=f.firstCamera ? *f.firstCamera : f.scene;
    if (!eye.valid()) return {};
    auto aligned=target;
    aligned.position=eye.position;
    return BodyMotion{eye,aligned};
}

std::optional<BodyMotion> rotation(const void* request,unsigned generation) {
    if (!request || !installed.load() || !published.camera.load(std::memory_order_relaxed)) return {};
    auto* player=RE::PlayerCharacter::GetSingleton();
    if (!player || loadAt<RE::TESObjectREFR*>(request,0x38)!=static_cast<RE::TESObjectREFR*>(player) ||
        !loadAt<const void*>(request,0x30) || !loadAt<const void*>(request,0x70) ||
        loadAt<const void*>(request,0x50) || loadAt<const void*>(request,0x60)) return {};
    return playerMotion(generation);
}

std::optional<Vec> socketPoint(const BodyMotion& m,Vec raw) {
    const auto offset=raw-m.from.position;
    if (!(length2(offset)<16.f)) return {};
    const auto point=m.to.position+m.to.world(m.from.local(offset));
    if (!point.finite()) return {};
    return point;
}

// Player-only convergence call immediately before the native socket
// update and laser pass. Let the game aim from the displayed position.
// It stores that result on the unrotated rig, so return it in rig axes.
// Rendering and launch then apply the rotation exactly once. Neither
// of the separate projectile reticle calls receives this conversion.
Vec* onSight(Vec* out,const Vec* socket) {
    if (!busy && out && socket && out!=socket && ready && patternReady) {
        Guard guard;
        if (const auto m=playerMotion(resets.load())) {
            if (const auto point=socketPoint(*m,*socket)) {
                auto* result=sight(out,&*point);
                if (result==out && out->finite() && length2(*out)>1.e-12f) {
                    const auto local=m->from.world(m->to.local(*out));
                    if (local.finite()) *out=local;
                }
                return result;
            }
        }
    }
    return sight(out,socket);
}
}
}

// The game passes a copy of the muzzle XYZ to its Location constructor.
// Keep all cell/reference handling, collision and alternate-origin selection
// in that constructor and its caller. Never edit the actor, node or request.
extern "C" void* RZGMuzzlePoint(void* out,const rzg::Vec* input,void* cell,const void* request) {
    if (!shot::busy) shot::pending={};
    if (!shot::busy && shot::ready && out && input && input->finite()) {
        shot::Guard guard;
        const auto generation=resets.load();
        if (const auto m=shot::rotation(request,generation)) {
            if (const auto point=shot::socketPoint(*m,*input)) {
                const auto* arg=shot::length2(*point-*input)>1.e-12f ? &*point : input;
                auto* result=shot::location(out,arg,cell);
                if (result==out)
                    shot::pending={reinterpret_cast<std::uintptr_t>(request),generation,*m};
                return result;
            }
        }
    }
    return shot::location(out,input,cell);
}

// Direct fire uses the socket forward vector. Preserve every deviation
// from the player's look direction, including an authored barrel cant.
extern "C" void RZGShotView(const rzg::Vec* input,float* yaw,float* pitch,const void* request) {
    if (!shot::busy) {
        shot::Guard guard;
        const auto pair=shot::pending;
        shot::pending={};
        if (shot::ready && input && yaw && pitch && input->finite() && shot::length2(*input)>1.e-12f &&
            request && pair.key==reinterpret_cast<std::uintptr_t>(request) &&
            shot::rotation(request,pair.generation)) {
            const auto& m=pair.motion;
            const auto axis=m.to.world(m.from.local(*input));
            if (axis.finite() && shot::length2(axis-*input)>1.e-12f)
                return shot::original(&axis,yaw,pitch);
        }
    }
    shot::original(input,yaw,pitch);
}

// Some weapons replace the initial origin AND angles just before spawn.
// Rotate the final native pattern vector, preserving barrel cant and scale.
extern "C" void RZGPatternView(const rzg::Vec* input,float* yaw,float* pitch,
                               const void* request,const RE::NiAVObject* node) {
    if (!shot::busy) {
        shot::Guard guard;
        shot::barrel={};
        if (shot::patternReady && input && yaw && pitch && input->finite() &&
            shot::length2(*input)>1.e-12f && node && request && loadAt<std::uint8_t>(request,0xF2)) {
            const auto generation=resets.load();
            if (const auto m=shot::rotation(request,generation)) {
                const auto raw=xyz(node->world.translate);
                const auto axis=m->to.world(m->from.local(*input));
                const auto point=shot::socketPoint(*m,raw);
                if (point && axis.finite()) {
                    shot::barrel={reinterpret_cast<std::uintptr_t>(request),
                        reinterpret_cast<std::uintptr_t>(node),loadAt<unsigned>(request,0xC0),
                        generation,raw,*point};
                    return shot::patternAngles(shot::length2(axis-*input)>1.e-12f ? &axis : input,yaw,pitch);
                }
            }
        }
    }
    shot::patternAngles(input,yaw,pitch);
}

extern "C" void* RZGPatternPoint(void* out,const rzg::Vec* input,void* cell,
                                 const void* request,const RE::NiAVObject* node) {
    if (!shot::busy) {
        shot::Guard guard;
        const auto pair=shot::barrel;
        shot::barrel={};
        if (shot::patternReady && out && input && request && node &&
            pair.request==reinterpret_cast<std::uintptr_t>(request) &&
            pair.child==reinterpret_cast<std::uintptr_t>(node) &&
            pair.generation==resets.load() && pair.index==loadAt<unsigned>(request,0xC0) &&
            loadAt<std::uint8_t>(request,0xF2) && shot::length2(*input-pair.raw)==0.f &&
            shot::length2(pair.rotated-*input)>1.e-12f && shot::rotation(request,pair.generation))
            return shot::patternLocation(out,&pair.rotated,cell);
    }
    return shot::patternLocation(out,input,cell);
}
