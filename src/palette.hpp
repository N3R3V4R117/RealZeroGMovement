#pragma once

// 1.16.244.0, BSGeometry's call at 0x2BDCC30. The native function reads
// count and an array of pointers synchronously. The caller's packet owns
// the instance center, inverse root, bone cursor and output buffer.
struct PaletteInputs {
    std::uint32_t count, reserved;
    const void* const* worlds;
};
static_assert(sizeof(PaletteInputs) == 0x10 && offsetof(PaletteInputs, worlds) == 8);
using PaletteFn = std::uint32_t (*)(const void*, void*);
PaletteFn submitPalette;

// Resolve the owner from this live submission. Never follow a root pointer
// saved on an earlier frame. The engine also reads this skin's root and world.
const RE::NiAVObject* paletteOwner(const void* table, const void* packet) {
    if (!table || !packet) return nullptr;
    const auto* geometry = loadAt<const void*>(packet, 0x18);
    if (!geometry) return nullptr;
    const auto* skin = loadAt<const std::byte*>(geometry, 0x1B0);
    if (!skin || skin + 0x20 != table) return nullptr;
    return loadAt<const RE::NiAVObject*>(skin, 0x38);
}

// 2BDCB1B..2BDCBA2 builds a translation from the axis-aligned midpoint of
// the non-null bone positions. Rotating the old midpoint alone is wrong
// when the extreme bones along an axis change as the player rolls.
struct SkinExtent {
    Vec lo{}, hi{};
    void include(Vec point,bool first) {
        if (first) { lo=hi=point; return; }
        lo={std::min(lo.x,point.x),std::min(lo.y,point.y),std::min(lo.z,point.z)};
        hi={std::max(hi.x,point.x),std::max(hi.y,point.y),std::max(hi.z,point.z)};
    }
    Vec center() const { return (lo+hi)*.5f; }
};

struct SkinCenters {
    SkinExtent source{}, drawn{};
    void apply(void* packet,const RE::NiAVObject& owner) const {
        static_assert(sizeof(Vec)==12);
        // The checked dispatch passes RSP+C0, whose first field addresses
        // the XYZ at RSP+60. Reject other layouts before reading this slot.
        auto* center=loadAt<void*>(packet,0);
        if (!center || reinterpret_cast<std::uintptr_t>(packet)-
                       reinterpret_cast<std::uintptr_t>(center)!=0x60) return;
        const auto base=xyz(owner.world.translate);
        const auto before=source.center()-base;
        const auto after=drawn.center()-base;
        const auto error=loadAt<Vec>(center,0)-before;
        if (!(error.dot(error)<1.e-6f && before.dot(before)<64.f &&
              after.dot(after)<64.f)) return;
        // 2BDF2F5 subtracts this from each copied bone. 2BDCC35 adds it
        // back to the instance origin after the call, so the replacement
        // must survive return. Both sides use the same skin root, even
        // for gear with its own linked owner. No live node is modified.
        std::memcpy(center,&after,sizeof after);
    }
};

struct PaletteBuffer {
    static constexpr unsigned limit = 512;
    RE::NiTransform copies[limit];
    const void* pointers[limit];
    bool busy{};

    // D = desired orientation * transpose(native orientation).
    // Apply the same rigid motion to the animated pose of every part. This
    // preserves all the individual joint angles, scales and unused W lanes.
    bool rotate(const PaletteInputs& src, const BodyMotion& motion,SkinCenters* centers) {
        if (!src.count || src.count > limit || !src.worlds) return false;
        bool changed = false;
        for (unsigned i = 0; i < src.count; ++i) {
            const auto* world = src.worlds[i];
            if (!world) {
                pointers[i] = nullptr;  // native still increments the bone cursor
                continue;
            }
            auto& copy = copies[i];
            std::memcpy(&copy, world, sizeof copy);
            if (centers) centers->source.include(xyz(copy.translate),!changed);
            if (!motion.apply(copy)) return false;
            if (centers) centers->drawn.include(xyz(copy.translate),!changed);
            pointers[i] = &copy;
            changed = true;
        }
        return changed;
    }
};

__declspec(noinline) std::uint32_t submitBody(const void* table, void* packet, const RE::NiAVObject& root) {
    const Frame f = published.snapshot();
    if (f.activeRoot()!=&root || expired(f)) return submitPalette(table, packet);
    const auto motion=bodyMotion(root,f);
    if (motion && !motion->active()) return submitPalette(table,packet);

    // Separate scratch space for each render worker. No per-mesh allocation.
    static thread_local PaletteBuffer scratch{};
    if (scratch.busy) return submitPalette(table, packet);
    auto privateTable = loadAt<PaletteInputs>(table, 0);
    SkinCenters centers{};
    if (!motion || !scratch.rotate(privateTable,*motion,f.third ? &centers : nullptr))
        return submitPalette(table, packet);
    privateTable.worlds = scratch.pointers;
    struct Guard {
        bool& flag;
        ~Guard() { flag = false; }
    } guard{scratch.busy};
    scratch.busy = true;
    if (f.third) {
        const auto* owner=paletteOwner(table,packet);
        if (owner) centers.apply(packet,*owner);
    }
    return submitPalette(&privateTable, packet);
}

std::uint32_t onPalette(const void* table, void* packet) {
    const auto* expected = published.visual.load(std::memory_order_relaxed);
    if (!expected) return submitPalette(table, packet);
    const auto* owner = paletteOwner(table, packet);
    const auto* body=owner==expected ? owner : attachmentSkinBody(owner,expected);
    if (!body) return submitPalette(table,packet);
    return submitBody(table,packet,*body);
}
