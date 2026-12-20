#pragma once

UpdateFn submitBounds{};

// The geometry world update (slot 4F) and bounds update (slot 4E) are
// distinct calls. The former already restored the native transform when
// the latter reads it. Run the original bounds calculation in the same
// pose as the displayed mesh, including the renderer's rigid AABB query.
// Do not replace the real model bounds, clear flags or force visibility.
void* onBounds(RE::NiAVObject* shape,RE::NiUpdateData* data) {
    static thread_local bool inside{};
    const auto* expected=published.body.load(std::memory_order_relaxed);
    if (!expected || inside || !shape || shape==expected || published.matches(shape) ||
        shape->collisionObject.get()) return submitBounds(shape,data);

    const auto* skin=loadAt<const std::byte*>(shape,0x1B0);
    const RE::NiAVObject* body{};
    if (skin) {
        // The native skinned path computes the sphere in the skin owner's
        // coordinates before lifting it through shape.world at 2BD88D1.
        const auto* owner=loadAt<const RE::NiAVObject*>(skin,0x38);
        if (!owner || owner==shape) return submitBounds(shape,data);
        body=owner==expected ? owner : attachment::bodyAbove(owner,expected);
        if (!body || (owner!=body && (attachment::inheritsSocket(owner,body) ||
                                     !attachment::linked(owner,body)))) return submitBounds(shape,data);
    } else {
        // Match the same rigid descendants as the display submission.
        body=attachment::bodyAbove(shape->parent,expected);
        if (!body || attachment::inheritsSocket(shape->parent,body)) return submitBounds(shape,data);
    }
    const auto f=published.snapshot();
    if (!f.third || f.body!=expected || expired(f)) return submitBounds(shape,data);
    // Bit 13 permits a persistent cached sphere. Leave both an existing
    // and a not-yet-initialized cache alone across zero-G transitions.
    if (shape->flags & (1ull<<13)) {
        return submitBounds(shape,data);
    }
    auto moved=shape->world;
    if (!readPose(moved).valid() || !applyBodyMotion(moved,*body,f) ||
        !readPose(moved).valid()) return submitBounds(shape,data);
    struct Restore {
        RE::NiTransform original;
        RE::NiAVObject* node;
        bool& busy;
        ~Restore() { node->world=original; busy=false; }
    } restore{shape->world,shape,inside};
    inside=true;
    shape->world=moved;
    // Native writes the current sphere at +100 and updates the renderer
    // at 2BDD060. These outputs must survive for parent aggregation.
    return submitBounds(shape,data);
}
