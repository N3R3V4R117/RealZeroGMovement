// Run the production event sink, save store and one-shot placement task with
// a fake player, a controllable clock and synthetic game files only.
#include "flight.hpp"
#include <atomic>
#include <chrono>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <memory>
#include <mutex>
#include <stdexcept>
#include <utility>

namespace RE {
enum class BSEventNotifyControl { kContinue };
template<class E> struct BSTEventSource;
template<class E> struct BSTEventSink {
    virtual BSEventNotifyControl ProcessEvent(const E&,BSTEventSource<E>*)=0;
    virtual ~BSTEventSink()=default;
};
template<class E> struct BSTEventSource {
    BSTEventSink<E>* sink{};
    void RegisterSink(BSTEventSink<E>* next) { sink=next; }
};
struct SaveLoadEvent {
    unsigned opType{}, status{};
    static BSTEventSource<SaveLoadEvent>* GetEventSource() {
        static BSTEventSource<SaveLoadEvent> source;
        return &source;
    }
};
struct BGSSaveLoadManager {
    const char* mostRecentSaveGame{};
    static inline unsigned accesses{};
    static BGSSaveLoadManager* GetSingleton() { ++accesses; static BGSSaveLoadManager m; return &m; }
};
using NiPoint3=rzg::Vec;
struct Cell {
    std::uint32_t id{};
    auto GetFormID() const { return id; }
};
struct Middle { std::shared_ptr<int> charController=std::make_shared<int>(); };
struct Process { Middle* middleHigh{}; };
struct TESObjectREFR {
    bool dead{};
    bool IsDead(bool) const { return dead; }
};
struct PlayerCharacter : TESObjectREFR {
    static PlayerCharacter* GetSingleton() { static PlayerCharacter p; return &p; }
    Cell* parentCell{};
    Process* currentProcess{};
    NiPoint3 pos{};
    bool playerRef{true}, zero{true}, wet{}, frozen{}, updateController{};
    float gravity{};
    unsigned placements{};
    bool IsPlayerRef() const { return playerRef; }
    bool IsInZeroGravity() const { return zero; }
    float GetGravityScale() const { return gravity; }
    bool IsInWater() const { return wet; }
    bool IsParalyzed() const { return frozen; }
    NiPoint3 GetPosition() const { return pos; }
    void SetPosition(NiPoint3 v,bool sync) { ++placements; pos=v; updateController=sync; }
};
}
namespace SFSE {
struct Tasks {
    std::function<void()> tick, deferred;
    void AddPermanentTask(std::function<void()> task) { tick=std::move(task); }
    void AddTask(std::function<void()> task) {
        if (deferred) throw std::logic_error("second placement task");
        deferred=std::move(task);
    }
    void run() { std::exchange(deferred,nullptr)(); }
} tasks;
Tasks* GetTaskInterface() { return &tasks; }
}
namespace {
using namespace rzg;
using namespace std::chrono_literals;
struct Clock {
    using time_point=std::chrono::steady_clock::time_point;
    static inline time_point current{1s};
    static time_point now() { return current; }
};
std::atomic_bool installed{true};
std::atomic_uint menuMask{}, resets{};
bool ready=true, cameraReady=true;
struct Frame { Pose view{}; bool preview{}; };
std::optional<Frame> makePreview(RE::PlayerCharacter*,const Pose& view) {
    if (!cameraReady) return std::nullopt;
    return Frame{view,true};
}
struct Published {
    Frame live{};
    unsigned clears{}, previews{};
    void publish(Frame f) {
        live=f;
        if (f.preview) ++previews;
        else ++clears;
    }
    void clearPreview() { if (live.preview) publish({}); }
} published;
Vec xyz(RE::NiPoint3 p) { return p; }
struct SaveBridge {
    void (*capture)(RE::PlayerCharacter*,const Pose&,bool,FlightMode){};
    std::optional<Pose> (*resume)(RE::PlayerCharacter*,Session,bool,FlightMode&){};
    void (*forget)(){};
    void (*cancelLoad)(){};
    void (*prepare)(){};
    bool (*awaitingName)(){};
    void (*viewApplied)(RE::PlayerCharacter*,Session,const Pose&,unsigned){};
} saveBridge;
}

#include "persistence.hpp"

namespace {
namespace fs=std::filesystem;
unsigned checks{};
void check(bool ok,const char* label) {
    if (!ok) throw std::runtime_error(label);
    ++checks;
}
struct Fixture {
    fs::path folder;
    Fixture() {
        std::array<wchar_t,32768> app{};
        const auto n=GetModuleFileNameW(nullptr,app.data(),static_cast<DWORD>(app.size()));
        check(n && n<app.size(),"executable path");
        folder=fs::path(app.data()).parent_path()/
            (L"pose-fixture-"+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
        check(fs::create_directory(folder),"new isolated fixture");
    }
    ~Fixture() { std::error_code ec; fs::remove_all(folder,ec); }
    void write(const char* leaf,unsigned tag) const {
        std::ofstream out(folder/leaf,std::ios::binary);
        out<<"BCPS"<<std::string(120,'X');
        out.write(reinterpret_cast<const char*>(&tag),sizeof tag);
        out.close();
        check(bool(out),"synthetic BCPS file");
    }
};
bool same(Vec v,Vec w) { return v.x==w.x && v.y==w.y && v.z==w.z; }
bool sameView(const std::optional<Pose>& v,const Pose& w) {
    return v && v->valid() && same(v->right,w.right) && same(v->forward,w.forward) && same(v->up,w.up);
}
void event(unsigned type,unsigned status) {
    auto* source=RE::SaveLoadEvent::GetEventSource();
    check(source->sink->ProcessEvent({type,status},source)==RE::BSEventNotifyControl::kContinue,
          "native event propagation");
}
}

int main() try {
    Fixture files;
    auto& p=*RE::PlayerCharacter::GetSingleton();
    auto& selectedName=RE::BGSSaveLoadManager::GetSingleton()->mostRecentSaveGame;
    auto& jobs=SFSE::tasks;
    constexpr auto room=0x004305u, ship=0xFF005511u;
    RE::Cell cell{room}, replacement{room};
    RE::Middle middle, otherMiddle;
    RE::Process process{&middle};
    p.currentProcess=&process;
    p.parentCell=&cell;
    const Session owner{reinterpret_cast<uintptr_t>(&p),reinterpret_cast<uintptr_t>(&cell),
                        reinterpret_cast<uintptr_t>(middle.charController.get())};
    FlightMode restoredMode{};
    const auto resume=[&] { return saveBridge.resume(&p,owner,true,restoredMode); };
    const auto load=[&](const char* name="Save_A",unsigned type=6) {
        selectedName="Previous";
        menuMask=1;
        event(type,0);
        event(type,1);
        selectedName=name; // Starfield commits this AFTER dispatching success.
        saveBridge.forget(); // Flight resets while LoadingMenu is still open.
        menuMask=0;
    };
    persistence::start("relative-folder",[]{return ready;});
    check(!saveBridge.capture && !jobs.tick,"relative save directory refused");
    persistence::start(files.folder,[]{return ready;},true);
    check(RE::SaveLoadEvent::GetEventSource()->sink && jobs.tick &&
          saveBridge.capture && saveBridge.forget && saveBridge.resume && saveBridge.cancelLoad && saveBridge.prepare,
          "save services connected");
    const auto view=turnView(turnView({},.35f,-.71f,0),0,0,pi);
    const Vec saved{17.375f,-85.5f,300.f};
    p.pos={12,13,14};
    saveBridge.capture(&p,view,true,{});
    menuMask=4;
    p.pos=saved;
    event(5,0);
    p.pos={5,6,7};
    files.write("Save_A.sfs",'A');
    selectedName="Save_A";
    event(5,1);
    menuMask=0;
    const auto bytes=storage::load(files.folder/"Save_A.sfs");
    const auto sample=bytes ? checkpoint::decode(*bytes) : std::nullopt;
    check(sample && sample->cell==room && sample->third && same(sample->position,saved) &&
          sameView(sample->view,view),"pause save captures start XYZ and last inverted view");
    check(std::all_of(bytes->begin()+64,bytes->begin()+124,[](auto b){return b==0;}) &&
          !sample->mode.normalMode && !sample->mode.normalPitch,
          "legacy RZG6 reserved bytes remain zero in free flight");
    for (const float pitch : {FlightMode::minPitch,0.f,.42f,FlightMode::maxPitch}) {
        auto normal=*sample;
        normal.mode={true,pitch};
        const auto packed=checkpoint::encode(normal);
        const auto unpacked=packed ? checkpoint::decode(*packed) : std::nullopt;
        check(unpacked && unpacked->mode.normalMode && unpacked->mode.normalPitch==pitch &&
              std::equal(bytes->begin(),bytes->begin()+64,packed->begin()) &&
              std::all_of(packed->begin()+72,packed->begin()+124,[](auto b){return b==0;}),
              "locked view keeps legacy pose prefix and exact local pitch");
    }
    const auto oldMode=[&](std::uint32_t normal,float pitch,std::uint32_t centered) {
        auto legacy=*bytes;
        std::memcpy(legacy.data()+64,&normal,4);
        std::memcpy(legacy.data()+68,&pitch,4);
        std::memcpy(legacy.data()+72,&centered,4);
        const auto sum=checkpoint::checksum(legacy);
        std::memcpy(legacy.data()+124,&sum,4);
        return legacy;
    };
    const auto migrated=checkpoint::decode(oldMode(1u,0.f,1u));
    check(migrated && migrated->mode.normalMode && !migrated->mode.normalPitch &&
          sameView(migrated->view,view) && checkpoint::encode(*migrated)==oldMode(1u,0.f,0u),
          "1.1.14 centered saves lock the saved view and drop the legacy flag on rewrite");
    const auto invalid=[&](std::uint32_t normal,float pitch,std::uint32_t centered) {
        check(!checkpoint::decode(oldMode(normal,pitch,centered)),
              "invalid mode rejected even with a valid checksum");
        if (normal<=1 && centered==0) {
            auto badRecord=*sample;
            badRecord.mode={normal==1,pitch};
            check(!checkpoint::encode(badRecord) &&
                  checkpoint::plan(badRecord,room,saved)==checkpoint::Action::reject,
                  "invalid local horizon cannot be stored or applied");
        }
    };
    invalid(2u,0.f,0u);
    invalid(1u,0.f,2u);
    invalid(0u,0.f,1u);
    invalid(1u,.1f,1u);
    invalid(0u,.1f,0u);
    invalid(1u,FlightMode::minPitch-.001f,0u);
    invalid(1u,FlightMode::maxPitch+.001f,0u);
    invalid(1u,std::numeric_limits<float>::quiet_NaN(),0u);
    invalid(1u,std::numeric_limits<float>::infinity(),0u);
    p.pos=saved;
    restoredMode={true,.27f};
    check(!resume() && restoredMode.normalMode && restoredMode.normalPitch==.27f,
          "saving does not trigger a load or overwrite the current mode");
    load();
    check(resets.load() && published.clears,"load clears stale render data");
    check(sameView(resume(),view) && !jobs.deferred && !resume(),"exact XYZ restores view only once");
    check(!restoredMode.normalMode && !restoredMode.normalPitch,
          "legacy save restores full flight");

    const auto displaced=saved+Vec{1,-2,3};
    // The native manager may still name the *previous* save when it reports
    // success. Make that old name point to a valid, visibly different pose.
    files.write("Previous.sfs",'P');
    auto previous=*sample;
    previous.view=Pose{};
    const auto prevBytes=checkpoint::encode(previous);
    check(prevBytes && storage::save(files.folder/"Previous.sfs",*prevBytes),"previous slot fixture");
    const auto noPreview=[&](const char* reason) {
        const auto count=published.previews;
        const auto before=p.pos;
        const auto placed=p.placements;
        jobs.tick();
        saveBridge.prepare();
        check(!published.live.preview && published.previews==count && !jobs.deferred &&
              p.placements==placed && same(p.pos,before),reason);
    };
    const auto preview=[&](const auto& action,const Pose& expected,const char* reason) {
        const auto count=published.previews;
        const auto before=p.pos;
        const auto placed=p.placements;
        action();
        check(published.previews==count+1 && published.live.preview &&
              sameView(published.live.view,expected) && !jobs.deferred &&
              p.placements==placed && same(p.pos,before),reason);
    };
    // Exercise the same post-name signal used by the game DLL. It must
    // pass through cleanup for unrelated objects and ignore stale work.
    static unsigned cleanups{};
    static void* received{};
    static bool interrupt{};
    persistence::commit::original=[](void* object) {
        ++cleanups;
        received=object;
        if (interrupt) event(6,1);
    };
    const auto manager=reinterpret_cast<std::uintptr_t>(RE::BGSSaveLoadManager::GetSingleton());
    auto* list=reinterpret_cast<void*>(manager+0xBE0);
    persistence::state.committed=persistence::commit::observed;
    selectedName="Previous";
    event(6,0); event(6,1);
    persistence::commit::afterName(&p);
    check(cleanups==1 && received==&p && saveBridge.awaitingName() && !resume(),
          "unrelated cleanup cannot commit an old name");
    interrupt=true;
    persistence::commit::afterName(list);
    interrupt=false;
    check(cleanups==2 && received==list && saveBridge.awaitingName(),
          "overlapping reload invalidates prior cleanup");
    selectedName="Save_A";
    persistence::commit::afterName(list);
    check(cleanups==3 && received==list && !saveBridge.awaitingName(),
          "live save manager signals filename after cleanup");
    preview(jobs.tick,view,"worker signal enables matched preview on game task");
    check(sameView(resume(),view),"matched preview survives first controller tick");
    event(6,1);
    check(saveBridge.awaitingName(),"previous stamp never applies to a later load");
    Clock::current+=6s;
    check(!saveBridge.awaitingName() && !resume(),"missing commit cannot use previous slot or block input");
    persistence::state.committed=nullptr;
    load();
    noPreview("compatibility fallback has no early worker signal");
    check(sameView(resume(),view),"compatibility fallback preserves playable restore");
    persistence::state.committed=[]{return ready;};
    for (unsigned mask : {2u,0u}) {
        menuMask=mask;
        ready=false;
        selectedName="Previous";
        event(6,0);
        noPreview("no preview before native success");
        const auto priorReads=RE::BGSSaveLoadManager::accesses;
        event(6,1);
        noPreview("previous slot suppressed before name commit");
        check(RE::BGSSaveLoadManager::accesses==priorReads,"manager untouched before name commit");
        selectedName="Save_A";
        ready=true;
        cameraReady=false;
        noPreview("camera initialization can lag the save manager");
        cameraReady=true;
        preview(jobs.tick,view,"early frame displays saved bank");
        saveBridge.forget();
        Clock::current+=1860ms;
        preview(saveBridge.prepare,view,"input refresh displays bank while controls remain disabled");
        menuMask=0;
        preview(jobs.tick,view,"preview stays published through loading dismissal");
        check(sameView(resume(),view) && !resume() && !jobs.deferred,"early frames preserve one-shot live restore");
        const auto count=published.previews;
        jobs.tick();
        saveBridge.prepare();
        check(published.previews==count,"no more previews after handoff");
    }
    load();
    {
        storage::detail::File locked{CreateFileW((files.folder/"Save_A.sfs").c_str(),GENERIC_READ,0,
                                               nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr)};
        check(locked.regular(),"hold the exact save open during early preview");
        noPreview("incomplete read cannot publish a partial pose");
    }
    Clock::current+=100ms;
    preview(jobs.tick,view,"file unlock during loading recovers the correct angle");
    check(sameView(resume(),view),"recovered preview handed off");
    for (unsigned mask : {1u,3u,4u,6u,8u,16u}) {
        load();
        menuMask=mask;
        noPreview("other open menus suppress the player preview");
        menuMask=0;
    }
    for (auto* flag : {&p.playerRef,&p.zero,&p.dead,&p.wet,&p.frozen}) {
        load();
        *flag=!*flag;
        noPreview("preview requires eligible zero-G player");
        *flag=!*flag;
    }
    load(); p.gravity=1; noPreview("no preview in gravity"); p.gravity=0;
    load(); cell.id=room+1; noPreview("wrong cell suppresses preview"); cell.id=room;
    load(); p.pos.x+=40; noPreview("outlying location suppresses preview"); p.pos=saved;
    load(); installed=false; noPreview("inactive plugin suppresses preview"); installed=true;
    load(); event(6,3); noPreview("failed load cannot publish");
    load(); Clock::current+=121s; noPreview("expired load cannot publish");
    load(); saveBridge.cancelLoad(); noPreview("cancelled load cannot publish");
    load(); preview(jobs.tick,view,"preview available before cancellation");
    saveBridge.cancelLoad();
    noPreview("cancellation withdraws early frame");
    load(); preview(saveBridge.prepare,view,"view is visible until another load begins");
    event(6,0); noPreview("superseding load withdraws prior preview");
    files.write("Legacy.sfs",'L');
    load("Legacy"); noPreview("pre-mod save has no early pose");
    check(!resume(),"pre-mod save has no live restore");
    load("Missing"); noPreview("missing file cannot reuse prior pose");
    load(nullptr); noPreview("no fallback for absent save name");
    load("../Save_A"); noPreview("no preview for unsafe filename");

    const auto schedule=[&] {
        p.pos=displaced;
        load("Save_A.sfs",4);
        menuMask=2;
        preview(jobs.tick,view,"preview cannot queue or perform position correction");
        menuMask=0;
        check(sameView(resume(),view) && jobs.deferred && same(p.pos,displaced) && !resume(),
              "XYZ correction deferred and consumed once");
    };
    schedule();
    jobs.run();
    check(p.placements==1 && p.updateController && same(p.pos,saved),"all three coordinates restored once");
    const auto cancel=[&](auto change,const char* reason) {
        schedule();
        change();
        const auto before=p.pos;
        jobs.run();
        check(p.placements==1 && same(p.pos,before),reason);
    };
    cancel([&]{p.pos.y+=1;},"input movement cancels placement");
    cancel([]{menuMask=2;},"menu cancels placement"); menuMask=0;
    cancel([]{++resets;},"session reset cancels placement");
    cancel([]{event(6,0);},"new load cancels stale placement");
    cancel([]{event(5,0);},"saving cancels stale placement");
    cancel([]{saveBridge.cancelLoad();},"returning to main menu cancels placement");
    cancel([]{installed=false;},"inactive plugin cancels placement"); installed=true;
    cancel([&]{p.parentCell=&replacement;},"same ID different cell instance"); p.parentCell=&cell;
    cancel([&]{process.middleHigh=&otherMiddle;},"changed controller"); process.middleHigh=&middle;
    cancel([&]{p.currentProcess=nullptr;},"missing process"); p.currentProcess=&process;
    cancel([&]{p.playerRef=false;},"non-player placement blocked"); p.playerRef=true;
    cancel([&]{p.zero=false;},"gravity resumed"); p.zero=true;
    p.pos=saved;
    for (auto* flag : {&p.dead,&p.frozen,&p.wet,&p.playerRef,&p.zero}) {
        load();
        *flag=!*flag;
        check(!resume() && !jobs.deferred,"ineligible player skipped");
        *flag=!*flag;
    }
    load(); p.gravity=.3f; check(!resume(),"gravity scale guard"); p.gravity=0;
    load(); cell.id=room+1; check(!resume(),"wrong static cell"); cell.id=room;
    load(); p.pos.x+=40; check(!resume(),"large displacement");
    load(); p.pos.x=std::numeric_limits<float>::quiet_NaN(); check(!resume(),"invalid native coordinate");
    p.pos=saved;
    load(); Clock::current+=121s; check(!resume(),"load timeout");
    load(); event(6,3); check(!resume(),"failed load supersedes pending load");
    load(); saveBridge.cancelLoad(); check(!resume(),"main menu cancels pending restore");
    load(); event(1,0); check(!resume(),"autosave supersedes pending load");
    for (const char* name : {"../Save_A","Save_A.sfs.bak","Missing",""}) {
        load(name); check(!resume(),"no fallback for unavailable or invalid save name");
    }
    load(nullptr); check(!resume(),"no selected save");
    check(!jobs.deferred,"no positioning on rejected loads");

    // A quicksave may become visible after the success notification.
    cell.id=ship;
    const auto vertical=turnView({},0,pi/2,0);
    saveBridge.capture(&p,vertical,false,{});
    event(3,0);
    selectedName="QuickSave_B";
    event(3,1);
    files.write("QuickSave_B.sfs",'B');
    Clock::current+=1s;
    jobs.tick();
    const auto quick=storage::load(files.folder/"QuickSave_B.sfs");
    const auto q=quick ? checkpoint::decode(*quick) : std::nullopt;
    check(q && q->cell==ship && !q->third && sameView(q->view,vertical),"late first-person quicksave");
    ++cell.id;
    p.pos.z+=.25f;
    load("QuickSave_B",2);
    preview(saveBridge.prepare,vertical,"remapped first-person ship preview keeps vertical view");
    check(sameView(resume(),vertical) && !jobs.deferred,"remapped ship cell allows only view");
    p.pos.z+=.5f;
    load("QuickSave_B",11);
    noPreview("remapped ship cell rejects unrelated preview position");
    check(!resume() && !jobs.deferred,"remapped cell rejects unrelated location");
    cell.id=ship;
    p.pos=saved;
    files.write("QuickSave_B.sfs",'C');
    load("QuickSave_B");
    noPreview("overwritten slot cannot preview a stale companion");
    check(!resume(),"reused filename cannot retrieve stale pose");
    cell.id=room;
    load();
    check(sameView(resume(),view),"older slot still has independent view");

    selectedName="Rejected";
    const auto rejected=[&](unsigned type,unsigned status) {
        event(5,0);
        files.write("Rejected.sfs",'D');
        event(type,status);
        check(!storage::load(files.folder/"Rejected.sfs"),"no record for invalid save");
    };
    saveBridge.capture(&p,view,true,{});
    rejected(5,4);
    rejected(3,1);
    p.dead=true; rejected(5,1); p.dead=false;
    cell.id=ship; rejected(5,1); cell.id=room;
    Pose broken=view; broken.forward={};
    saveBridge.capture(&p,broken,true,{});
    rejected(5,1);
    saveBridge.capture(&p,view,true,{});
    saveBridge.forget();
    rejected(5,1);
    auto corrupted=*bytes;
    corrupted[38]^=1;
    check(storage::save(files.folder/"Rejected.sfs",corrupted),"bad checksum fixture");
    load("Rejected");
    noPreview("corrupt record cannot prepare early frame");
    check(!resume() && !jobs.deferred && p.placements==1,"corrupt companion changes nothing");

    saveBridge.capture(&p,view,true,{});
    event(1,0);
    selectedName="Expired";
    event(1,1);
    Clock::current+=31s;
    files.write("Expired.sfs",'E');
    jobs.tick();
    Clock::current+=1s;
    jobs.tick();
    check(!storage::load(files.folder/"Expired.sfs"),"expired retry dropped");
    // Same filename can be re-used before the original disk write arrives.
    selectedName="Reused";
    saveBridge.capture(&p,view,true,{});
    event(3,0); event(3,1);
    saveBridge.capture(&p,vertical,false,{});
    event(3,0); event(3,1);
    files.write("Reused.sfs",'F');
    Clock::current+=1s;
    jobs.tick();
    const auto later=storage::load(files.folder/"Reused.sfs");
    const auto fresh=later ? checkpoint::decode(*later) : std::nullopt;
    check(fresh && !fresh->third && sameView(fresh->view,vertical),"newer save supersedes older retry");
    selectedName="ReusedNormal";
    saveBridge.capture(&p,view,true,{});
    event(3,0); event(3,1);
    saveBridge.forget();
    event(3,0); event(3,1);
    files.write("ReusedNormal.sfs",'G');
    Clock::current+=1s;
    jobs.tick();
    check(!storage::load(files.folder/"ReusedNormal.sfs"),"ordinary save supersedes zero-G retry");
    const auto delayed=[&] {
        load();
        storage::detail::File locked{CreateFileW((files.folder/"Save_A.sfs").c_str(),GENERIC_READ,0,
                                               nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr)};
        check(locked.regular() && !resume() && persistence::state.pending.load() &&
              !jobs.deferred,"brief file lock on first playable tick");
    };
    delayed();
    Clock::current+=100ms;
    check(sameView(resume(),view) && !jobs.deferred && !resume(),"recover delayed angle once");
    delayed();
    selectedName="Previous";
    check(!resume() && !persistence::state.pending.load(),"changed slot cancels delayed load");
    delayed();
    Clock::current+=351ms;
    check(!resume() && !persistence::state.pending.load(),"late file cannot turn the player");
    delayed();
    check(!saveBridge.resume(&p,owner,false,restoredMode) && !resume(),"player input cancels delayed load");
    delayed();
    ++resets;
    check(!resume() && !persistence::state.pending.load(),"new session cancels delayed load");
    load();
    check(!saveBridge.resume(nullptr,owner,true,restoredMode) && !resume(),"missing player cannot restore");

    p.pos=saved+Vec{1,0,0};
    persistence::state.canPlace=false;
    load();
    check(sameView(resume(),view) && !jobs.deferred,"orientation independent of position support");
    persistence::state.canPlace=true;
    p.pos=saved;
    cell.id=ship;
    saveBridge.capture(&p,vertical,false,{});
    event(5,0);
    files.write("Ship.sfs",'H');
    selectedName="Ship";
    event(5,1);
    load("Ship");
    p.pos.z+=3;
    check(!resume() && persistence::state.pending.load(),"ship location still rebuilding");
    p.pos=saved+Vec{0,0,.25f};
    Clock::current+=100ms;
    check(sameView(resume(),vertical) && !jobs.deferred,"ship recovery rotates without teleporting");
    cell.id=room;
    p.pos=saved;

    // Overwrite the same synthetic slot with distinct BCPS contents.
    // Check every axis exactly through save, preview and active control.
    unsigned tag=100;
    for (const bool third : {false,true}) {
        for (const unsigned op : {1u,3u,5u}) {
            for (const float pitch : {0.f,pi*.5f,-pi*.5f,.61f}) {
                for (const float bank : {pi,pi*.5f,-171.2f*degrees}) {
                    const Pose angle=turnView(turnView(turnView({},.84f,0,0),0,pitch,0),0,0,bank);
                    for (const auto mode : {FlightMode{},FlightMode{true,bank*.31f},FlightMode{true,0.f}}) {
                        saveBridge.capture(&p,angle,third,mode);
                        menuMask=8;
                        event(op,0);
                        files.write("Slot.sfs",tag++);
                        selectedName="Slot";
                        event(op,1);
                        load("Slot",op+1);
                        restoredMode={!mode.normalMode,0.f};
                        preview(jobs.tick,angle,"matched angled preview after slot reuse");
                        check(restoredMode.normalMode!=mode.normalMode,"preview leaves live controls unchanged");
                        check(sameView(resume(),angle) && !jobs.deferred && !resume(),"exact angled round trip");
                        check(restoredMode.normalMode==mode.normalMode && restoredMode.normalPitch==mode.normalPitch,
                              "save restores its own mode and local horizon");
                    }
                }
            }
        }
    }
    load();
    preview(jobs.tick,view,"independent first slot before live handoff");
    files.write("Save_A.sfs",'Z');
    restoredMode={true,.5f};
    check(!resume() && !published.live.preview && restoredMode.normalMode && restoredMode.normalPitch==.5f,
          "replaced preview file cannot apply a stale angle or mode");
    // The world and movement plugins have separate save paths. The native
    // manager may name the intervening hatch autosave by the first flight.
    static persistence::Resume world;
    static bool available;
    persistence::evaQuery=[](void* out,std::uint32_t size) noexcept {
        if (!available || !out || size!=sizeof world) return false;
        std::memcpy(out,&world,sizeof world);
        return true;
    };
    ready=true;
    persistence::state.canPlace=true;
    const auto stage=[&](const char* name,char tag,const Pose& basis,std::uint64_t ticket,FlightMode mode={}) {
        files.write(name,tag);
        const auto path=files.folder/name;
        const auto bytes=checkpoint::encode({ship,saved,basis,true,mode});
        check(bytes && storage::save(path,*bytes),"publish independent EVA angle");
        const auto source=storage::detail::openRead(path);
        const auto digest=storage::detail::digest(source,0);
        check(digest.has_value(),"authenticated synthetic digest");
        world={ticket,*digest,saved,0};
        available=true;
        load("WrongSlot");
        cell.id=ship+7;
        p.pos=saved;
    };
    constexpr auto exterior=ship+3;
    const auto arrive=[&] { cell.id=exterior; world.cell=exterior; p.pos=saved; p.gravity=0; };
    const auto applied=[] {return persistence::evaAppliedTicket();};
    constexpr FlightMode outside{true,-.67f};
    stage("Exit.sfs",'0',view,101,outside);
    restoredMode={};
    p.gravity=1;
    check(saveBridge.awaitingName(),"intermediate interior waits for authenticated exit");
    jobs.tick();
    check(!published.live.preview && !applied() && !jobs.deferred,"interior never previews or moves");
    Clock::current+=6s;
    saveBridge.forget();
    event(1,0); selectedName="Other"; event(1,1);
    check(saveBridge.awaitingName() && !resume() && !applied(),"unrelated autosave preserves waiting ticket");
    arrive();
    event(1,0); files.write("Arrival.sfs",'1'); selectedName="Arrival"; event(1,1);
    const auto nextBytes=storage::load(files.folder/"Arrival.sfs");
    const auto arrived=nextBytes ? checkpoint::decode(*nextBytes) : std::nullopt;
    check(arrived && sameView(arrived->view,view) && arrived->mode.normalMode &&
          arrived->mode.normalPitch==outside.normalPitch && !restoredMode.normalMode,
          "arrival autosave preserves verified bank and mode before activation");
    menuMask=2;
    jobs.tick();
    check(published.live.preview && sameView(published.live.view,view) && !applied(),
          "verified exterior preview cannot acknowledge");
    menuMask=0;
    check(!saveBridge.awaitingName() && sameView(saveBridge.resume(&p,owner,false,restoredMode),view) &&
          !applied() && !jobs.deferred,"first held-input sample gets exact upside-down basis without placement");
    check(restoredMode.normalMode && restoredMode.normalPitch==outside.normalPitch,
          "authenticated exterior applies its own local horizon");
    saveBridge.viewApplied(&p,owner,view,resets.load());
    check(applied()==101 && !resume() && !jobs.deferred,"acknowledge exactly once after publication");
    saveBridge.capture(&p,vertical,true,{});
    event(3,0);files.write("NextQuick.sfs",'Q');selectedName="NextQuick";event(3,1);
    const auto latestQuick=storage::load(files.folder/"NextQuick.sfs");
    check(latestQuick && checkpoint::decode(*latestQuick) && sameView(checkpoint::decode(*latestQuick)->view,vertical) &&
          !resume() && !jobs.deferred,"quicksave retains new flight angle without restoring old ticket");
    available=false;
    check(!applied(),"expired ticket cannot keep old acknowledgement");
    event(1,0); selectedName="Later";event(1,1);
    check(!applied() && !resume() && !jobs.deferred,"later autosave cannot rearm expired view");

    stage("Lift.sfs",'2',vertical,102);
    arrive();p.pos.x+=.3f;
    check(sameView(resume(),vertical) && !jobs.deferred && !restoredMode.normalMode && !restoredMode.normalPitch,
          "near remapped cell restores free flight without moving");
    saveBridge.viewApplied(&p,owner,view,resets.load());
    check(!applied(),"wrong basis cannot acknowledge");
    stage("Wrong.sfs",'3',view,103);
    arrive();cell.id=ship;
    check(!resume() && !applied() && !jobs.deferred,"wrong live cell rejected despite matching old ID");
    arrive();check(!resume(),"no late snap on returning to the expected location");
    stage("Far.sfs",'4',view,104);
    arrive();p.pos.z+=.51f;
    check(!resume() && !jobs.deferred,"large offset denied");
    stage("Changed.sfs",'5',view,105);
    check(saveBridge.awaitingName(),"observe first active ticket");
    arrive();++world.ticket;
    check(!resume() && !applied(),"ticket changed without new load");
    stage("Stale.sfs",'6',view,107);
    arrive();world.digest[0]^=0x80;
    check(!resume(),"unknown digest denied");
    world.digest[0]^=0x80;
    check(!resume(),"late file cannot rotate active player");
    stage("Mismatch.sfs",'7',view,108);
    arrive();world.xyz.x+=1;
    check(!resume() && !jobs.deferred,"companion and world positions must agree");
    stage("Reload.sfs",'8',view,109);
    arrive();check(sameView(resume(),view),"stage old frame before reload");
    const auto obsolete=resets.load();
    available=false;event(6,0);
    saveBridge.viewApplied(&p,owner,view,obsolete);
    check(!applied() && !resume() && !jobs.deferred,"new load interrupts uncommitted basis");
    stage("Main.sfs",'9',view,110);
    arrive();saveBridge.cancelLoad();
    check(!resume() && !applied(),"main-menu cancellation retires waiting basis");
    stage("Owner.sfs",'O',view,111);
    arrive();process.middleHigh=&otherMiddle;
    check(!resume() && !applied(),"controller replacement at handoff rejects stale owner");
    process.middleHigh=&middle;
    check(!resume() && !jobs.deferred,"no delayed snap after controller loss");
    stage("Expired.sfs",'E',view,112);
    check(saveBridge.awaitingName(),"expiry starts with selected interior");
    available=false;
    check(!saveBridge.awaitingName() && !applied(),"world expiry retires the waiting view");
    available=true;arrive();
    check(!resume() && !jobs.deferred,"an expired window cannot be reopened by a stale answer");
    stage("Reloaded.sfs",'R',view,113,{true,0.f});
    arrive();check(sameView(resume(),view) && restoredMode.normalMode && !restoredMode.normalPitch,
                   "fresh ticket restores locked controls after expired window");
    saveBridge.viewApplied(&p,owner,view,resets.load());
    check(applied()==113,"fresh acknowledgement for new ticket");
    event(6,0);
    check(!applied() && !resume(),"next load clears applied ticket even with stale world provider");
    available=false;load("Exit");cell.id=ship;
    check(sameView(resume(),view) && !applied() && !jobs.deferred,"ordinary zero-G save with provider idle");
    std::cout<<"Persistence checks passed: "<<checks<<'\n';
} catch (const std::exception& error) {
    std::cerr<<"FAIL "<<error.what()<<'\n';
    return 1;
}
