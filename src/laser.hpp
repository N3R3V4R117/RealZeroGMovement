#pragma once

using LaserFn=bool (*)(void*);
LaserFn updateLaser{};

namespace laser {
// The 1.16.244 visual update at FBDD00 reads the source pointer at +10
// three times (FBDD97, FBDEA2, FBE34B). Each read accesses only world
// at +80..+BF. Supply the same private transform to all three reads.
struct alignas(16) Sample {
    std::byte unused[0x80];
    RE::NiTransform world;
};
static_assert(offsetof(Sample,world)==0x80 && sizeof(Sample)==0xC0);

// One element of the array advanced by 0x40 at 102BD89. These are
// borrowed fields. No refcount changes are needed for the input copy.
struct Record {
    void* beam;
    void* marker;
    const void* source;
    void* effect;
    std::byte context[0x14];
    float intensity;
    std::uint8_t contact, player;
    std::byte reserved[6];
};
static_assert(sizeof(Record)==0x40 && offsetof(Record,source)==0x10 &&
              offsetof(Record,effect)==0x18 && offsetof(Record,intensity)==0x34 &&
              offsetof(Record,contact)==0x38 && offsetof(Record,player)==0x39);

// Called only for a native sight record on the active player rig. Magshear
// has 25 children of ProjectileNode. Native enumeration
// (129A820) keeps the individual child, so transform that child's world.
// A custom sight may use its own socket names under a weapon mount.
inline bool sightSource(const RE::NiAVObject* node,const RE::NiAVObject* root) {
    for (unsigned depth=0; node && node!=root && depth<48; ++depth,node=node->parent) {
        const std::string_view name=node->name;
        const auto is=[name](std::string_view key) {
            return name.size()==key.size() && _strnicmp(name.data(),key.data(),key.size())==0;
        };
        if (is("LaserNode") || is("ProjectileNode")) return true;
        if (depth && (is("WEAPON") || is("WeaponLeft") || is("WeaponNode"))) return true;
    }
    return false;
}

// The first-person rig may be local to the origin while the animated
// eye and socket already include the scene translation. Rotate the
// socket around an eye in the same space, using only this frame.
inline std::optional<BodyMotion> socketMotion(const RE::NiAVObject& root,const Frame& f,
                                              const Pose& source) {
    if (!source.valid()) return {};
    const auto gear=bodyMotion(root,f);
    if (!gear || f.third) return gear;
    const auto& eye=f.firstCamera ? *f.firstCamera : f.scene;
    if (!eye.valid()) return {};
    const auto squared=[](Vec v) { return v.dot(v); };
    const float toEye=squared(source.position-eye.position);
    const float toGear=squared(source.position-gear->from.position);
    constexpr float nearSquared=2.5f*2.5f;
    const auto rig=f.rawArms.value_or(readPose(root.world));
    // The player beam enters the world lens even when the arms are
    // drawn locally. Once the local pass is established, prefer the
    // scene eye before AND after camera composition. Choosing the
    // closest pivot every tick makes the beam jump near a cell origin.
    const bool paired=f.rawArms || f.firstCamera || f.previousEye;
    const bool sceneSource=localArmRoot(rig) ? (paired || toEye<=toGear) :
        (squared(eye.position-gear->from.position)>.64f && toEye+.0025f<toGear);
    if (toEye<=nearSquared && sceneSource) {
        Pose target=f.settling() ? rebase(eye,f.scene,f.view) : f.view;
        target.position=eye.position;
        return BodyMotion{eye,target};
    }
    // During a rig handoff an ambiguous source stays native.
    if (!(toGear<=nearSquared)) return {};
    return gear;
}
}

bool onLaser(void* record) {
    static thread_local bool inside{};
    const auto* expected=published.visual.load(std::memory_order_relaxed);
    if (!record || !expected || inside) return updateLaser(record);
    alignas(16) laser::Record work{};
    std::memcpy(&work,record,sizeof work);
    // The native constructor tests the owning actor against PlayerCharacter
    // at 102C19C and saves the result at FBD6E4. Require both that flag and
    // live ancestry to the exact player rig for the active perspective.
    // FBDD88 accepts either a drawn beam or a standalone hit marker.
    if (work.player!=1 || (!work.beam && !work.marker) || !work.source) return updateLaser(record);
    const auto* node=static_cast<const RE::NiAVObject*>(work.source);
    const auto* root=attachment::bodyAbove(node,expected);
    if (!root || !laser::sightSource(node,root)) return updateLaser(record);
    const auto f=published.snapshot();
    if (!f.rotateWeapons || expired(f) || (f.third ? f.body : f.arms)!=root) return updateLaser(record);
    laser::Sample sample{};
    sample.world=node->world;
    const auto motion=laser::socketMotion(*root,f,readPose(sample.world));
    if (!motion || !motion->active() || !motion->apply(sample.world) ||
        !readPose(sample.world).valid()) return updateLaser(record);
    work.source=&sample;
    struct Guard {
        bool& flag;
        ~Guard() { flag=false; }
    } guard{inside};
    inside=true;
    const bool result=updateLaser(&work);
    // Only the native output slots are mutable (FBE7FE, FBE3F4/FBE9AC,
    // FBE345). Keep the original source, local pose and live world intact.
    auto* dst=static_cast<std::byte*>(record);
    std::memcpy(dst+0x18,&work.effect,sizeof work.effect);
    std::memcpy(dst+0x34,&work.intensity,sizeof work.intensity);
    std::memcpy(dst+0x38,&work.contact,sizeof work.contact);
    return result;
}
