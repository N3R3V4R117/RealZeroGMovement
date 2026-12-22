#pragma once

#include "rig.hpp"
#include "orbit.hpp"
#include "gravity_return.hpp"
#include "errors.hpp"

namespace {
using namespace rzg;
using Clock = std::chrono::steady_clock;
using InputFn = void (*)(void*, const RE::InputEvent*);
using UpdateFn = void* (*)(RE::NiAVObject*, RE::NiUpdateData*);
InputFn processInput;
InputFn baseInput;
UpdateFn updateWorld;
Options options;
const float* realTimeDelta{};
const float* cameraSpeed{};
const float* switchDelay{};

bool eyeCamera(RE::PlayerCamera* camera) {
    return camera && camera->currentState &&
           (camera->IsInFirstPerson() || camera->QCameraEquals(RE::CameraState::kIronSights));
}
std::atomic_bool installed{};
std::atomic_uint menuMask{}, resets{};

// The first two bits are shared with save/load. Keep the event names and
// bits together so an overlay cannot masquerade as a load or an exit.
constexpr std::string_view menuNames[]{
    "MainMenu", "LoadingMenu", "Console", "PauseMenu", "DataMenu", "InventoryMenu",
    "ContainerMenu", "MessageBoxMenu", "FavoritesMenu", "PhotoModeMenu", "GalaxyStarMapMenu",
    "TerminalMenu", "GenesisTerminalMenu", "TextInputMenu", "ChargenMenu", "SleepWaitMenu",
    "DialogueMenu", "BarterMenu", "PickpocketMenu", "BookMenu", "DataSlateMenu",
    "SecurityMenu", "LockpickingMenu", "MissionBoard", "ResearchMenu", "ArmorCraftingMenu",
    "FoodCraftingMenu", "DrugsCraftingMenu", "IndustrialCraftingMenu", "WeaponsCraftingMenu",
    "ShipRefuelMenu"
};
static_assert(std::size(menuNames)<=sizeof(unsigned)*8);
constexpr unsigned menuBit(std::string_view name) {
    for (unsigned i=0;i<std::size(menuNames);++i) if (menuNames[i]==name) return 1u<<i;
    return 0;
}
constexpr unsigned resetMenus=menuBit("MainMenu")|menuBit("LoadingMenu");
constexpr unsigned pauseMenu=menuBit("PauseMenu"), photoMenu=menuBit("PhotoModeMenu");
constexpr unsigned dialogueMenu=menuBit("DialogueMenu");
// Track modal interactions individually so closing a prompt cannot drop
// the storage view behind it. HUD rollover and quick loot are not modals.
constexpr unsigned inventoryMenu=menuBit("InventoryMenu");
constexpr unsigned interactionMenus=menuBit("ContainerMenu")|menuBit("MessageBoxMenu")|
    menuBit("TerminalMenu")|menuBit("GenesisTerminalMenu")|menuBit("TextInputMenu")|
    menuBit("BarterMenu")|menuBit("PickpocketMenu")|menuBit("BookMenu")|menuBit("DataSlateMenu")|
    menuBit("SecurityMenu")|menuBit("LockpickingMenu")|menuBit("MissionBoard")|
    menuBit("ResearchMenu")|menuBit("ArmorCraftingMenu")|menuBit("FoodCraftingMenu")|
    menuBit("DrugsCraftingMenu")|menuBit("IndustrialCraftingMenu")|menuBit("WeaponsCraftingMenu")|
    menuBit("ShipRefuelMenu")|menuBit("SleepWaitMenu")|menuBit("FavoritesMenu");
constexpr unsigned worldMenus=pauseMenu|interactionMenus;
constexpr unsigned poseMenus=worldMenus|photoMenu|dialogueMenu|inventoryMenu|menuBit("DataMenu");
// A transfer can open the inventory pane on top of its own menu.
constexpr unsigned transfers=menuBit("ContainerMenu")|menuBit("BarterMenu")|menuBit("PickpocketMenu");
constexpr unsigned worldMask(unsigned mask,bool transferPane=false) {
    return (transferPane || (mask & transfers)) ? mask & ~inventoryMenu : mask;
}
static_assert(resetMenus==3 && pauseMenu && photoMenu && dialogueMenu);

// The engine owns the three nodes. Addresses are for equality comparisons only.
// No saved pointer is dereferenced, including when a scene is being discarded.
struct CameraStop { Vec nativeEnd{}, safeEnd{}; };
struct Frame {
    RE::NiAVObject* camera{};
    RE::NiAVObject* arms{};
    RE::NiAVObject* body{};
    Pose scene{}, view{};
    Clock::time_point time{};
    bool third{};
    bool rotateWeapons{};
    std::optional<Pose> renderBasis{};
    std::optional<Pose> firstCamera{}, rawArms{};
    std::optional<EyePair> previousEye{};
    std::optional<Vec> playerPosition{};
    std::uint32_t playerHandle{};
    Vec lift{};
    // Unobstructed forward depth at the horizon, without the user zoom.
    float levelDepth{};
    float castRadius{};
    bool castContact{};
    std::optional<CameraStop> cameraStop{};
    bool preview{}, initialBasis{}, held{}, transferPane{};
    SideJet sideJet{};
    Vec localStrafe{};
    Session owner{};
    // Preview frames are sampled outside Pilot::tick. Tag them too so a
    // load invalidates every published root before the next input sample.
    unsigned generation{resets.load(std::memory_order_relaxed)};
    // The dialogue lens is independent of the player body. Speakers
    // keep their native head targets even in a close-up or reverse shot.
    Vec headOffset{0,0,1.6323f};
    RE::NiAVObject* dialogueRoot{};
    bool sights{};
    std::optional<Pose> orbitView{};
    Clock::time_point uprightAt{};
    bool settling() const { return uprightAt!=Clock::time_point{}; }
    const Pose& lensView() const { return third && orbitView ? *orbitView : view; }
    RE::NiAVObject* activeRoot() const { return third ? body : arms; }
    Vec pivot() const {
        return *playerPosition+(dialogueRoot ? headOffset : Vec{0,0,options.flight.bodyPivot});
    }
};
struct Publication {
    std::atomic<RE::NiAVObject*> camera{}, arms{}, body{}, visual{}, dialogue{};
    std::mutex lock;
    Frame frame{};
    std::optional<Pose> lastRender{};
    // Only numeric poses and identity keys survive a pause. Neither the
    // photo camera nor the menu's player preview may replace this basis.
    Frame source{};
    std::atomic_bool holding{}, strafing{};
    bool heldDialogue{},heldInteraction{}; // protected by lock
    // Camera state can precede DialogueMenu. The director may have
    // revealed a different rig between the last flight and this event.
    struct Subject { RE::NiAVObject* body; Vec position,headOffset; };
    std::optional<Subject> speaker{};
    // A cinematic cut or interaction can recreate the player's controller.
    // Carry the view only after refreshMenu validates this same live player.
    bool resumeHeld(Session previous,Session next,std::uint32_t handle) {
        std::scoped_lock guard(lock);
        if (!holding.load() || !(heldDialogue || heldInteraction) || source.generation!=resets.load() ||
            source.owner!=previous || source.playerHandle!=handle ||
            next.actor!=previous.actor || next.cell!=previous.cell || !next.controller) return false;
        source.owner=next;
        return true;
    }
    Clock::time_point returningUntil{};
    void clearPreview() {
        std::scoped_lock guard(lock);
        if (frame.preview) publishLocked({});
    }
    void clearGameplay(bool reset) {
        std::scoped_lock guard(lock);
        if (frame.preview || (!reset && holding.load())) return;
        // Controls may lock one input sample before the menu opens.
        const auto previous=frame;
        publishLocked({});
        if (!reset && previous.owner.actor && !previous.settling()) source=previous;
    }
    void menuChanged(unsigned mask,bool controlGap=false);
    void refreshMenu(bool eventOnly=false,bool controlsBlocked=false);
    void publish(const Frame& f) {
        std::scoped_lock guard(lock);
        publishLocked(f);
    }
private:
    void routeLocked(const Frame& f) {
        strafing.store(f.third && !f.held && f.localStrafe.x!=0.f,std::memory_order_relaxed);
        dialogue.store(f.dialogueRoot,std::memory_order_relaxed);
        camera.store(f.camera, std::memory_order_relaxed);
        arms.store(f.arms, std::memory_order_relaxed);
        body.store(f.third ? f.body : nullptr, std::memory_order_relaxed);
        visual.store(f.activeRoot(),std::memory_order_relaxed);
    }
    void publishLocked(const Frame& f) {
        const bool returning=holding.exchange(false);
        heldDialogue=heldInteraction=false;
        speaker.reset();
        // Player meshes can submit before the camera. Carry the last
        // gameplay space conversion until the new raw lens is sampled.
        std::optional<Pose> restoredBasis;
        if (returning && f.third && f.owner==source.owner && f.generation==source.generation &&
            source.renderBasis && source.renderBasis->valid() && source.scene.valid() && f.scene.valid())
            restoredBasis=mapPose(source.scene,*source.renderBasis,f.scene);
        if (returning || source.owner.actor) source={};
        returningUntil={};
        const bool sameCamera=f.third==frame.third && f.camera && f.camera==frame.camera &&
            f.body==frame.body && f.arms==frame.arms && f.time>=frame.time &&
            f.time-frame.time<std::chrono::milliseconds(300);
        std::optional<EyePair> pair{};
        if (sameCamera && !f.third && f.arms && frame.rawArms && frame.firstCamera &&
            f.playerHandle==frame.playerHandle && f.owner==frame.owner &&
            f.generation==frame.generation && f.sights==frame.sights) {
            pair=EyePair{*frame.rawArms,*frame.firstCamera};
        }
        // A passive task and the input callback can run before the same
        // draw. Keep the last measured pair until a new sample replaces it.
        const bool handoff=sameCamera && frame.preview && frame.playerHandle==f.playerHandle;
        if (handoff && !pair && f.sights==frame.sights) pair=frame.previousEye;
        // Never invalidate a sweep between its two native passes just
        // because a second passive refresh ran before the camera composed.
        if (handoff && f.preview && f.third && !lastRender && frame.castRadius>0) return;
        if (handoff && !lastRender && !frame.initialBasis) lastRender=frame.renderBasis;
        if (returning && sameCamera && !pair && f.sights==frame.sights &&
            f.owner==frame.owner && f.generation==frame.generation && f.playerHandle==frame.playerHandle)
            pair=frame.previousEye;
        // Multiple input polls before a single draw must not invalidate
        // the last matched arm/eye pair or lose the shoulder offset.
        if (sameCamera && !returning && !frame.preview && !f.preview && f.owner.actor &&
            !frame.settling() && !f.settling() && frame.owner==f.owner &&
            frame.generation==f.generation && frame.playerHandle==f.playerHandle) {
            if (!f.third && !pair && !frame.rawArms && !frame.firstCamera && f.sights==frame.sights)
                pair=frame.previousEye;
            if (f.third && !lastRender && frame.renderBasis && frame.renderBasis->valid() &&
                frame.scene.valid() && f.scene.valid() && frame.playerPosition && f.playerPosition) {
                const auto delta=*f.playerPosition-*frame.playerPosition;
                if (delta.dot(delta)<16.f) restoredBasis=mapPose(frame.scene,*frame.renderBasis,f.scene);
            }
        }
        const bool unpaired=returning || restoredBasis || f.preview || f.initialBasis ||
            (sameCamera ? frame.initialBasis : (f.third && f.owner.actor));
        const float depth=sameCamera && f.third && frame.owner==f.owner &&
            frame.playerHandle==f.playerHandle && frame.generation==f.generation ?
            frame.levelDepth : 0.f;
        frame = f;
        frame.levelDepth=depth;
        frame.castRadius=0;
        frame.castContact=false;
        frame.cameraStop.reset();
        frame.firstCamera.reset();
        frame.rawArms.reset();
        frame.previousEye=pair;
        frame.renderBasis=sameCamera && f.third ? lastRender : std::nullopt;
        // Seed collision on the first restored frame or a new third-person rig.
        // The first live camera sample supplies any EVA render transform.
        frame.initialBasis=f.third && !frame.renderBasis && unpaired;
        if (frame.initialBasis) frame.renderBasis=restoredBasis.value_or(f.scene);
        lastRender.reset();
        routeLocked(frame);
    }
public:
    bool matches(RE::NiAVObject* node) const {
        return node == camera.load(std::memory_order_relaxed) ||
               node == arms.load(std::memory_order_relaxed);
    }
    Frame snapshot() {
        std::scoped_lock guard(lock);
        return frame;
    }
    Frame cameraSample(RE::NiAVObject* node,const Pose& raw) {
        std::scoped_lock guard(lock);
        if (frame.held) return frame;
        if (!frame.third && frame.arms==node && raw.valid()) frame.rawArms=raw;
        if (frame.camera==node && raw.valid()) {
            if (frame.third) {
                lastRender=raw;
                // During the handoff native look and landing animation
                // drive the lens again. Never lag the live pose by a draw.
                if (frame.initialBasis || frame.settling()) frame.renderBasis=raw;
            }
            else frame.firstCamera=raw;
        }
        return frame;
    }
} published;

template<class T> Vec xyz(const T& p) { return {p.x, p.y, p.z}; }
template<class T> void setXYZ(T& p, Vec v) { p.x = v.x; p.y = v.y; p.z = v.z; }

bool expired(const Frame& f) {
    if (f.generation!=resets.load()) return true;
    if (f.preview && (menuMask.load() & ~menuBit("LoadingMenu"))) return true;
    if (f.settling() && (Clock::now()>=f.uprightAt || menuMask.load())) return true;
    if (f.held) {
        const auto mask=menuMask.load();
        if (mask & resetMenus) return true;
        // Input and the game clock can both stop for the whole pause.
        if (mask & poseMenus) return false;
    }
    return Clock::now() - f.time > std::chrono::milliseconds(300);
}

Pose readPose(const RE::NiTransform& world) {
    const auto& r = world.rotate.entry;
    return {xyz(r[0]), xyz(r[1]), xyz(r[2]), xyz(world.translate), world.scale};
}

void writePose(RE::NiTransform& world,const Pose& p) {
    auto& r=world.rotate.entry;
    setXYZ(r[0],p.right);
    setXYZ(r[1],p.forward);
    setXYZ(r[2],p.up);
    setXYZ(world.translate,p.position);
}

#include "dialogue.hpp"

// One rigid transform shared by every animated mesh, rigid attachment and
// emitter. Both the live skeleton and any collision-owned nodes stay native.
struct BodyMotion {
    Pose from, to;
    bool active() const {
        const auto delta=[](Vec a,Vec b) { return (a-b).dot(a-b); };
        return delta(from.right,to.right)+delta(from.forward,to.forward)+delta(from.up,to.up)+
               delta(from.position,to.position)>1.e-10f;
    }
    bool apply(RE::NiTransform& world) const {
        auto p=readPose(world);
        const auto turn=[&](Vec v) { return to.world(from.local(v)); };
        p.right=turn(p.right);
        p.forward=turn(p.forward);
        p.up=turn(p.up);
        p.position=to.position+turn(p.position-from.position);
        if (!p.right.finite() || !p.forward.finite() || !p.up.finite() ||
            !p.position.finite() || !std::isfinite(p.scale)) return false;
        writePose(world,p);
        return true;
    }
};

Pose visualView(const Frame& f) {
    if (f.settling() || options.flight.pitchBody) return f.view;
    return turnView(f.scene,0,0,bankOf(f.view)-bankOf(f.scene));
}

std::optional<BodyMotion> thirdMotion(const Frame& f,bool renderSpace) {
    if (!f.third || !f.playerPosition || !f.scene.valid() || !f.view.valid() ||
        (renderSpace && !f.renderBasis)) return {};
    auto from=f.scene;
    auto to=visualView(f);
    from.position=f.pivot();
    to.position=from.position+f.lift;
    if (renderSpace) {
        from=mapPose(f.scene,*f.renderBasis,from);
        to=mapPose(f.scene,*f.renderBasis,to);
    }
    if (!from.valid() || !to.valid()) return {};
    return BodyMotion{from,to};
}

std::optional<BodyMotion> bodyMotion(const RE::NiAVObject& body,const Frame& f) {
    if (&body!=f.activeRoot() || !f.scene.valid() || !f.view.valid()) return {};
    const auto root=readPose(body.world);
    if (!root.valid()) return {};
    if (!f.third) {
        const auto& rig=f.rawArms ? *f.rawArms : root;
        const auto eye=armEye(rig,f.scene,f.previousEye,options.flight.eyeHeight);
        Pose target=f.settling() ? rebase(eye,f.scene,f.view) : f.view;
        // The local arm pass tracks the eye in its own coordinates.
        // Its rigid and skinned submissions must rotate in place.
        target.position=eye.position;
        if (!eye.valid() || !target.valid()) return {};
        return BodyMotion{eye,target};
    }
    // The native animation already includes the camera's aim pitch. Apply
    // only the rotation still needed to reach the pilot's visible view.
    if (!f.playerPosition) {
        auto from=f.scene;
        auto to=visualView(f);
        from.position=root.position+root.up*(root.scale*options.flight.bodyPivot);
        to.position=from.position+f.lift;
        return BodyMotion{from,to};
    }
    bool renderSpace=false;
    if (f.renderBasis) {
        const auto mapped=mapPoint(f.scene,*f.renderBasis,*f.playerPosition);
        const auto sceneGap=root.position-*f.playerPosition;
        const auto renderGap=root.position-mapped;
        const auto sceneD=sceneGap.dot(sceneGap), renderD=renderGap.dot(renderGap);
        const auto mappedUp=f.renderBasis->world(f.scene.local({0,0,1}));
        renderSpace=renderD+.01f<sceneD || (std::abs(renderD-sceneD)<=.01f &&
                    root.up.dot(mappedUp)>root.up.z+.01f);
    }
    return thirdMotion(f,renderSpace);
}

bool applyBodyMotion(RE::NiTransform& world,const RE::NiAVObject& body,const Frame& f) {
    const auto motion=bodyMotion(body,f);
    return motion && motion->active() && motion->apply(world);
}

template<class T> T loadAt(const void* address, std::size_t offset) {
    T value;
    std::memcpy(&value, static_cast<const std::byte*>(address) + offset, sizeof value);
    return value;
}

#include "attachments.hpp"
#include "laser.hpp"
#include "palette.hpp"
#include "bounds.hpp"
#include "trail.hpp"
#include "flash.hpp"
#include "obstruction.hpp"

// Read the animated head only under the player's 3D read lock. Numeric
// offsets are relative to the same sampled root, so motion between ticks
// cannot pull the head in front of or behind the collision envelope.
struct HeadProbe {
    Vec offset{0,0,1.6323f};
    float scale{1};
};
HeadProbe headProbe(RE::NiAVObject* body,float yaw) {
    if (!body) return {};
    static const RE::BSFixedString headName{"C_Head"};
    const auto* head=body->GetObjectByName(headName);
    if (!head || attachment::bodyAbove(head,body)!=body) return {};
    const auto root=readPose(body->world);
    if (!root.valid() || root.scale<.75f || root.scale>1.3f) return {};
    Vec delta=xyz(head->world.translate)-root.position;
    if (root.up.z<.999f && std::isfinite(yaw))
        delta=turnView({},yaw,0,0).world(root.local(delta));
    const auto size=delta.dot(delta);
    if (!delta.finite() || size<.25f || size>6.25f || delta.z<.35f) return {};
    return {delta,root.scale};
}


// This slot composes world from local and parent, updates previousWorld and returns
// before child traversal. Apply the visual rotation to the freshly composed result.
// This also works inside the spacewalk camera's temporary scene-to-render transform.
__declspec(noinline) void applyPlayerRoot(RE::NiAVObject* node) {
    // A speaker cut can precede both the UI event and the next input.
    // Keep this parent native so the lens never inherits a second roll.
    if (node==published.camera.load(std::memory_order_relaxed) &&
        (conversation::earlyShot(node) || (conversation::cinematic.load(std::memory_order_relaxed) &&
                                         (menuMask.load() & dialogueMenu)))) return;
    const auto native=readPose(node->world);
    const auto f = published.cameraSample(node,native);
    if (expired(f) || !native.valid() || node->collisionObject.get() || (node->flags & (1ull<<45)))
        return;
    if (node==f.arms) {
        // Only record native arm data. Editing this root also moves the
        // animated eye which supplies the next camera, creating feedback.
        return;
    }
    if (node!=f.camera || node->parent) return;
    const auto& basis=f.renderBasis ? *f.renderBasis : native;
    auto p=(f.third || f.settling()) ? rebase(basis,f.scene,f.lensView()) : f.view;
    // The native first-person pass already positions the animated lens.
    // Moving this origin relative to the arm pass creates roll parallax.
    p.position=native.position;
    if (f.third && f.playerPosition && f.renderBasis) {
        const auto pivot=mapPoint(f.scene,basis,f.pivot());
        const auto boom=native.position-pivot;
        // Reject bad pairs at teleports or during camera transitions.
        if (boom.dot(boom)<400.f) {
            p=orbit(native,p,pivot);
            p.position=p.position+basis.world(f.scene.local(f.lift))*(basis.scale/f.scene.scale);
            obstruction::finishOrbit(f,native,basis,p);
        }
    }
    if (p.valid()) {
        writePose(node->world,p);
    }
}

void afterWorld(RE::NiAVObject* node) {
    if (node && installed.load(std::memory_order_relaxed)) {
        if (published.matches(node)) applyPlayerRoot(node);
        else if (const auto* body=published.body.load(std::memory_order_relaxed);
                 body && node!=body && node->parent) jets::outletWorld(node,body);
    }
}

// Geometry API v1. The native-only path is also used by the separate
// BSFadeNode table. No foreign handler sees an unrelated class.
void* onWorld(RE::NiAVObject* node, RE::NiUpdateData* data) {
    auto* result=updateWorld(node,data);
    afterWorld(node);
    return result;
}

// This distinct callback is never advertised as a native V1 route.
// A previous NiNode plugin gets the actual game arguments first. Keep
// its result, including any edits to unrelated objects. A mod can use
// virtual dispatch again to reach the original implementation. Resolve
// that cycle per node so a real child update still gets both handlers.
UpdateFn precedingWorld{};
void* onSharedWorld(RE::NiAVObject* node, RE::NiUpdateData* data) {
    struct Visit {
        Visit* parent;
        RE::NiAVObject* object;
        bool forwarding{};
        void* result{};
    };
    static thread_local Visit* active{};
    for (auto* prior=active;prior;prior=prior->parent) {
        if (prior->object!=node) continue;
        if (!prior->forwarding) {
            prior->forwarding=true;
            prior->result=updateWorld(node,data);
        }
        return prior->result;
    }
    Visit visit{active,node};
    struct Reset {
        Visit*& top;
        Visit* previous;
        ~Reset() { top=previous; }
    } reset{active,active};
    active=&visit;
    auto* result=precedingWorld(node,data);
    afterWorld(node);
    return result;
}

// The game adapter owns file I/O and main-thread placement. These hooks
// carry the full pilot basis across a successful load, never between cells
// during ordinary flight. Menus pause input without discarding a save pose.
struct SaveBridge {
    void (*capture)(RE::PlayerCharacter*,const Pose&,bool,FlightMode){};
    std::optional<Pose> (*resume)(RE::PlayerCharacter*,Session,bool,FlightMode&){};
    void (*forget)(){};
    void (*cancelLoad)(){};
    void (*prepare)(){};
    bool (*awaitingName)(){};
    void (*viewApplied)(RE::PlayerCharacter*,Session,const Pose&,unsigned){};
} saveBridge;

// Both paths sample only the current player's live roots. No actor or
// camera pointers are carried over from the save or the previous session.
std::optional<Frame> playerFrame(RE::PlayerCharacter* player,RE::NiAVObject* viewRoot,bool first,
                                 const Pose& scene,const Pose& view,Clock::time_point now,
                                 SideJet requested=SideJet::none,
                                 Clock::time_point uprightAt={}) {
    HeadProbe head{};
    SideJet outlet{};
    RE::NiAVObject* body{};
    {
        auto data = player->loadedData.LockRead();
        if (*data) body = (*data)->data3D.get();
        if (body && body!=viewRoot) {
            // Seed a first-person reveal too, for a menu before the first
            // dialogue tick. Only ever query live 3D under its read lock.
            head=headProbe(body,player->GetAngleZ());
            if (!first && requested!=SideJet::none && jets::hasOutlet(body,requested)) outlet=requested;
        }
    }
    RE::NiAVObject* arms{};
    // The PlayerCharacter tail in this CommonLibSF snapshot predates the supported build.
    std::memcpy(&arms, reinterpret_cast<const std::byte*>(player) + 0xDE8, sizeof arms);
    if (arms == body) arms = nullptr;
    const auto position=xyz(player->GetPosition());
    if (!position.finite() || (viewRoot && (viewRoot==body || viewRoot==arms))) return {};
    Frame frame{viewRoot,arms,body,scene,view,now,!first};
    frame.playerPosition=position;
    frame.headOffset=head.offset;
    frame.playerHandle=player->nativeHandle;
    frame.sideJet=outlet;
    frame.uprightAt=uprightAt;
    if (!first) frame.lift=headClearance(scene,visualView(frame),head.offset,options.flight.bodyPivot,head.scale).lift;
    return frame;
}

std::optional<Frame> makePreview(RE::PlayerCharacter* player,const Pose& view) {
    if (!player || player!=RE::PlayerCharacter::GetSingleton() || !player->IsPlayerRef() ||
        !player->nativeHandle || !view.valid()) return {};
    auto* camera=RE::PlayerCamera::GetSingleton();
    if (!camera || !camera->currentState || !camera->cameraRoot || !targetsPlayer(camera,player)) return {};
    const bool first=eyeCamera(camera);
    auto* root=camera->cameraRoot.get();
    if ((!first && !camera->IsInThirdPerson()) || root->parent) return {};
    const auto scene=readPose(root->local);
    if (!scene.valid()) return {};
    auto frame=playerFrame(player,root,first,scene,view,Clock::now());
    if (frame) {
        frame->preview=true;
        frame->sights=first && camera->QCameraEquals(RE::CameraState::kIronSights);
    }
    return frame;
}

#include "console_switch.hpp"
#include "menu_pose.hpp"
#include "switch_item.hpp"
#include "reach.hpp"

struct Pilot {
    Flight flight;
    FreeOrbit orbitState;
    std::optional<GravityReturn> leveling;
    Clock::time_point last{};
    std::optional<Clock::time_point> normalSince;
    unsigned generation{};
    bool padModifier{}, keyModifier{}, publishedFrame{}, toggleDown{};
    Clock::time_point restoredUntil{};

    void suspend(bool reset) {
        flight.stopDrift();
        if (publishedFrame || (reset && (flight.owner.actor || published.holding.load()))) published.clearGameplay(reset);
        orbitState.reset();
        leveling.reset();
        publishedFrame = false;
        padModifier = keyModifier = false;
        last = {};
        if (reset) {
            if (flight.owner.actor || switchItem.pending.load()) switchItem.clear();
            restoredUntil={};
            if (saveBridge.forget) saveBridge.forget();
            flight.reset();
        }
    }

    // Never carry a release into another cell, load, player or camera.
    // The controller can be replaced when gravity changes, so only its
    // current live identity is put on the newly sampled visual frame.
    bool sameView(const Frame& prior,Session owner,RE::PlayerCharacter* player,
                  RE::NiAVObject* root,bool first) const {
        if (!publishedFrame || prior.held || prior.preview || prior.dialogueRoot ||
            prior.generation!=generation || prior.camera!=root || prior.third==first ||
            prior.owner.actor!=owner.actor || prior.owner.cell!=owner.cell ||
            prior.playerHandle!=player->nativeHandle || !prior.playerPosition ||
            !prior.scene.valid() || !prior.view.valid() || !prior.lensView().valid() ||
            expired(prior)) return false;
        const auto delta=xyz(player->GetPosition())-*prior.playerPosition;
        return delta.dot(delta)<16.f;
    }

    bool returnUpright(RE::PlayerCharacter* player,RE::NiAVObject* root,bool first,
                       bool sights,Session owner,Clock::time_point now) {
        const auto prior=published.snapshot();
        if (!sameView(prior,owner,player,root,first) || prior.settling()!=leveling.has_value())
            return false;
        const auto native=readPose(root->local);
        if (!native.valid()) return false;
        auto deadline=prior.uprightAt;
        if (!leveling) {
            if (flight.owner!=prior.owner) return false;
            const auto body=first ? prior.view : visualView(prior);
            leveling=GravityReturn::start(native,body,prior.lensView());
            if (!leveling->duration) return false;
            if (!first && !options.flight.pitchBody)
                leveling->heading=ViewCorrection::between(native,prior.view);
            deadline=now+std::chrono::duration_cast<Clock::duration>(
                std::chrono::duration<float>(leveling->duration));
            // Gravity, input, flight effects and saves are already native.
            // Only a short-lived visual correction survives this tick.
            flight.reset();
            orbitState.reset();
            padModifier=keyModifier=false;
            last={};
            if (saveBridge.forget) saveBridge.forget();
        } else {
            const float dt=realTimeDelta ? *realTimeDelta : 0.f;
            if (std::isfinite(dt) && dt>0) leveling->elapsed+=dt;
            const auto left=std::chrono::duration<float>(deadline-now).count();
            leveling->elapsed=std::max(leveling->elapsed,leveling->duration-left);
        }
        const float weight=leveling->remaining();
        if (!(weight>0)) return false;
        const auto view=leveling->body.apply(native,weight);
        auto frame=playerFrame(player,root,first,native,view,now,SideJet::none,deadline);
        if (!frame || frame->activeRoot()!=prior.activeRoot() || !view.valid()) return false;
        if (!first && (prior.orbitView || !options.flight.pitchBody))
            frame->orbitView=leveling->lens.apply(native,weight);
        frame->sights=sights;
        frame->owner=owner;
        frame->generation=generation;
        frame->initialBasis=!first;
        if (resets.load()!=generation || menuMask.load()) return false;
        published.publish(*frame);
        return true;
    }

    void tick(std::byte* manager, const RE::InputEvent* events) {
        // Track edges even when a menu has paused steering.
        const bool key=held(options.toggleKey);
        const bool request=key && !toggleDown;
        toggleDown=key;
        const auto paused=[&](bool reset,const char* why) {
            if (request && focused() && !(menuMask.load() & menuBit("Console")))
                errors::log.note("Hotkey",why);
            if (consoleSwitch.pending.load()) {
                if (reset) consoleSwitch.cancel(why);
                else consoleSwitch.poll(why);
            }
            suspend(reset);
        };
        const auto generationNow = resets.load();
        if (generation != generationNow) {
            suspend(true);
            normalSince.reset();
            generation = generationNow;
        }
        auto* camera = RE::PlayerCamera::GetSingleton();
        const bool specialCamera=photoCameraActive(camera) || conversation::active(camera);
        const bool blocked=manager[0x1D4]==std::byte{};
        // Controls can lock before the first menu notification. Keep the
        // last live view through that draw, including HUD-only interactions.
        if (specialCamera && !published.holding.load()) published.menuChanged(menuMask.load());
        if (published.holding.load()) published.refreshMenu(false,blocked);
        else if (!specialCamera && blocked && publishedFrame && !menuMask.load() && focused() &&
                 camera && camera->currentState && camera->cameraRoot &&
                 (eyeCamera(camera) || camera->IsInThirdPerson())) {
            auto* actor=RE::PlayerCharacter::GetSingleton();
            if (actor && targetsPlayer(camera,actor)) published.menuChanged(0,true);
        }
        if (specialCamera || menuMask.load() || blocked ||
            (saveBridge.awaitingName && saveBridge.awaitingName())) {
            paused(false,specialCamera || menuMask.load() ? errors::menu : "Movement controls are locked or loading.");
            if (saveBridge.prepare) saveBridge.prepare();
            return;
        }
        const bool returning=published.holding.load();
        if (returning && (!camera || !camera->currentState || !camera->cameraRoot ||
            camera->QCameraEquals(RE::CameraState::kTween))) return paused(false,errors::wait);
        auto* player = RE::PlayerCharacter::GetSingleton();
        if (!player || !player->IsPlayerRef() || !player->parentCell || !camera || !camera->currentState ||
            !camera->cameraRoot) return paused(true,"Player or camera unavailable.");
        const bool zero=player->IsInZeroGravity();
        const bool weightless=zero && player->GetGravityScale()==0.f;
        if (!targetsPlayer(camera,player)) {
            published.clearPreview();
            return paused(!weightless,"The active camera is following another target.");
        }
        if (!weightless) {
            if (flight.owner.actor || switchItem.pending.load()) switchItem.clear();
            restoredUntil={};
            if (published.camera.load() && !publishedFrame) published.clearPreview();
            // Allow short transitions during ship reconstruction, then retire
            // an unused load before the user enters an unrelated zero-G area.
            if (saveBridge.cancelLoad && (camera->IsInFirstPerson() || camera->IsInThirdPerson())) {
                const auto current=Clock::now();
                if (!normalSince) normalSince=current;
                else if (*normalSince!=Clock::time_point::max() &&
                         current-*normalSince>=std::chrono::seconds(5)) {
                    saveBridge.cancelLoad();
                    normalSince=Clock::time_point::max();
                }
            }
            if (!publishedFrame || returning) return paused(true,zero ? errors::scale : errors::gravity);
            if (request && focused()) errors::log.note("Hotkey",zero ? errors::scale : errors::gravity);
            consoleSwitch.cancel(zero ? errors::scale : errors::gravity);
        } else normalSince.reset();
        const bool first = eyeCamera(camera);
        if (!first && !camera->IsInThirdPerson())
            return paused(!weightless || (!camera->QCameraEquals(RE::CameraState::kPCTransition) &&
                          !camera->QCameraEquals(RE::CameraState::kTween)),
                          "Switch to normal first- or third-person view.");
        auto* process = player->currentProcess;
        auto* middle = process ? process->middleHigh : nullptr;
        auto* controller = middle ? middle->charController.get() : nullptr;
        // A menu may briefly leave the player without a live controller.
        // Wait for it before handing control back to flight.
        if (!controller && returning) return paused(false,errors::wait);
        if (!controller || static_cast<RE::TESObjectREFR*>(player)->IsDead(false) ||
            player->IsInWater() || player->IsParalyzed())
            return paused(true,"Player physics unavailable, dead, in water or paralyzed.");
        if (!focused()) return paused(!weightless,"The game window is not in focus.");
        const auto now=Clock::now();
        const Session owner{reinterpret_cast<uintptr_t>(player), reinterpret_cast<uintptr_t>(player->parentCell),
                            reinterpret_cast<uintptr_t>(controller)};
        auto* viewRoot=camera->cameraRoot.get();
        if (viewRoot->parent) return paused(!weightless,"An attached camera is controlling the view.");
        const bool sights=first && camera->QCameraEquals(RE::CameraState::kIronSights);
        if (!weightless) {
            if (!returnUpright(player,viewRoot,first,sights,owner,now)) suspend(true);
            return;
        }
        if (leveling) {
            // A brief pulse of gravity can end before we reach upright.
            // Start flying again from the visible angle, with no stale input.
            const auto prior=published.snapshot();
            if (prior.settling() && sameView(prior,owner,player,viewRoot,first)) {
                flight.owner=owner;
                const auto view=leveling->heading ?
                    leveling->heading->apply(prior.scene,leveling->remaining()) : prior.view;
                flight.view={view.right,view.forward,view.up};
                // Gravity briefly returned. Hold the visible angle and
                // resume normal controls even if the turn was interrupted.
                flight.mode={true,0.f};
                flight.recoverLock();
                if (prior.orbitView) orbitState.offset=rebase({},flight.view,*prior.orbitView);
            }
            leveling.reset();
        }
        // TogglePOV is resolved by the native input handler, including
        // rebound controls, tap timing and automatic first/third switches.
        const bool pov=manager[0xB2]!=std::byte{};
        const auto duration=loadAt<float>(manager,0xAC);
        const auto delay=switchDelay ? *switchDelay : .25f;
        const bool orbiting=pov && !first && std::isfinite(duration) &&
            duration>(std::isfinite(delay) && delay>=0.f ? delay : .25f);
        const float elapsed=std::chrono::duration<float>(now-last).count();
        const float dt=returning || last==Clock::time_point{} ? 0.f : (realTimeDelta ? *realTimeDelta : elapsed);
        const float speed=cameraSpeed && *cameraSpeed>=.1f && *cameraSpeed<=20.f ? *cameraSpeed : 3.f;
        last = now;
        if (returning && flight.owner!=owner &&
            published.resumeHeld(flight.owner,owner,player->nativeHandle)) flight.owner=owner;
        // A freshly loaded ship may replace its controller after the
        // first draw. Preserve only the view for this same live player.
        if (flight.owner!=owner && now<restoredUntil && !returning &&
            flight.owner.actor==owner.actor && flight.owner.cell==owner.cell &&
            sameView(published.snapshot(),owner,player,viewRoot,first)) {
            flight.owner=owner;
            restoredUntil={};
        }
        const bool entered = flight.owner != owner;
        if (entered) restoredUntil={};
        if (entered) padModifier=keyModifier=false;
        // Read mapped Sprint after the game handles the original event.
        // Keep separate latches so one device's release cannot cancel another.
        using Device=RE::InputEvent::DeviceType;
        for (auto e=events; e; e=e->next) {
            const bool pad=e->deviceType==Device::kGamepad;
            if (!pad && e->deviceType!=Device::kKeyboard && e->deviceType!=Device::kMouse) continue;
            auto& down=pad ? padModifier : keyModifier;
            if (e->eventType==RE::InputEvent::EventType::kDeviceConnect) down=false;
            if (e->eventType!=RE::InputEvent::EventType::kButton) continue;
            const auto* button=static_cast<const RE::ButtonEvent*>(e);
            if (std::string_view(button->strUserEvent)=="Sprint")
                down=!button->disabled && button->value>0;
        }
        const bool keyboardModifier = options.toggleKey!=options.strafeKey && held(options.strafeKey);
        const bool modifier = (padModifier && options.padSprint) ||
                              (keyModifier && options.keySprint) || keyboardModifier;
        auto settings = options.flight;
        // The game still handles Sprint. Never convert a forward sprint into upward thrust.
        settings.verticalThrusters &= keyboardModifier;
        Axes axes{};
        // PlayerControls::Manager has already dispatched the events and applied sensitivity.
        // Only the current move XYZ and look XY are remapped. The input history is native.
        std::memcpy(&axes, manager + 0x58, sizeof axes);
        const auto scene=readPose(viewRoot->local);
        const float yaw=movementYaw(player,camera,first);
        const bool level=!flight.mode.normalMode && options.levelKey!=options.toggleKey && held(options.levelKey);
        bool resumed=false;
        if (saveBridge.resume && scene.valid() && axes.valid() && std::isfinite(yaw)) {
            const bool idle=!level && !pov && axes.move.dot(axes.move)<1.e-6f &&
                std::abs(axes.lookRight)<.001f && std::abs(axes.lookUp)<.001f;
            if (const auto restored=saveBridge.resume(player,owner,idle,flight.mode)) {
                flight.owner=owner;
                flight.view=*restored;
                flight.recoverLock();
                restoredUntil=now+std::chrono::milliseconds(500);
                resumed=true;
            }
        }
        if (entered || resumed || returning) { orbitState.reset(); flight.stopDrift(); }
        // Favorites can equip and release the item while controls are blocked.
        // Retain it across menu-only ticks, but never across a new flight or load.
        if (entered || resumed) switchItem.clear();
        const bool ready=publishedFrame && !entered && !returning && !resumed &&
                         !pov && !orbitState.offset && !menuMask.load();
        const bool selected=ready && switchItem.consume(owner,player->nativeHandle,generation);
        if (!ready && (request || consoleSwitch.pending.load())) {
            const auto* why=pov || orbitState.offset ? errors::orbit : errors::wait;
            if (request) errors::log.note("Hotkey",why);
            if (consoleSwitch.pending.load()) consoleSwitch.poll(why);
        }
        const bool forced=ready && consoleSwitch.consume(owner,player->nativeHandle,generation);
        const bool switching=ready && (request || selected || forced);
        const auto previousMode=flight.mode;
        const bool previousLock=flight.tiltedLock;
        if (switching) flight.switchMode();
        const auto rejected=[&](bool reset) {
            if (switching && !reset) {
                flight.mode=previousMode;
                flight.tiltedLock=previousLock;
            }
            if (forced) consoleSwitch.result=errors::frame;
            if (forced || selected || request || !scene.valid() || !axes.valid())
                errors::log.note(forced ? "RZGToggle" : selected ? "Radio" : request ? "Hotkey" : "Movement",
                                 errors::frame);
            consoleSwitch.cancel(errors::frame);
            suspend(reset);
        };
        // Translation uses the new controls immediately. Keep the exact pose for this draw.
        const bool keepView=resumed || switching;
        const float seconds=keepView ? 0.f : dt;
        orbitState.step(orbiting && !keepView,axes,seconds,speed);
        if ((pov || keepView) && axes.valid()) axes.lookRight=axes.lookUp=0.f;
        if (!flight.step(owner, axes, seconds, modifier, level && !keepView, settings,scene,speed,first,yaw))
            return rejected(true);
        // The native third-person orbit integrates the very same look
        // rates. Do not feed it any second orbit or tracker correction.
        if (pov) axes.lookRight=axes.lookUp=0.f;
        auto built=playerFrame(player,viewRoot,first,scene,flight.view,now,flight.sideJet);
        if (!built || resets.load()!=generation) return rejected(true);
        if (menuMask.load()) return rejected(false);
        auto& frame=*built;
        frame.owner=owner;
        frame.generation=generation;
        if (frame.sideJet!=SideJet::none) frame.localStrafe=flight.localStrafe;
        frame.initialBasis=resumed || returning;
        frame.sights=sights;
        frame.orbitView=orbitState.lens(flight.view);
        frame.rotateWeapons=flight.rotatesWeapons();
        if (entered && !resumed) published.publish({});
        published.publish(frame);
        if (resumed && saveBridge.viewApplied)
            saveBridge.viewApplied(player,owner,frame.view,generation);
        if (saveBridge.capture) saveBridge.capture(player,flight.view,!first,flight.mode);
        publishedFrame = true;
        std::memcpy(manager + 0x58, &axes, sizeof axes);
        if (forced) consoleSwitch.result=flight.mode.normalMode ? "Angle locked. Strafe active." :
                                                                  "Free rotation active.";
    }
} pilot;

void onInput(void* manager, const RE::InputEvent* events) {
    // An earlier input mod can dispatch through the current slot again.
    // Break that cycle at the verified vanilla handler. Only the outer
    // dispatch consumes a hotkey, remaps axes or publishes a flight frame.
    static thread_local unsigned depth{};
    if (depth>=2) return; // The vanilla entry itself may be redirected.
    struct Guard { unsigned& count; ~Guard() { --count; } } guard{depth};
    if (++depth==2) {
        if (baseInput && baseInput!=processInput) baseInput(manager,events);
        return;
    }
    processInput(manager,events);
    if (installed.load()) pilot.tick(static_cast<std::byte*>(manager),events);
}

}

namespace {
bool currentFlight(const Frame& f,const void* state,const RE::PlayerCharacter* actor) noexcept {
    if (!installed.load() || !state || !actor || !published.body.load() ||
        !obstruction::liveState || actor!=RE::PlayerCharacter::GetSingleton()) return false;
    if (f.settling() || !f.third || !f.body || !f.camera || !f.playerHandle || expired(f) ||
        f.generation!=resets.load() || (worldMask(menuMask.load(),f.transferPane) & ~(f.preview ? 2u : (f.held ? worldMenus : pauseMenu))) ||
        (!f.preview && f.owner.actor!=reinterpret_cast<uintptr_t>(actor))) return false;
    auto* camera=RE::PlayerCamera::GetSingleton();
    return camera && camera->currentState && camera->IsInThirdPerson() &&
        camera->cameraRoot.get()==f.camera && targetsPlayer(camera,actor) &&
        actor->nativeHandle==f.playerHandle && obstruction::liveState(camera,f)==state;
}

#include "depth.hpp"
}

// Called immediately after the solver has stored the smoothed position.
// The bridge replays the state comparison and leaves the subsequent
// camera/actor contact dispatch entirely to the game and other plugins.
extern "C" void RZGFinalSweep(void* state) noexcept {
    if (!installed.load() || !published.body.load() || !obstruction::liveState ||
        !state || loadAt<std::uint32_t>(state,0x50)==6) return;
    const auto f=published.snapshot();
    if (!obstruction::activeMenu(f)) return;
    if (auto* camera=loadAt<void*>(state,0x48)) obstruction::checkFinal(camera,state,f);
}

extern "C" bool RZGUseFullDistance(const void* state,const RE::PlayerCharacter* actor) noexcept {
    return installed.load() && published.body.load() && currentFlight(published.snapshot(),state,actor);
}

// The game's frame-height call runs after the near and far camera
// requests are assembled and before either collision path reads them.
extern "C" float RZGRequestHeight(RE::TESObjectREFR* actor,void* state) noexcept {
    const float result=depth::originalHeight(actor);
    auto* player=RE::PlayerCharacter::GetSingleton();
    if (installed.load() && actor && actor==player && state && published.body.load()) {
        const auto f=published.snapshot();
        if (currentFlight(f,state,player)) depth::prepare(state,player,f);
    }
    return result;
}

#include "throw_view.hpp"
#include "shot_view.hpp"
