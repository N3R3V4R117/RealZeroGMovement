#pragma once

// Included after the attachment helpers, inside the callback namespace.
// Only the five zero-G FX outlets on the live third-person player are
// eligible. Neither the pack mount nor the animation bones are rotated.
namespace jets {
using Node=RE::NiAVObject;
using Transform=RE::NiTransform;
using ParticleTick=void(*)(Node*,float);
ParticleTick original{};
constexpr auto mirror=1ull<<45;

bool port(std::string_view name) {
    if (name.empty() || name.front()!='F') return false;
    return name=="FXNoGravBoostRight" || name=="FXNoGravBoostLeft" ||
           name=="FXNoGravBoostTop" || name=="FXNoGravBoostBottom" ||
           name=="FXNoGravBoostMiddle";
}

bool mount(const Node& outlet) {
    if (!outlet.parent || outlet.collisionObject.get() || (outlet.flags&mirror)) return false;
    const std::string_view name=outlet.parent->name;
    return name.find("BoostPackFX")!=std::string_view::npos ||
           name=="C_BackPack" || name=="C_BackPack_Twin";
}

bool current(const Frame& f,const Node* root) {
    const auto mask=menuMask.load();
    return f.third && root && f.body==root && f.playerHandle && f.playerHandle!=UINT32_MAX &&
           f.playerPosition && f.playerPosition->finite() && !expired(f) &&
           (!mask || f.held || (f.preview && mask==2));
}

// Called under the player's loadedData read lock. The channel reader
// may run later on an animation worker, where no node is dereferenced.
bool hasOutlet(Node* body,SideJet jet) {
    if (!body || jet==SideJet::none) return false;
    static const RE::BSFixedString left{"FXNoGravBoostLeft"},right{"FXNoGravBoostRight"};
    const auto* outlet=body->GetObjectByName(jet==SideJet::right ? right : left);
    return outlet && mount(*outlet) && attachment::bodyAbove(outlet->parent,body)==body;
}

// These are animation caches only. The game still receives the projected
// movement vector. Give the player's graph local X/Y/Z during a strafe so
// that a banked side command cannot be mistaken for top or bottom thrust.
using Sample=void (*)(void*);
Sample sampleX{},sampleY{},sampleZ{};
Sample nativeX{},nativeY{},nativeZ{};
template<float Vec::* axis>
void sampleMotion(void* channel,Sample previous,Sample native) {
    // Each axis can have a different predecessor. A plugin that looks up
    // the live slot again reaches the original game reader on reentry.
    // A separate actor or a different axis can still update recursively.
    if (!previous) return;
    struct Visit { Visit* parent; void* object; bool forwarded{}; };
    static thread_local Visit* currentReader{};
    for (auto* prior=currentReader;prior;prior=prior->parent) {
        if (prior->object!=channel) continue;
        if (!prior->forwarded && native && native!=previous) {
            prior->forwarded=true;
            native(channel);
        }
        return;
    }
    Visit visit{currentReader,channel};
    struct Reset {
        Visit*& top;
        Visit* saved;
        ~Reset() { top=saved; }
    } reset{currentReader,currentReader};
    currentReader=&visit;
    previous(channel);
    if (!channel) return;
    if (!installed.load() || !published.body.load(std::memory_order_relaxed) || menuMask.load()) return;
    if (axis!=&Vec::x && !published.strafing.load(std::memory_order_relaxed)) return;
    const auto actor=loadAt<std::uintptr_t>(channel,0x18);
    std::scoped_lock guard(published.lock);
    const auto& f=published.frame;
    if (f.sideJet==SideJet::none || f.preview || f.held || !f.camera || !actor ||
        f.owner.actor!=actor || f.generation!=resets.load() || !current(f,f.body)) return;
    const float raw=loadAt<float>(channel,0x0C);
    if (!std::isfinite(raw)) return;
    float value=f.localStrafe.*axis;
    if (f.localStrafe.x==0.f) {
        // Roll is rotation only. Keep the existing side cue, including
        // its dead zone and any stronger native signal on the same side.
        if (axis!=&Vec::x) return;
        const float sign=f.sideJet==SideJet::right ? -1.f : 1.f;
        if (sign*raw>.4f) return;
        value=sign*.41f;
    }
    if (value!=raw) std::memcpy(static_cast<std::byte*>(channel)+0x0C,&value,sizeof value);
}
void onSampleX(void* channel) { sampleMotion<&Vec::x>(channel,sampleX,nativeX); }
void onSampleY(void* channel) { sampleMotion<&Vec::y>(channel,sampleY,nativeY); }
void onSampleZ(void* channel) { sampleMotion<&Vec::z>(channel,sampleZ,nativeZ); }

// Same pivot, head clearance and optional EVA transform as the pack.
// An idle, level player still needs the current unrotated pose to replace
// any rolled world left on a pooled emitter from the preceding frame.
bool display(Transform& world,const Node& body,const Frame& f) {
    const auto native=readPose(world);
    if (!native.valid() || !f.scene.valid()) return false;
    // During EVA the actor may already have returned to scene space
    // by the time the manager samples a still-staged pack (or vice
    // versa). Use the outlet's space when the two are unambiguous.
    const auto distance=[&](Vec center) {
        const auto delta=native.position-center;
        return delta.dot(delta);
    };
    const bool scene=distance(*f.playerPosition)<=16.f;
    const bool staged=f.renderBasis && f.renderBasis->valid() &&
        distance(mapPoint(f.scene,*f.renderBasis,*f.playerPosition))<=16.f;
    if (!scene && !staged) return false;
    const auto motion=scene && staged ? bodyMotion(body,f) : thirdMotion(f,staged);
    if (!motion) return false;
    if (motion->active() && !motion->apply(world)) return false;
    return readPose(world).valid();
}

// Executed immediately AFTER native scene composition on an FX node.
// New position-and-rotation attachments capture this world before a
// BSParticle exists. Its children also inherit the corrected transform.
void outletWorld(Node* node,const Node* expected) {
    if (!port(node->name) || !mount(*node)) return;
    const auto* body=attachment::bodyAbove(node->parent,expected);
    if (!body) return;
    const auto f=published.snapshot();
    if (!current(f,body)) return;
    auto world=node->world;
    if (!display(world,*body,f)) return;
    node->world=world;
}

bool append(Pose& base,const Node& child) {
    if (child.collisionObject.get()) return false;
    if (child.flags&mirror) return true;
    const auto local=readPose(child.local);
    if (!local.valid()) return false;
    base=mapPose({},base,local);
    return base.valid();
}

enum class Result { unrelated, skipped, applied };

// Derive the emitter from the unmodified pack and local offsets every
// time. Either world may already be banked, stale, or still unattached.
// Never integrate roll into last frame's result. A small stack also
// covers intermediate visual nodes without chasing an arbitrary graph.
Result place(Node& particle,const Node* source,const Node* body,const Frame& f) {
    const Node* chain[48];
    unsigned count=0;
    auto* n=source;
    while (n && n!=body && !port(n->name)) {
        if (count==std::size(chain)) return Result::unrelated;
        chain[count++]=n;
        n=n->parent;
    }
    if (!n || n==body) return Result::unrelated;
    if (n->collisionObject.get() || (n->flags&mirror)) return Result::skipped;
    if (!mount(*n)) return Result::unrelated;
    if (!current(f,body)) return Result::skipped;
    auto pose=readPose(n->parent->world);
    if (!pose.valid() || !append(pose,*n)) return Result::skipped;
    while (count) if (!append(pose,*chain[--count])) return Result::skipped;
    if (!append(pose,particle)) return Result::skipped;
    auto target=particle.world;
    writePose(target,pose);
    target.scale=pose.scale;
    if (!display(target,*body,f)) return Result::skipped;
    particle.world=target;
    return Result::applied;
}

// The manager owns each registered particle while sampling its velocity.
// This single pass precedes the parallel effect consumers. Forward dt
// unchanged, then refresh only a live player outlet. No pointer registry,
// work queue or velocity edits under the game lock.
void onTick(Node* particle,float dt) {
    original(particle,dt);
    const auto* expected=published.body.load(std::memory_order_relaxed);
    if (!expected || !particle || !particleTable || !installed.load()) return;
    std::uintptr_t table{};
    std::memcpy(&table,particle,sizeof table);
    if (table!=particleTable || particle->collisionObject.get()) return;
    const Node* retained{};
    std::memcpy(&retained,reinterpret_cast<const std::byte*>(particle)+0x1B0,sizeof retained);
    if (!retained || (particle->parent && particle->parent!=retained)) return;
    // The manager can also hold unattached particles. Only the exact
    // retained source is safe here. An NPC or detached rig always fails.
    if (!port(retained->name)) return;
    const auto* body=attachment::bodyAbove(retained,expected);
    if (!body) return;
    const auto f=published.snapshot();
    place(*particle,retained,body,f);
}
}
