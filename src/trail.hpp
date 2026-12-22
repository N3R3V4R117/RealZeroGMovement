#pragma once

// 1.16.244.0, the temporary display node and the separate particle request
// built by the same visual update. The attachment resolver (including an
// optional EVA rebase) has already run. Never change its simulation point,
// the effect reference, the interpolation record, or the underlying rig.
namespace trail {
using Node=RE::NiAVObject;
using ScaleFn=float (*)(void*,Node*);
using CopyFn=void* (*)(void*,void*);
using Project=void* (*)(void*,const Vec*);
using Draw=void (*)(Node*,float);
using Lens=bool (*)(void*,const Vec*,Vec*);
Project project{};
bool canRefresh{};
bool firstEnabled{};
Draw originalDraw{};
Lens originalLens{};
ScaleFn originalScale{};
CopyFn originalCopy{};
std::uintptr_t visualTable{};

float square(Vec v) { return v.dot(v); }
bool closePoint(Vec a,Vec b,float tolerance=.001f) {
    return square(a-b)<=tolerance*tolerance;
}

bool eligible(const Frame& f) {
    return f.rotateWeapons && !f.dialogueRoot && !f.orbitView && !f.held && !f.preview && !f.settling() &&
           !menuMask.load() && f.activeRoot() && (f.third || firstEnabled) &&
           f.playerHandle && f.playerHandle!=UINT32_MAX && f.scene.valid() && f.view.valid() &&
           f.playerPosition && f.playerPosition->finite() && !expired(f);
}

bool playerSocket(const Frame& f,const void* ref) {
    return eligible(f) && ref && visualTable && loadAt<std::uintptr_t>(ref,0)==visualTable &&
           // The 1B0776A branch reads the already rotated projectile Location.
           !(loadAt<std::uint32_t>(ref,0x1F8)&0x20000000u) &&
           loadAt<std::uint32_t>(ref,0x28) && loadAt<std::uint32_t>(ref,0x170)==f.playerHandle;
}
bool owned(const Frame& f,const void* ref,const Node* root) {
    if (!playerSocket(f,ref) || !root || root==f.body || root==f.arms || root==f.camera ||
        root->collisionObject.get()) return false;
    if (!root->parent) return true;
    const auto p=readPose(root->parent->world);
    return p.valid() && closePoint(p.position,{},.01f) && std::abs(p.scale-1.f)<.001f &&
           closePoint(p.right,{1,0,0}) && closePoint(p.forward,{0,1,0}) && closePoint(p.up,{0,0,1});
}

// Match the scene-space eye used for the shot. A local arm mesh can
// be near (0,0,0) even though the tracer is in scene coordinates.
std::optional<Vec> eyeShift(const Frame& f,Vec point) {
    if (f.third || square(f.scene.forward-f.view.forward)+square(f.scene.up-f.view.up)<=1.e-10f)
        return {};
    const auto& eye=f.firstCamera ? *f.firstCamera : f.scene;
    const auto offset=point-eye.position;
    if (!eye.valid() || !(square(offset)<16.f)) return {};
    return f.view.world(eye.local(offset))-offset;
}

// The first-person FOV adapter is called before Starfield measures
// contact distance. Keep that input and its result completely native.
// Only project a private rotated copy when the two FOVs differ.
struct LensPoint {
    std::uintptr_t ref{},rig{};
    unsigned form{},generation{};
    Clock::time_point time{};
    Vec origin{},shift{};
};
thread_local LensPoint lensPoint{};
extern "C" bool RZGTrailLens(void* camera,const Vec* input,Vec* output,const void* ref) {
    lensPoint={};
    if (!camera || !input || input!=output || !firstEnabled ||
        !published.arms.load(std::memory_order_relaxed))
        return originalLens(camera,input,output);
    const auto f=published.snapshot();
    if (f.third || !playerSocket(f,ref)) return originalLens(camera,input,output);
    const auto raw=*input;
    const auto delta=eyeShift(f,raw);
    const bool projected=originalLens(camera,input,output);
    if (projected && delta && output->finite()) {
        struct alignas(16) Sample { Vec xyz; float pad{}; };
        Sample work{raw+*delta};
        if (work.xyz.finite() && originalLens(camera,&work.xyz,&work.xyz) && work.xyz.finite())
            lensPoint={reinterpret_cast<std::uintptr_t>(ref),reinterpret_cast<std::uintptr_t>(f.arms),
                       loadAt<unsigned>(ref,0x28),f.generation,Clock::now(),*output,work.xyz-*output};
    }
    return projected;
}

struct Segment {
    Vec origin{}, shift{}, axis{}, corrected{}, span{};
    void turn(Pose& pose) const {
        if (square(axis-corrected)>0.f) turnAxes(pose,axis,corrected);
    }
};

std::optional<Vec> thirdShift(const Frame& f,const Pose& p) {
    const float local=square(p.position-*f.playerPosition);
    bool mapped=false;
    if (f.renderBasis && f.renderBasis->valid()) {
        const Vec render=mapPoint(f.scene,*f.renderBasis,*f.playerPosition);
        const float remote=square(p.position-render);
        mapped=remote+.01f<local;
        if (std::abs(local-remote)<=.01f) {
            // When the feet coincide, use the direction only as a tie break.
            const auto expected=f.renderBasis->world(f.scene.local(f.view.forward));
            mapped=p.forward.dot(expected)>p.forward.dot(f.view.forward)+.01f;
        }
        if (mapped && !(remote<=10.5625f)) return {};
    }
    if (!mapped && !(local<=10.5625f)) return {};
    const auto motion=thirdMotion(f,mapped);
    if (!motion || !motion->active()) return {};
    const auto& a=motion->from;
    const auto& b=motion->to;
    return b.position+b.world(a.local(p.position-a.position))-p.position;
}

std::optional<Segment> segment(const Frame& f,Pose p,float length,bool contact=true,
                               std::optional<Vec> projectedShift={}) {
    // The game sets scale later. At this point only the axes and XYZ exist.
    p.scale=1.f;
    if (!eligible(f) || !p.valid() || !(length>.01f && length<1.e6f)) return {};
    const auto delta=f.third ? thirdShift(f,p) : (projectedShift ? projectedShift : eyeShift(f,p.position));
    if (!delta) return {};
    const auto shift=*delta;
    if (!(square(shift)>1.e-10f && square(shift)<16.f)) return {};
    const auto axis=p.forward.unit();
    // A hit supplies a fixed endpoint. Continuous updates and misses
    // already have a firing direction. Do not bend that direction again.
    const auto span=contact ? axis*length-shift : axis*length;
    if (!span.finite() || !(square(span)>1.e-6f)) return {};
    return Segment{p.position,shift,axis,contact ? span.unit() : axis,span};
}

// Identity keys only. Each access to a game object uses a live argument of
// this invocation. Worker migration is possible between animation frames.
struct Display {
    std::uintptr_t ref{}, node{}, rig{};
    std::uint32_t form{}, owner{}, generation{};
    bool third{};
    Clock::time_point born{};
    Segment line{};
    bool current(const Frame& f) const {
        return ref && eligible(f) && third==f.third && rig==reinterpret_cast<std::uintptr_t>(f.activeRoot()) &&
               f.playerHandle==owner && generation==f.generation && Clock::now()-born<std::chrono::seconds(2);
    }
};
std::mutex displayLock;
// Several projectiles from the same burst can share the low form bits.
// Bound the lookup cost without letting one such shot evict every other.
Display recent[128][4]{};
thread_local Display pending{};

float onStart(void* ref,Node* root) {
    const float result=originalScale(ref,root);
    pending={};
    const auto lens=lensPoint;
    lensPoint={};
    if (!published.visual.load(std::memory_order_relaxed)) return result;
    const auto f=published.snapshot();
    if (!owned(f,ref,root)) return result;
    // This call is downstream of a fresh socket lookup. A repeat draw
    // also rewrites the raw basis and origin before requesting scale.
    const auto initialized=loadAt<std::uint8_t>(ref,0x3A4);
    if (initialized && (initialized!=1 || !canRefresh)) return result;
    auto pose=readPose(root->local);
    auto length=loadAt<float>(ref,0x224);
    // On a miss the engine may report no positive endpoint. 1B08D90
    // substitutes the display cap and returns that span divided by the
    // authored length. Recover the finite drawn span without reading any
    // extra object or changing the native scale (including any cap).
    if (std::isfinite(length) && (length<=0 || length>1.e6f)) {
        const auto authored=loadAt<float>(ref,0x3A0);
        if (authored>0.f && result>0.f) length=authored*result;
    }
    // 1B07960 selects an updated aim for continuous projectiles. The
    // normal contact branch instead builds a vector from the unrotated
    // socket to the hit. Its actual distance is at +20C, not +224.
    const auto* base=loadAt<const void*>(ref,0x98);
    if (!base) return result;
    const bool continuous=(loadAt<unsigned>(base,0x178)&0x1000u)!=0;
    const bool contact=!continuous && loadAt<unsigned>(ref,0xD8)!=0;
    const auto measured=contact ? loadAt<float>(ref,0x20C) : 0.f;
    // A cross-cell distance can be unavailable. Keep the existing travel
    // estimate in that case rather than dropping the muzzle adjustment.
    const auto range=measured>.01f && measured<1.e6f ? measured : length;
    const auto form=loadAt<std::uint32_t>(ref,0x28);
    std::optional<Vec> adjusted;
    if (!f.third && lens.ref==reinterpret_cast<std::uintptr_t>(ref) && lens.form==form &&
        lens.rig==reinterpret_cast<std::uintptr_t>(f.arms) && lens.generation==f.generation &&
        Clock::now()-lens.time<std::chrono::milliseconds(100)) {
        if (closePoint(pose.position,lens.origin)) adjusted=lens.shift;
        else if (project) {
            alignas(16) float draw[4]{};
            if (project(draw,&lens.origin)==draw &&
                closePoint(pose.position,{draw[0],draw[1],draw[2]})) adjusted=lens.shift;
        }
    }
    const auto line=segment(f,pose,range,contact,adjusted);
    if (line) {
        pose.position=pose.position+line->shift;
        line->turn(pose);
        writePose(root->local,pose);
        pending={reinterpret_cast<std::uintptr_t>(ref),reinterpret_cast<std::uintptr_t>(root),
                 reinterpret_cast<std::uintptr_t>(f.activeRoot()),form,f.playerHandle,f.generation,
                 f.third,Clock::now(),*line};
    }
    std::scoped_lock guard(displayLock);
    auto& bucket=recent[form%128];
    auto* replace=&bucket[0];
    for (auto& item:bucket) {
        if (item.form==form) { replace=&item; break; }
        if (item.born<replace->born) replace=&item;
    }
    if (pending.ref || replace->form==form) *replace=pending;
    return result;
}

// At 1B081C1 the current ref is placed immediately before the destination.
// Both parameters address the live transform pair (+760, +2A0). The engine
// copies the basis in this call, then copies its trailing XYZ/scale itself.
// Use only this confirmed input transform, never a saved caller stack slot.
void* onPacket(void* dst,void* src) {
    const auto c=pending;
    if (c.ref && src && dst && Clock::now()-c.born<std::chrono::milliseconds(300) &&
        reinterpret_cast<std::uintptr_t>(dst)-reinterpret_cast<std::uintptr_t>(src)==0x4C0 &&
        loadAt<std::uintptr_t>(src,0x4B8)==c.ref && c.current(published.snapshot())) {
        auto temp=loadAt<RE::NiTransform>(src,0);
        auto pose=readPose(temp);
        const auto& line=c.line;
        const auto start=line.origin+line.shift;
        // The particle Z column holds the display model's Y direction.
        // The layer loop reuses XYZ, but each copy must rotate its own
        // basis. A previously corrected input must never be turned twice.
        pose.scale=1.f;
        if (pose.valid() && closePoint(pose.up,line.axis) &&
            (closePoint(pose.position,line.origin) || closePoint(pose.position,start))) {
            if (closePoint(pose.position,start) && square(pose.up-line.corrected)<square(pose.up-line.axis))
                return originalCopy(dst,src);
            const auto original=pose.position;
            pose.position=start;
            line.turn(pose);
            writePose(temp,pose);
            // 1B081DB reads the original temporary's trailing float4
            // after this call. Change XYZ there once and keep scale,
            // matrix padding and all three original axes intact.
            if (square(original-start)>0)
                std::memcpy(static_cast<std::byte*>(src)+0x30,&temp.translate,sizeof(Vec));
            return originalCopy(dst,&temp);
        }
    }
    return originalCopy(dst,src);
}

void placeAnimated(const void* ref,Node* root) {
    if (!published.visual.load(std::memory_order_relaxed)) return;
    const auto f=published.snapshot();
    if (!owned(f,ref,root) || loadAt<std::uint8_t>(ref,0x3A4)!=1) return;
    const auto form=loadAt<std::uint32_t>(ref,0x28);
    Display c{};
    {
        std::scoped_lock guard(displayLock);
        for (const auto& item:recent[form%128]) {
            if (item.form==form) { c=item; break; }
        }
    }
    if (!c.current(f) || form!=c.form || c.ref!=reinterpret_cast<std::uintptr_t>(ref) ||
        c.node!=reinterpret_cast<std::uintptr_t>(root)) return;

    // 1B0856E rewrites only the model's local XYZ for animated effects.
    // Read the live interpolation data, never its advanced progress (which
    // is already for the next tick). The live node is already projected.
    const auto* anim=loadAt<const void*>(ref,0x388);
    if (!anim || loadAt<const Node*>(anim,0)!=root ||
        !(loadAt<float>(anim,0x34)>0.f)) return;
    const auto& line=c.line;
    const auto distance=loadAt<float>(anim,0x3C);
    const auto axis=loadAt<Vec>(anim,0x20);
    auto origin=loadAt<Vec>(anim,0x10);
    const auto projected=loadAt<std::uint8_t>(anim,0x48);
    if (projected) {
        // Mirror the game's draw-space translation only on the original
        // start for comparison. Never project the rendered point twice.
        if (projected!=1 || !project || !origin.finite()) return;
        alignas(16) float out[4]{};
        if (project(out,&origin)!=out) return;
        origin={out[0],out[1],out[2]};
    }
    // The animation travels on the projectile's own normalized axis,
    // which can differ from the display model's contact vector. Recover
    // progress from the position Starfield just wrote, before the world
    // update. Animation +40 already contains the NEXT sample.
    const auto norm=square(axis);
    if (!closePoint(origin,line.origin) || !(distance>.001f && distance<1.e6f) ||
        !(std::abs(norm-1.f)<.002f)) return;
    const auto position=xyz(root->local.translate);
    const auto along=(position-origin).dot(axis)/norm;
    if (!(along>=-.001f && along<=distance+.001f) ||
        !closePoint(position,origin+axis*along,.002f+std::abs(along)*.00001f)) return;
    const auto t=std::clamp(along/distance,0.f,1.f);
    const auto point=line.origin+line.shift+line.span*t;
    if (point.finite()) setXYZ(root->local.translate,point);
}

// 126CB80 publishes the world transform via virtual +278. The later
// scale read at 1B085D8 is too late to correct animated trail positions.
extern "C" void RZGDrawTrail(Node* root,float scale,const void* ref) {
    placeAnimated(ref,root);
    originalDraw(root,scale);
}
}
