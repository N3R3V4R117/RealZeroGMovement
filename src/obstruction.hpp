#pragma once

// Stay inside the native third-person camera update so world lookup, filters,
// zoom, hit references and any active spacewalk transform remain engine-owned.
namespace obstruction {
using Sweep=bool (*)(void*,const Vec*,Vec*,float,std::uintptr_t*,const Vec*,float);
using Finish=void (*)(void*,std::uintptr_t,std::uintptr_t*,bool);
using StateLookup=const void* (*)(void*,const Frame&);
Sweep original{};
Finish originalFinish{};
StateLookup liveState{};

struct Path {
    Vec pivot,lift;
    Pose source,display;
    Vec project(Vec a) const { return pivot+lift+display.world(source.local(a-pivot)); }
    Vec undo(Vec a) const { return pivot+source.world(display.local(a-pivot-lift)); }
    bool nearPlayer(Vec a) const {
        const auto d=a-pivot;
        return d.dot(d)<400.f;
    }
};
std::optional<Path> path(const Frame& f) {
    if (!f.third || !f.camera || !f.body || !f.playerPosition || !f.playerHandle ||
        !f.renderBasis || expired(f) || !f.scene.valid() || !f.view.valid() ||
        !f.renderBasis->valid() || !f.lift.finite() || !f.playerPosition->finite()) return {};
    // PitchBody controls the character. Collision always follows the lens.
    const auto& lens=f.lensView();
    if (!lens.valid()) return {};
    const Vec dr=f.scene.right-lens.right, df=f.scene.forward-lens.forward;
    if (dr.dot(dr)+df.dot(df)+f.lift.dot(f.lift)<1.e-10f) return {};
    return Path{f.pivot(),f.lift,f.scene,lens};
}
bool current(const Frame& a,const Frame& b) {
    return a.time==b.time && a.third && b.third && a.camera==b.camera &&
           a.playerHandle==b.playerHandle && a.body==b.body;
}

bool activeMenu(const Frame& f) {
    const auto mask=menuMask.load();
    // Only the existing gameplay boom can run during an interaction.
    // liveState also verifies the actual camera, owner and zero gravity.
    return !mask || (mask==2 && f.preview) ||
        (f.held && f.camera && f.third && !f.dialogueRoot && ((mask & interactionMenus) || f.transferPane) &&
         !(worldMask(mask,f.transferPane) & ~worldMenus));
}

bool onSweep(void* camera,const Vec* start,Vec* end,float radius,
             std::uintptr_t* target,const Vec* bend,float minimum) {
    const auto pass=[&]{return original(camera,start,end,radius,target,bend,minimum);};
    if (!installed.load() || !published.body.load() || !liveState ||
        !camera || !start || !end || !target || !(radius>0 && radius<=1)) return pass();
    const auto f=published.snapshot();
    if (!activeMenu(f)) return pass();
    const auto boom=path(f);
    if (!boom || !boom->nearPlayer(*start) || !boom->nearPlayer(*end) ||
        (bend && !boom->nearPlayer(*bend)) || !liveState(camera,f)) return pass();

    // The simplified solver reuses the first result as its second start.
    // Always return the adjusted endpoint in the caller's original frame.
    alignas(16) const Vec a=boom->project(*start);
    alignas(16) const Vec via=bend ? boom->project(*bend) : Vec{};
    alignas(16) Vec b=boom->project(*end);
    const auto requested=b;
    const bool hit=original(camera,&a,&b,radius,target,bend ? &via : nullptr,minimum);
    if (hit) {
        if (b.finite() && (b.x!=requested.x || b.y!=requested.y || b.z!=requested.z))
            *end=boom->undo(b);
    }
    {
        std::scoped_lock guard(published.lock);
        auto& frame=published.frame;
        if (current(frame,f)) {
            frame.castRadius=radius;
            frame.castContact|=hit;
        }
    }
    return hit;
}

// Check the smoothed endpoint from inside the capsule. A rolled shoulder
// can start outside a wall. At this point the active EVA world is still
// available for the native sweep, even with the alternate solver enabled.
void checkFinal(void* camera,const Frame& f) {
    if (!(f.castRadius>0)) return;
    const auto boom=path(f);
    if (!boom) return;
    const auto* state=liveState(camera,f);
    if (!state) return;
    const auto endpoint=loadAt<Vec>(state,0x190);
    if (!boom->nearPlayer(endpoint)) return;
    alignas(16) const Vec origin=*f.playerPosition+Vec{0,0,.92f};
    alignas(16) Vec end=boom->project(endpoint);
    const auto ray=end-origin;
    const auto size2=ray.dot(ray);
    if (!(size2>.0001f && size2<400.f)) return;
    // The native utility writes a compression fraction. Keep the actual
    // game solution intact and discard the supplemental hit reference.
    auto* const fraction=static_cast<std::byte*>(camera)+0x2B4;
    const auto saved=loadAt<std::uint32_t>(fraction,0);
    std::uintptr_t ignored{};
    const auto blocked=original(camera,&origin,&end,f.castRadius,&ignored,nullptr,0.f);
    std::memcpy(fraction,&saved,sizeof saved);
    std::optional<CameraStop> stop;
    if (blocked && end.finite()) {
        const auto delta=end-origin;
        const auto along=delta.dot(ray)/size2;
        const auto lateral=delta-ray*along;
        // The engine already placed the center of the swept sphere.
        if (along>=-.001f && along<1.f && lateral.dot(lateral)<.0025f) {
            stop=CameraStop{endpoint,origin+ray*std::max(0.f,along)};
        }
    }
    std::scoped_lock guard(published.lock);
    if (current(published.frame,f)) published.frame.cameraStop=stop;
}
void onFinish(void* camera,std::uintptr_t arg,std::uintptr_t* contact,bool third) {
    if (installed.load() && published.body.load() && liveState && camera && third) {
        const auto f=published.snapshot();
        if (activeMenu(f)) checkFinal(camera,f);
    }
    originalFinish(camera,arg,contact,third);
}

void finishOrbit(const Frame& f,const Pose& native,const Pose& basis,Pose& lens) {
    if (!f.cameraStop && !f.castContact) return;
    const auto boom=path(f);
    if (!boom) return;
    const auto currentEnd=mapPoint(basis,f.scene,native.position);
    if (!boom->nearPlayer(currentEnd)) return;
    // Use the exact rotation that collision tested, even if native
    // pitch advanced between the solver and the scene update.
    auto resolved=boom->project(currentEnd);
    if (f.cameraStop) {
        const auto diff=currentEnd-f.cameraStop->nativeEnd;
        if (diff.dot(diff)<.25f) {
            resolved=f.cameraStop->safeEnd;
        }
    }
    lens.position=mapPoint(f.scene,basis,resolved);
}
}
