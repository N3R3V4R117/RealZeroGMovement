// Exercise the actual input / menu / scene callbacks with small local engine doubles.
// No Starfield, SFSE or CommonLib code is loaded by this executable.
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <cstdlib>
#include <iostream>
#include <limits>
#include <mutex>
#include <string_view>
#include "options.hpp"
#include "cinematic.hpp"

namespace rzg {
bool foreground=true, alt=false, home=false;
int pressedKey{};
bool focused() { return foreground; }
bool held(int vk) { return vk==164 ? alt : vk==36 ? home : vk && vk==pressedKey; }
}
namespace RE {
template<class T> struct Ptr {
    T* ptr{};
    T* get() const { return ptr; }
    explicit operator bool() const { return ptr != nullptr; }
};
struct NiUpdateData {};
struct alignas(16) NiTransform {
    struct Axis { float x, y, z, w; };
    struct { Axis entry[3]{{1,0,0,7},{0,1,0,8},{0,0,1,9}}; } rotate;
    rzg::Vec translate{};
    float scale{1};
};
static_assert(sizeof(NiTransform)==64);
using BSFixedString=std::string_view;
struct NiAVObject {
    std::uintptr_t table{}, unused{};
    NiTransform world, local;
    struct { rzg::Vec center{}; float radius{}; } worldBound;
    std::string_view name{};
    NiAVObject* parent{};
    Ptr<int> collisionObject;
    unsigned long long flags{};
    NiAVObject *child{}, *sibling{};
    NiAVObject* GetObjectByName(const BSFixedString& key) {
        if (name==key) return this;
        for (auto* n=child; n; n=n->sibling)
            if (auto* match=n->GetObjectByName(key)) return match;
        return nullptr;
    }
};
enum class CameraState { kFirstPerson, kThirdPerson, kIronSights, kPCTransition, kFlight, kFurniture, kPhotoMode, kTween, kDialogue };
struct PlayerCamera {
    static PlayerCamera* GetSingleton() { static PlayerCamera camera; return &camera; }
    CameraState mode{CameraState::kFirstPerson};
    bool currentState{true};
    std::uint32_t target{0x42};
    Ptr<NiAVObject> cameraRoot;
    std::byte cameraFields[0x300]{}; // native collision skip fields in depth tests
    bool IsInFirstPerson() { return mode==CameraState::kFirstPerson; }
    bool IsInThirdPerson() { return mode==CameraState::kThirdPerson; }
    bool QCameraEquals(CameraState requested) { return mode==requested; }
};
struct Loaded {
    Ptr<NiAVObject> data3D;
    Loaded* self{this};
    Loaded** LockRead() { return &self; }
};
struct Middle { Ptr<int> charController; };
struct Process { Middle* middleHigh{}; };
struct TESObjectREFR {
    bool dead{}, actor{true};
    rzg::Vec location{};
    bool IsActor() const {return actor;}
    bool IsDead(bool) const { return dead; }
    rzg::Vec GetPosition() const {return location;}
};
struct PlayerCharacter : TESObjectREFR {
    static PlayerCharacter* GetSingleton() { static PlayerCharacter player; return &player; }
    int* parentCell{};
    Process* currentProcess{};
    Loaded loadedData{};
    float gravity{1}, pitch{};
    bool zero{}, wet{}, frozen{}, playerReference{true};
    bool IsPlayerRef() const {return playerReference;}
    std::byte reserve[0xE00]{};
    bool IsInZeroGravity() const {return zero;}
    float GetGravityScale() const {return gravity;}
    bool IsInWater() const {return wet;}
    bool IsParalyzed() const {return frozen;}
    std::uint32_t nativeHandle{0x42};
    float GetAngleZ() const {return 0.f;}
    float GetAngleX() const {return pitch;}
};
struct InputEvent {
    enum class DeviceType { kKeyboard, kMouse, kGamepad } deviceType{DeviceType::kGamepad};
    enum class EventType { kButton, kDeviceConnect } eventType{EventType::kButton};
    const InputEvent* next{};
};
struct ButtonEvent : InputEvent {
    std::string_view strUserEvent{"Sprint"};
    bool disabled{};
    float value{1};
};
struct TESEquipEvent {
    Ptr<PlayerCharacter> actor;
    std::uint32_t baseObject{};
    bool equipped{};
};
struct MenuOpenCloseEvent { std::string_view menuName; bool opening; };
enum class BSEventNotifyControl { kContinue };
template<class T> struct BSTEventSource {};
template<class T> struct BSTEventSink {
    virtual BSEventNotifyControl ProcessEvent(const T&,BSTEventSource<T>*) = 0;
};
}

namespace {
bool targetsPlayer(const RE::PlayerCamera* camera,const RE::PlayerCharacter* player) {
    return camera->target && camera->target!=UINT32_MAX && camera->target==player->nativeHandle;
}
constexpr std::uint32_t switchID=0xFE14E800;
bool isSwitchItem(std::uint32_t id) { return id==switchID; }
float testYaw{};
float movementYaw(RE::PlayerCharacter*, RE::PlayerCamera*, bool) { return testYaw; }
}
#include "callbacks.hpp"

int checks{};
void check(bool ok, const char* why) {
    ++checks;
    if (!ok) { std::cerr << "FAIL " << why << '\n'; std::exit(1); }
}
bool near(float a, float b) { return std::abs(a-b)<.0001f; }
int inputs{}, updates{};
Axes wanted{{1,0,0},0,0};
void nativeInput(void* manager, const RE::InputEvent*) {
    ++inputs;
    std::memcpy(static_cast<std::byte*>(manager)+0x58, &wanted, sizeof wanted);
}
void* nativeWorld(RE::NiAVObject* n, RE::NiUpdateData*) {
    ++updates;
    n->world = n->local;
    return n;
}
#include "palette_checks.hpp"
#include "bounds_checks.hpp"
#include "attachment_checks.hpp"
#include "jet_checks.hpp"
#include "roll_checks.hpp"
#include "laser_checks.hpp"
#include "trail_checks.hpp"
#include "camera_checks.hpp"
#include "first_roll_checks.hpp"
#include "orbit_checks.hpp"
#include "gravity_return_checks.hpp"
#include "player_view_checks.hpp"
#include "throw_checks.hpp"
#include "obstruction_checks.hpp"
#include "menu_pose_checks.hpp"
#include "dialogue_checks.hpp"
#include "cinematic_checks.hpp"
#include "distance_checks.hpp"
#include "depth_checks.hpp"
#include "reach_checks.hpp"
#include "mode_checks.hpp"

int main() {
    RE::NiAVObject camera, arms, body, other;
    RE::NiAVObject* armPtr = &arms;
    int cell=0, controller=0;
    RE::Middle middle{{&controller}};
    RE::Process process{&middle};
    auto& pc = *RE::PlayerCharacter::GetSingleton();
    auto& cam = *RE::PlayerCamera::GetSingleton();
    cam.cameraRoot.ptr = &camera;
    pc.parentCell=&cell;
    pc.currentProcess=&process;
    pc.loadedData.data3D.ptr=&body;
    std::memcpy(reinterpret_cast<std::byte*>(&pc)+0xDE8,&armPtr,sizeof armPtr);
    std::array<std::byte,0x300> manager{};
    manager[0x1D4]=std::byte{1};
    processInput = nativeInput;
    updateWorld = nativeWorld;
    auto tick = [&](const RE::InputEvent* e=nullptr) {
        const auto prior = inputs;
        onInput(manager.data(),e);
        check(inputs==prior+1,"native input forwarded exactly once");
        Axes result{};
        std::memcpy(&result,manager.data()+0x58,sizeof result);
        return result;
    };
    const auto render = [&](RE::NiAVObject& n) {
        const auto prior=updates;
        auto* result=onWorld(&n,nullptr);
        check(updates==prior+1 && result==&n,"native world update and result preserved");
        return n.world.rotate.entry[0].z;
    };
    check(tick().move.x==1,"uninstalled");
    installed=true;
    check(tick().move.x==1,"gravity pass through");
    pc.zero=true;
    check(tick().move.x==1,"nonzero effective gravity");
    pc.gravity=0;
    pc.playerReference=false;
    check(tick().move.x==1 && !published.visual.load(),"reject a non-player reference even in zero G");
    pc.playerReference=true;
    check(tick().move.x==1 && pilot.flight.mode.normalMode,"first eligible input strafes");
    pressedKey=119;
    check(tick().move.x==0 && !pilot.flight.mode.normalMode,"first F8 enables free roll");
    pressedKey=0;
    pilot.flight.view=turnView({},0,0,pi/2);
    wanted={{0,0,1},0,0};
    auto a=tick();
    check(near(a.move.x,1) && near(a.lookUp,0),"input projected in rolled frame");
    check(near(render(camera),-1) && near(render(camera),-1),"camera rolled once without accumulation");
    check(near(render(arms),0) && near(render(body),0),"native arm tree and body root stay untouched");
    SkinTest skin(&body);
    submitPalette = nativePalette;
    skin.submit(false);
    check(near(render(other),0) && camera.local.rotate.entry[0].z==0,"unrelated and local poses unchanged");
    arms.flags=1ull<<45;
    check(near(render(arms),0),"parent mirror exclusion");
    arms.flags=0;
    arms.collisionObject.ptr=&cell;
    check(near(render(arms),0),"collision-owned pose exclusion");
    arms.collisionObject.ptr=nullptr;
    cam.mode=RE::CameraState::kPCTransition;
    tick();
    check(near(render(camera),0),"POV switch suspended");
    cam.mode=RE::CameraState::kThirdPerson;
    tick();
    check(near(render(camera),-1),"POV switch retains bank");
    check(near(render(body),0),"third person body receives no duplicate root rotation");
    skin.exercise(body, other, camera);
    boundsChecks(body,other);
    attachmentChecks(body,other);
    laserChecks(body,other);
    trailChecks(body,other);
    // Read the local view, even if the last world transform is already banked.
    // Looking halfway up while facing -X should move the head along +Y at 90 degrees.
    const auto level=camera.local;
    camera.local.rotate.entry[0]={0,1,0,7};
    camera.local.rotate.entry[1]={-.70710678f,0,.70710678f,8};
    camera.local.rotate.entry[2]={.70710678f,0,.70710678f,9};
    pilot.flight.view=turnView(readPose(camera.local),0,0,pi/2);
    tick();
    const auto look=sightline(published.snapshot().scene);
    check(look && near(look->right.y,1) && near(look->elevation,pi/4),"third-person local view captured");
    // Seed the raw camera sample after the synthetic native camera jump.
    render(camera);
    tick();
    render(camera);
    skin.submit(true);
    // The pose already contains native aim pitch. Its projected position
    // and direction must remain identical as the camera and body bank.
    const auto inScreen=[](Vec point,const Pose& lens) { return lens.local(point-lens.position); };
    const auto beforeHead=inScreen(skin.head.translate,readPose(camera.local));
    const auto afterHead=inScreen(skin.gotHead.translate,readPose(camera.world));
    check((beforeHead-afterHead).dot(beforeHead-afterHead)<1.e-8f &&
          near(camera.world.rotate.entry[2].y,1),"head stays at its native screen position while banking");
    const auto heldHead=skin.gotHead;
    tick();
    skin.submit(true);
    check(!std::memcmp(&heldHead,&skin.gotHead,sizeof heldHead),"prior world roll cannot accumulate");
    camera.local=level;
    pilot.flight.view=turnView({},0,0,pi/2);
    tick();
    cam.mode=RE::CameraState::kIronSights;
    check(near(tick().move.x,1) && near(render(camera),-1) && published.visual.load()==&arms &&
          published.snapshot().sights,"aim keeps the bank, first-person arms and local up");
    cam.mode=RE::CameraState::kThirdPerson;
    tick();
    check(near(render(camera),-1),"alternate view retains bank");
    menus.ProcessEvent({"InventoryMenu",true},nullptr);
    skin.submit(false);
    menus.ProcessEvent({"DataMenu",true},nullptr);
    menus.ProcessEvent({"InventoryMenu",false},nullptr);
    check(tick().move.z==1 && near(render(camera),0),"nested menus");
    menus.ProcessEvent({"DataMenu",false},nullptr);
    check(near(tick().move.x,1),"resume in same session");
    skin.submit(true);
    menus.ProcessEvent({"LoadingMenu",true},nullptr);
    menus.ProcessEvent({"LoadingMenu",false},nullptr);
    check(near(tick().move.x,0) && pilot.flight.mode.normalMode,"load without a saved mode starts normal");
    pressedKey=119;
    tick();
    pressedKey=0;
    skin.submit(false);
    RE::ButtonEvent sprint;
    wanted={{1,1,0},0,0};
    a=tick(&sprint);
    check(a.move.x==1 && a.move.y==1 && a.move.z==0,"sprint keeps forward movement");
    sprint.value=0;
    home=true;
    check(tick(&sprint).move.x==0,"modifier release");
    alt=true;
    a=tick();
    check(a.move.x==1 && a.move.y==0 && a.move.z==1,"keyboard thrusters");
    alt=false;
    foreground=false;
    check(tick().move.x==1,"focus lost");
    foreground=true;
    for (auto mode : {RE::CameraState::kFlight,RE::CameraState::kFurniture}) {
        cam.mode=mode;
        check(tick().move.x==1,"non-player camera");
    }
    cam.mode=RE::CameraState::kFirstPerson;
    for (auto* blocked : {&pc.dead,&pc.frozen,&pc.wet}) {
        *blocked=true;
        check(tick().move.x==1,"actor exclusion");
        *blocked=false;
    }
    manager[0x1D4]=std::byte{};
    check(tick().move.x==1,"disabled input");
    manager[0x1D4]=std::byte{1};
    manager[0xB2]=std::byte{1};
    check(tick().move.x==1 && pilot.flight.mode.normalMode && published.matches(&camera) && !published.snapshot().orbitView,
          "initial POV press keeps the first-person view");
    manager[0xB2]=std::byte{};
    check(tick().move.x==1,"resumed in normal mode");
    pc.gravity=1;
    check(tick().move.x==1 && !published.matches(&camera),"return to gravity");
    skin.submit(false);
    gravityReturnChecks(pc,cam,camera,arms,body,other,manager,tick,render);
    orbitChecks();
    playerViewChecks(pc,cam,camera,arms,body,manager,tick,render);
    throwChecks(pc,cam,tick);
    cameraChecks(pc,cam,camera,tick,render);
    firstRollChecks(pc,cam,camera,arms,tick,render);
    firstPersonChecks(pc,cam,camera,arms,tick,render);
    shoulderChecks(camera,body,arms);
    clearanceChecks();
    obstructionChecks(camera,body,arms);
    jetChecks();
    rollChecks(pc,cam,body,camera,manager,tick);
    menuPoseChecks(pc,cam,camera,body,manager,tick,render);
    cinematicChecks();
    dialogueChecks(pc,cam,camera,body,manager,tick,render);
    distanceChecks(pc,cam,camera,tick);
    depthChecks(pc,cam,camera,tick);
    reachChecks(pc,cam,camera);
    mode_test::run(pc,cam,camera,manager,tick,render);

    // A real load invalidates the old controller generation. A restored
    // pilot must drive both the camera and translation on the very first
    // usable input sample, even when the loader kept the same player pointer.
    static std::optional<Pose> queued;
    static Pose captured;
    static bool thirdCaptured;
    static unsigned cancellations{};
    static FlightMode capturedMode{},queuedMode{};
    saveBridge.capture=[](RE::PlayerCharacter*,const Pose& p,bool third,FlightMode mode){
        captured=p;
        thirdCaptured=third;
        capturedMode=mode;
    };
    saveBridge.resume=[](RE::PlayerCharacter*,Session,bool,FlightMode& mode) {
        if (queued) mode=queuedMode;
        auto held=queued;
        queued.reset();
        return held;
    };
    saveBridge.cancelLoad=[](){ ++cancellations; queued.reset(); };
    static unsigned notified{};
    saveBridge.viewApplied=[](RE::PlayerCharacter*,Session owner,const Pose& view,unsigned generation) {
        const auto frame=published.snapshot();
        check(frame.owner==owner && frame.generation==generation && !frame.preview &&
              frame.camera && view.up.dot(frame.view.up)>.99999f &&
              view.forward.dot(frame.view.forward)>.99999f && view.right.dot(frame.view.right)>.99999f,
              "view callback occurs after the pilot's exact live publication");
        ++notified;
    };
    foreground=true; home=alt=false;
    pc.gravity=0;
    testYaw=0;
    for(bool third : {false,true}) {
        cam.mode=third ? RE::CameraState::kThirdPerson : RE::CameraState::kFirstPerson;
        camera.local={};
        const auto saved=turnView(turnView({},.75f,-.6f,0),0,0,pi);
        queued=saved;
        const unsigned before=notified;
        ++resets;
        menus.ProcessEvent({"LoadingMenu",true},nullptr);
        tick();
        check(queued.has_value(),"load pending through menu and reset");
        check(notified==before,"no live-view acknowledgement while loading");
        menus.ProcessEvent({"LoadingMenu",false},nullptr);
        wanted={{0,1,0},0,0};
        const auto movement=tick().move;
        render(camera);
        const auto restored=readPose(camera.world);
        check(!queued && restored.up.dot(saved.up)>.99999f && restored.forward.dot(saved.forward)>.99999f &&
              movement.dot(saved.forward)>.99999f,"first playable frame restores orientation and forward input");
        check(captured.up.dot(saved.up)>.99999f && thirdCaptured==third,"restored pose available for a second save");
        wanted={};
        tick();
        check(published.snapshot().view.up.dot(saved.up)>.99999f,"load survives second native input");
        check(notified==before+1,"one live acknowledgement for first playable sample only");
    }
    for (bool third : {false,true}) {
        cam.mode=third ? RE::CameraState::kThirdPerson : RE::CameraState::kFirstPerson;
        const auto horizon=turnView(turnView({},.26f,0,0),0,0,pi);
        const auto up=turnView(horizon,0,1.07f,0);
        queued=up;
        queuedMode={true,1.07f};
        ++resets;
        pressedKey=119;
        wanted={{1,0,0},.9f,-.7f};
        auto lateral=tick().move;
        check(capturedMode.normalMode && near(capturedMode.normalPitch,1.07f) &&
              near(lateral.dot(up.right),1) && captured.up.dot(up.up)>.99999f &&
              captured.forward.dot(up.forward)>.99999f,"saved angle and controls restored together");
        wanted={{0,0,1},0,0};
        check(near(tick().move.dot(horizon.up),1) && capturedMode.normalMode,
              "held shortcut on load cannot change local vertical");
        pressedKey=0;
        queuedMode={};
        queued=up;
        ++resets;
        wanted={{1,0,0},0,0};
        check(near(tick().move.dot(up.right),0) && !capturedMode.normalMode,
              "older save clears the new mode");
    }
    saveBridge.viewApplied=nullptr;
    // A partially held stick, the Home key, or POV orbit was already
    // down when the menu closed. No such input may rotate the first draw.
    const float stepTime=1.f/60;
    realTimeDelta=&stepTime;
    for (const auto mode : {RE::CameraState::kFirstPerson,RE::CameraState::kIronSights,RE::CameraState::kThirdPerson}) {
        cam.mode=mode;
        for (float pitch : {-pi/2,-.84f,0.f,.45f,pi/2}) {
            for (float bank : {-171.2f*degrees,-.4f,pi*.5f,pi}) {
                const Pose saved=turnView(turnView(turnView({},.74f,0,0),0,pitch,0),0,0,bank);
                wanted={};
                tick();
                queued=saved;
                home=true;
                wanted={{.88f,0,0},.73f,-.38f};
                const auto axes=tick();
                render(camera);
                const auto shown=readPose(camera.world);
                check(shown.up.dot(saved.up)>.99999f && shown.right.dot(saved.right)>.99999f &&
                      shown.forward.dot(saved.forward)>.99999f && axes.lookRight==0 && axes.lookUp==0 &&
                      published.snapshot().sideJet==SideJet::none && !pilot.orbitState.offset,
                      "first draw ignores held roll, level and look during restore");
                check(captured.up.dot(saved.up)>.99999f,"resaving immediately retains the original angle");
                home=false;
                tick();
                check(pilot.flight.view.forward.dot(saved.forward)<.99999f,"normal input resumes on next tick");
            }
        }
    }
    wanted={};
    realTimeDelta=nullptr;
    {
        cam.mode=RE::CameraState::kThirdPerson;
        const auto carried=turnView({},0,0,1.8f);
        queued=carried;
        tick();
        int rebuilt{};
        middle.charController.ptr=&rebuilt;
        tick();
        check(pilot.flight.view.up.dot(carried.up)>.99999f,"ship controller handoff keeps restored view");
        middle.charController.ptr=&controller;
        tick();
    }
    // Replay the transport load with the default camera during the input
    // lock. The first draw and the first playable draw must agree.
    static bool waiting{};
    saveBridge.awaitingName=[] {return waiting;};
    saveBridge.prepare=[] {
        if (waiting || !queued || (menuMask.load()&~2u)) return;
        if (auto frame=makePreview(RE::PlayerCharacter::GetSingleton(),*queued))
            published.publish(*frame);
    };
    for (bool third : {false,true}) {
        cam.mode=third ? RE::CameraState::kThirdPerson : RE::CameraState::kFirstPerson;
        camera.local={};
        camera.local.translate={.41f,-2.6f,1.8f};
        const auto saved=turnView(turnView({},.01f,.17f,0),0,0,-171.2f*degrees);
        queued=saved;
        menus.ProcessEvent({"LoadingMenu",true},nullptr);
        manager[0x1D4]=std::byte{};
        waiting=true;
        wanted={{.41f,-.52f,.63f},-.15f,.71f};
        tick();
        check(!published.matches(&camera) && queued,"no preview while filename still refers to prior load");
        waiting=false;
        pc.playerReference=false;
        tick();
        check(!published.matches(&camera) && queued,"non-player reference cannot stage");
        pc.playerReference=true;
        cam.target=0x99;
        tick();
        check(!published.matches(&camera) && queued,"do not bank a camera following a different actor");
        cam.target=pc.nativeHandle;
        const auto native=tick();
        check(!std::memcmp(&native,&wanted,sizeof native) && queued && !pilot.flight.owner.actor,
              "loading preview never remaps input or owns the controller");
        const auto early=published.snapshot();
        check(early.preview && early.camera==&camera && early.activeRoot()==(third ? &body : &arms),
              "preview uses current player and camera roots");
        render(camera);
        const auto shown=readPose(camera.world);
        check(shown.up.dot(saved.up)>.99999f && shown.forward.dot(saved.forward)>.99999f &&
              shown.right.dot(saved.right)>.99999f,"first locked draw already displays saved pitch, yaw and roll");
        if (third) {
            const auto predicted=early.pivot()+early.lift+saved.world(camera.local.translate-early.pivot());
            const auto error=shown.position-predicted;
            check(error.dot(error)<1.e-8f,"first blocked draw already carries the shoulder offset");
            auto pose=skin.head;
            check(applyBodyMotion(pose,body,published.snapshot()) &&
                  !applyBodyMotion(pose,other,published.snapshot()),"early display is player-only");
        }
        menus.ProcessEvent({"LoadingMenu",false},nullptr);
        tick();
        render(camera);
        check(queued && published.snapshot().preview && readPose(camera.world).up.dot(saved.up)>.99999f,
              "preview still active after load menu closes with controls locked");
        manager[0x1D4]=std::byte{1};
        cam.target=0x99;
        check(tick().move.x==wanted.move.x && queued && !published.matches(&camera),
              "foreign camera cannot consume the player's saved orientation");
        cam.target=pc.nativeHandle;
        saveBridge.prepare();
        render(camera);
        wanted={{0,1,0},0,0};
        const auto direction=tick().move;
        render(camera);
        const auto live=readPose(camera.world);
        const auto shift=live.position-shown.position;
        check(!queued && !published.snapshot().preview && live.up.dot(saved.up)>.99999f &&
              live.forward.dot(saved.forward)>.99999f && direction.dot(saved.forward)>.99999f &&
              shift.dot(shift)<1.e-8f,"no camera jump when controls unlock");
        published.clearPreview();
        check(published.matches(&camera),"late preview cancellation cannot clear a live frame");
    }
    saveBridge.prepare=nullptr;
    saveBridge.awaitingName=nullptr;
    queued=Pose{};
    pc.gravity=1;
    tick();
    check(queued.has_value(),"brief gravity transition during loading");
    pilot.normalSince=Clock::now()-std::chrono::seconds(6);
    tick(); tick();
    check(!queued && cancellations==1,"steady normal gravity retires pending load once");
    queued=Pose{};
    menus.ProcessEvent({"MainMenu",true},nullptr);
    check(!queued && cancellations==2,"main menu clears any unconsumed load");
    menus.ProcessEvent({"MainMenu",false},nullptr);
    saveBridge={};
    std::cout << "Callback checks passed: " << checks << '\n';
}
