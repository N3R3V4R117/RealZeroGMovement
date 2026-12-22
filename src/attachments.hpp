#pragma once

UpdateFn submitGeometry{};
std::uintptr_t particleTable{};

namespace attachment {
using Node = RE::NiAVObject;

// Names in the human rig and suit meshes. The *_Aim and *_Aim_Spring
// controls are ancestors/siblings of the sockets, not attachment points.
inline bool socket(std::string_view n) {
    if (n.empty()) return false;
    switch (n.front()) {
    case 'W': return n == "WEAPON" || n == "Weapon" || n == "WeaponLeft";
    case 'R': return n == "R_BackPackHolster" || n == "R_BackPackHolster_Alternate" ||
                     n == "R_BackPackHolster_LowGrip" || n == "R_HipHolster" || n == "R_LegHolster";
    case 'L': return n == "L_BackPackHolster" || n == "L_HipHolster" || n == "L_LegHolster";
    default: return false;
    }
}

// Check ancestry using only live objects. The published pointers are
// identity keys. A collision or copy-parent flag on a mount does not
// disqualify its independently rendered children.
const Node* bodyAbove(const Node* n, const Node* expected) {
    const auto* arms=published.arms.load(std::memory_order_relaxed);
    const auto* camera=published.camera.load(std::memory_order_relaxed);
    const auto* body=published.body.load(std::memory_order_relaxed);
    for (unsigned depth=0; n && depth<48; ++depth, n=n->parent) {
        if (n==camera) return nullptr;
        if (n==expected) return n;
        if (n==arms || n==body) return nullptr;
    }
    return nullptr;
}

// Particle descendants inherit their own visual transform. They must not
// receive a second torso rotation during submission.
bool inheritsSocket(const Node* n, const Node* expected) {
    for (unsigned depth=0; n && n!=expected && depth<48; ++depth, n=n->parent) {
        const std::string_view name=n->name;
        if (name.starts_with("FXNoGravBoost") || name.starts_with("FXBooster") || name=="FXCenterMass")
            return true;
    }
    return false;
}

bool linked(const Node* n, const Node* expected) {
    for (unsigned depth=0; n && n!=expected && depth<48; ++depth, n=n->parent) {
        const std::string_view name=n->name;
        if (name=="R_HandIk" || name=="L_HandIk") return false;
        if (socket(name) || name=="WeaponNode" || name=="C_BackPack" || name=="C_BackPack_Twin")
            return true;
    }
    return false;
}
}

const RE::NiAVObject* attachmentSkinBody(const RE::NiAVObject* owner, const RE::NiAVObject* expected) {
    if (!owner || !expected || owner==expected || !owner->parent) return nullptr;
    const auto* body=attachment::bodyAbove(owner,expected);
    if (!body || attachment::inheritsSocket(owner,body)) return nullptr;
    if (body!=published.arms.load(std::memory_order_relaxed) && !attachment::linked(owner,body))
        return nullptr;
    return body;
}

// A skin can keep the previous owner's root while a mesh is reparented.
// Require agreement with any live scene branch for both rendering and
// bounds. Unparented skin submissions still carry their own rig identity.
const RE::NiAVObject* playerSkinBody(const RE::NiAVObject* shape,
                                    const RE::NiAVObject* owner,
                                    const RE::NiAVObject* expected) {
    if (!shape || !owner || !expected || owner==shape) return nullptr;
    const auto* body=owner==expected ? owner : attachmentSkinBody(owner,expected);
    if (!body) return nullptr;
    const auto* parent=shape->parent;
    if (parent && (attachment::bodyAbove(parent,body)!=body ||
                   attachment::inheritsSocket(parent,body))) return nullptr;
    return body;
}

// 2BDD055 is the tail transfer to the renderer, immediately after the
// geometry's own direct world composition. For rigid shapes it synchronously
// packs the transform into the render instance. Restore the exact bytes on
// return. Animated meshes take the separate palette path, never both.
void* onGeometry(RE::NiAVObject* shape, RE::NiUpdateData* data) {
    const auto* expected=published.visual.load(std::memory_order_relaxed);
    if (!expected || !shape || !shape->parent || published.matches(shape))
        return submitGeometry(shape,data);
    const void* skin{};
    std::memcpy(&skin,reinterpret_cast<const std::byte*>(shape)+0x1B0,sizeof skin);
    if (skin) return submitGeometry(shape,data);
    const auto* body=attachment::bodyAbove(shape->parent,expected);
    if (!body || attachment::inheritsSocket(shape->parent,body)) return submitGeometry(shape,data);
    const auto f=published.snapshot();
    if (f.activeRoot()!=body || expired(f)) return submitGeometry(shape,data);
    static thread_local bool inside{};
    if (inside || shape->collisionObject.get() || !readPose(shape->world).valid()) {
        return submitGeometry(shape,data);
    }
    auto moved=shape->world;
    if (!applyBodyMotion(moved,*body,f) || !readPose(moved).valid())
        return submitGeometry(shape,data);
    struct Restore {
        RE::NiTransform original;
        RE::NiAVObject* node;
        bool& busy;
        ~Restore() { node->world=original; busy=false; }
    } restore{shape->world,shape,inside};
    inside=true;
    shape->world=moved;
    return submitGeometry(shape,data);
}

namespace attachment {
bool nozzle(const Node* n,const Node* root) {
    for (unsigned i=0; n && n!=root && i<48; ++i,n=n->parent) {
        const std::string_view name=n->name;
        if (name=="FXNoGravBoostRight" || name=="FXNoGravBoostLeft" ||
            name=="FXNoGravBoostTop" || name=="FXNoGravBoostBottom" ||
            name=="FXNoGravBoostMiddle" || name=="FXBooster01" ||
            name=="FXBooster02" || name=="FXBooster03" || name=="FXBooster04")
            return true;
        if (name=="FXCenterMass" && n->parent &&
            std::string_view(n->parent->name).find("BoostPackFX")!=std::string_view::npos) return true;
    }
    return false;
}

// BSParticle is initialized before the engine attaches it. The constructor
// owns a reference to its source at +1B0. Only the exact class may use this
// field. A live parent always wins, even if it belongs to another actor.
const Node* particleParent(const Node* particle) {
    if (particle->parent) return particle->parent;
    std::uintptr_t table{};
    std::memcpy(&table,particle,sizeof table);
    if (!particleTable || table!=particleTable) return nullptr;
    const Node* source{};
    std::memcpy(&source,reinterpret_cast<const std::byte*>(particle)+0x1B0,sizeof source);
    return source;
}

bool stagedPose(const Node& particle,const Node& parent,RE::NiTransform& out) {
    if (particle.flags & (1ull<<45)) {
        out=parent.world;
        return readPose(out).valid();
    }
    const auto base=readPose(parent.world), local=readPose(particle.local);
    if (!base.valid() || !local.valid()) return false;
    const auto native=mapPose({},base,local);
    if (!native.valid()) return false;
    writePose(out,native);
    out.scale=native.scale;
    return true;
}
}

#include "jets.hpp"

// The effect system samples the particle's own world, not the current
// socket world. Slot 4F runs during initialization, full and selective
// updates and bounds refresh. The game composes a fresh world every time.
void* onParticle(RE::NiAVObject* particle,RE::NiUpdateData* data) {
    auto* result=updateWorld(particle,data);
    const auto* expected=published.body.load(std::memory_order_relaxed);
    if (!expected || !particle || particle->collisionObject.get()) return result;
    const auto* source=attachment::particleParent(particle);
    if (!source) return result;
    const auto* root=attachment::bodyAbove(source,expected);
    if (!root) return result;
    const auto f=published.snapshot();
    if (!f.third || f.body!=root || expired(f)) return result;
    if (!attachment::nozzle(source,root)) return result;
    const auto aligned=jets::place(*particle,source,root,f);
    if (aligned==jets::Result::skipped) return result;
    if (aligned==jets::Result::unrelated) {
        // Ordinary boost effects and legacy, nonstandard mounts keep
        // their original display correction. Never rotate an outlet twice.
        auto moved=particle->world;
        if (!particle->parent && !attachment::stagedPose(*particle,*source,moved)) return result;
        if (!readPose(moved).valid() || !applyBodyMotion(moved,*root,f) || !readPose(moved).valid())
            return result;
        particle->world=moved;
    }
    return result;
}
