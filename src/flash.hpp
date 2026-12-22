#pragma once

// Starfield 1.16.244. The two callers of the flash solver own separate
// 64-byte results, one for the visible root (and light), one for particles.
// The firing socket is selected by the game for this shot. Never replace it
// with a weapon-wide centre or retain an actor or socket between updates.
namespace flash {
using Node=RE::NiAVObject;
using Transform=RE::NiTransform;
using Actor=RE::TESObjectREFR;
using Solve=void (*)(void*,Actor*,Transform*);
using Refresh=void (*)(void*,Actor*,bool);
Solve original{};
Refresh refresh{};
bool enabled{};
std::uintptr_t nodeTable{};

// Some particle layers follow a private sibling of the muzzle instead of
// using the packet XYZ. The engine creates it at 1B36049, copies the
// socket local pose and updates it at 1B371E9. Give just that update a
// temporary local pose. Restore it before leaving the native call.
struct Scope {
    void* record;
    Actor* owner;
    Scope* previous;
    Node* anchor{};
    Transform before{},placed{};
    ~Scope();
};
thread_local Scope* current{};

Scope::~Scope() {
    current=previous;
    if (anchor && loadAt<Node*>(record,0x60)==anchor &&
        !std::memcmp(&anchor->local,&placed,sizeof placed)) anchor->local=before;
}

void onRefresh(void* record,Actor* actor,bool update) {
    if (!update || !nodeTable || !published.visual.load(std::memory_order_relaxed))
        return refresh(record,actor,update);
    Scope scope{record,actor,current};
    current=&scope;
    refresh(record,actor,update);
}

void placeAnchor(void* record,const Node& socket,const Frame& f,const Node& root) {
    if (!nodeTable || !socket.parent) return;
    auto* anchor=loadAt<Node*>(record,0x60);
    if (!anchor || anchor==&socket || anchor==&root || anchor==socket.parent ||
        anchor==loadAt<Node*>(record,0x58) || loadAt<std::uintptr_t>(anchor,0)!=nodeTable ||
        anchor->parent!=socket.parent || anchor->collisionObject.get() || (anchor->flags&(1ull<<45)) ||
        std::memcmp(&anchor->local,&socket.local,sizeof(Transform))) return;
    // The particle parent lives on the weapon rig even when the effect
    // request itself was rebased into a different cell by the native solver.
    auto moved=socket.world;
    const auto motion=laser::socketMotion(root,f,readPose(moved));
    if (!motion || !motion->active() || !motion->apply(moved) || !readPose(moved).valid()) return;
    if (!current || current->record!=record) {
        // A primed burst can be submitted before the first tree update.
        // Start from the raw socket every time, never the last flash world.
        writePose(anchor->world,readPose(moved));
        return;
    }
    const auto parent=readPose(socket.parent->world);
    if (current->anchor || !parent.valid()) return;
    const auto local=mapPose(parent,{},readPose(moved));
    if (!local.valid()) return;
    current->anchor=anchor;
    current->before=current->placed=anchor->local;
    writePose(current->placed,local);
    anchor->local=current->placed;
}

std::optional<BodyMotion> motionFor(const Node& root,const Frame& f,const Pose& solved,
                                    const Pose& socket) {
    if (!solved.valid() || !socket.valid()) return {};
    if (f.renderBasis && f.renderBasis->valid() && !trail::closePoint(solved.position,socket.position)) {
        // The native cross-cell branch at 1B36EBE can return a pose in
        // the other space. Confirm the mapping with this exact socket.
        const auto& render=*f.renderBasis;
        const auto from=laser::socketMotion(root,f,socket);
        if (!from) return {};
        const auto mapped=[&](const Pose& a,const Pose& b) {
            return BodyMotion{mapPose(a,b,from->from),mapPose(a,b,from->to)};
        };
        if (trail::closePoint(solved.position,mapPoint(f.scene,render,socket.position),.005f))
            return mapped(f.scene,render);
        if (trail::closePoint(solved.position,mapPoint(render,f.scene,socket.position),.005f))
            return mapped(render,f.scene);
    }
    return laser::socketMotion(root,f,solved);
}

void onSolve(void* record,Actor* actor,Transform* result) {
    original(record,actor,result);
    if (!enabled || !record || !actor || !result || !installed.load() || menuMask.load() ||
        !published.visual.load(std::memory_order_relaxed)) return;
    const auto f=published.snapshot();
    if (!f.rotateWeapons || f.held || f.preview || f.orbitView || f.dialogueRoot || f.settling() ||
        f.owner.actor!=reinterpret_cast<std::uintptr_t>(actor) || !f.activeRoot() ||
        !f.playerHandle || f.playerHandle==UINT32_MAX || !f.playerPosition ||
        !f.playerPosition->finite() || expired(f) || loadAt<unsigned>(record,0x88)!=f.playerHandle) return;
    const auto* socket=loadAt<const Node*>(record,0x68);
    if (!socket || socket==f.activeRoot()) return;
    const auto* root=attachment::bodyAbove(socket,f.activeRoot());
    if (!root) return;
    const auto raw=readPose(socket->world), solved=readPose(*result);
    const auto motion=motionFor(*root,f,solved,raw);
    if (!motion || !motion->active()) return;
    auto moved=*result;
    if (!motion->apply(moved) || !readPose(moved).valid()) return;
    // Bit 15 of the projectile flags requests the live projectile's axes.
    // Those already include shot rotation. When the projectile is missing
    // the solver leaves the original socket axes and they still need a turn.
    // The cross-cell branch returns before the projectile override. Only
    // consider an override at the exact copied socket position.
    if (loadAt<std::uint8_t>(record,0x99) && trail::closePoint(raw.position,solved.position,.00001f) &&
        (!trail::closePoint(raw.forward,solved.forward,.00001f) ||
         !trail::closePoint(raw.up,solved.up,.00001f))) moved.rotate=result->rotate;
    *result=moved;
    if (!current || current->owner==actor) placeAnchor(record,*socket,f,*root);
}
}
