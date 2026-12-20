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
Project project{};
bool canRefresh{};
ScaleFn originalScale{};
CopyFn originalCopy{};
std::uintptr_t visualTable{};

float square(Vec v) { return v.dot(v); }
bool closePoint(Vec a,Vec b,float tolerance=.001f) {
    return square(a-b)<=tolerance*tolerance;
}

bool eligible(const Frame& f) {
    return !f.dialogueRoot && f.third && f.body && f.playerHandle && f.playerHandle!=UINT32_MAX &&
           f.playerPosition && f.playerPosition->finite() && !expired(f);
}

bool owned(const Frame& f,const void* ref,const Node* root) {
    if (!eligible(f) || !ref || !root || root==f.body || root==f.arms || root==f.camera ||
        !visualTable || loadAt<std::uintptr_t>(ref,0)!=visualTable ||
        !loadAt<std::uint32_t>(ref,0x28) || loadAt<std::uint32_t>(ref,0x170)!=f.playerHandle ||
        root->collisionObject.get()) return false;
    if (!root->parent) return true;
    const auto p=readPose(root->parent->world);
    return p.valid() && closePoint(p.position,{},.01f) && std::abs(p.scale-1.f)<.001f &&
           closePoint(p.right,{1,0,0}) && closePoint(p.forward,{0,1,0}) && closePoint(p.up,{0,0,1});
}

struct Segment {
    Vec origin{}, shift{}, axis{}, corrected{};
    float length{};
    // Rotate the complete triad through the smallest angle between the two
    // display directions. This also works at vertical and inverted views.
    void turn(Pose& pose) const {
        // A very close contact can be beside or even behind the shifted
        // origin. Avoid dividing by 1+cos(angle) near a half-turn. Taking
        // the sum first preserves precision for nearly opposite axes.
        const float c=std::clamp(axis.dot(corrected),-1.f,1.f);
        const auto k=axis.cross(c<0 ? axis+corrected : corrected);
        const auto helper=std::abs(axis.z)<.8f ? Vec{0,0,1} : Vec{0,1,0};
        const auto normal=(square(k)>1.e-12f ? k : axis.cross(helper)).unit();
        const auto rotate=[&](Vec v) {
            return v*c+k.cross(v)+normal*(normal.dot(v)*(1.f-c));
        };
        pose.right=rotate(pose.right);
        pose.forward=rotate(pose.forward);
        pose.up=rotate(pose.up);
    }
};

std::optional<Segment> segment(const Frame& f,Pose p,float length) {
    // Scale is independently set by the native routine immediately after
    // this call. Only the padded basis and XYZ have been populated here.
    p.scale=1.f;
    if (!eligible(f) || !p.valid() || !(length>.01f && length<1.e6f)) return {};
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
    const auto shift=b.position+b.world(a.local(p.position-a.position))-p.position;
    if (!(square(shift)>1.e-10f && square(shift)<16.f)) return {};
    const auto axis=p.forward.unit();
    // Move just the near end, keeping the original far point. Do not roll
    // the whole line with the player or redirect the native flight path.
    const auto span=axis*length-shift;
    if (!span.finite() || !(square(span)>1.e-6f)) return {};
    return Segment{p.position,shift,axis,span.unit(),length};
}

// Identity keys only. Each access to a game object uses a live argument of
// this invocation. Worker migration is possible between animation frames.
struct Display {
    std::uintptr_t ref{}, node{}, body{};
    std::uint32_t form{}, owner{}, generation{};
    Clock::time_point born{};
    Segment line{};
    bool current(const Frame& f) const {
        return ref && eligible(f) && body==reinterpret_cast<std::uintptr_t>(f.body) &&
               f.playerHandle==owner && generation==f.generation && Clock::now()-born<std::chrono::seconds(2);
    }
};
std::mutex displayLock;
Display recent[128]{};
thread_local Display pending{};

float onStart(void* ref,Node* root) {
    const float result=originalScale(ref,root);
    pending={};
    if (!published.body.load(std::memory_order_relaxed)) return result;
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
    const auto line=segment(f,pose,length);
    const auto form=loadAt<std::uint32_t>(ref,0x28);
    if (line) {
        pose.position=pose.position+line->shift;
        line->turn(pose);
        writePose(root->local,pose);
        pending={reinterpret_cast<std::uintptr_t>(ref),reinterpret_cast<std::uintptr_t>(root),
                 reinterpret_cast<std::uintptr_t>(f.body),form,f.playerHandle,f.generation,Clock::now(),*line};
    }
    std::scoped_lock guard(displayLock);
    recent[form%128]=pending;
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

float onFollow(void* ref,Node* root) {
    const float result=originalScale(ref,root);
    if (!published.body.load(std::memory_order_relaxed)) return result;
    const auto f=published.snapshot();
    if (!owned(f,ref,root) || loadAt<std::uint8_t>(ref,0x3A4)!=1) return result;
    const auto form=loadAt<std::uint32_t>(ref,0x28);
    Display c{};
    {
        std::scoped_lock guard(displayLock);
        c=recent[form%128];
    }
    if (!c.current(f) || form!=c.form || c.ref!=reinterpret_cast<std::uintptr_t>(ref) ||
        c.node!=reinterpret_cast<std::uintptr_t>(root)) return result;

    // 1B0856E rewrites only the model's local XYZ for animated effects.
    // Read the live interpolation data, never its advanced progress (which
    // is already for the next tick). The live node is already projected.
    const auto* anim=loadAt<const void*>(ref,0x388);
    if (!anim || loadAt<const Node*>(anim,0)!=root ||
        !(loadAt<float>(anim,0x34)>0.f)) return result;
    const auto& line=c.line;
    const auto distance=loadAt<float>(anim,0x3C);
    const auto axis=loadAt<Vec>(anim,0x20);
    auto origin=loadAt<Vec>(anim,0x10);
    const auto projected=loadAt<std::uint8_t>(anim,0x48);
    if (projected) {
        // Mirror the game's draw-space translation only on the original
        // start for comparison. Never project the rendered point twice.
        if (projected!=1 || !project || !origin.finite()) return result;
        alignas(16) float out[4]{};
        if (project(out,&origin)!=out) return result;
        origin={out[0],out[1],out[2]};
    }
    if (!closePoint(origin,line.origin) ||
        !(std::abs(distance-line.length)<.001f+.001f*line.length) ||
        !closePoint(axis,line.axis,.01f)) return result;
    const auto position=xyz(root->local.translate);
    const auto along=(position-line.origin).dot(axis);
    if (!(along>=-.001f && along<=distance+.001f) ||
        !closePoint(position,line.origin+axis*along,.002f+std::abs(along)*.00001f)) return result;
    const auto t=std::clamp(along/distance,0.f,1.f);
    setXYZ(root->local.translate,position+line.shift*(1.f-t));
    return result;
}
}
