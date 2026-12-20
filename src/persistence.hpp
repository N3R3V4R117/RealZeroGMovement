#pragma once
#include "checkpoint.hpp"
#include "save_store.hpp"
#include <bit>
#include <vector>

// Included after the input adapter. Only numeric pose data crosses the
// save/load boundary. No saved engine object is retained or reconstructed.
namespace {
namespace persistence {
using namespace rzg;
using namespace std::chrono_literals;
namespace fs=std::filesystem;
using Record=checkpoint::Record;
struct Resume {
    std::uint64_t ticket{};
    storage::detail::Digest digest{};
    Vec xyz{};
    std::uint32_t cell{};
};
static_assert(sizeof(Resume)==56 && offsetof(Resume,cell)==52 && std::is_trivially_copyable_v<Resume>);
using Query=bool(*)(void*,std::uint32_t) noexcept;
inline Query evaQuery{};
struct Eva {
    std::atomic_bool watch{};
    std::optional<Resume> selected;
    std::optional<Record> preview;
    bool triedWaiting{},triedArrived{};
    Session offered{};
    unsigned generation{};
    std::atomic_uint64_t applied{};
    std::atomic_uint appliedGeneration{};
    void reset(bool arm=false) {
        applied.store(0);
        selected.reset(); preview.reset(); offered={};
        triedWaiting=triedArrived=false;
        watch.store(arm && evaQuery);
    }
};
struct Write {
    fs::path file;
    checkpoint::Bytes bytes;
    std::uint64_t earliest{};
    Clock::time_point deadline{};
};
struct Retry {
    fs::path file;
    Session owner;
    Clock::time_point until;
    unsigned generation;
};
struct State {
    std::mutex mutex;
    std::optional<Record> last, saving;
    std::uint64_t began{};
    unsigned saveType{};
    std::atomic_uint serial{};
    std::atomic_bool pending{}, queued{};
    Clock::time_point deadline{}, nextTry{};
    std::vector<Write> writes;
    fs::path directory;
    bool (*committed)(){};
    Clock::time_point commitDeadline{};
    std::optional<Record> prepared;
    fs::path checkedFile;
    Clock::time_point previewRetry{};
    std::optional<Retry> retry;
    bool canPlace{};
    Eva eva;
} state;

// Both loader branches finish copying the name before this particular
// cleanup call. Forward it exactly once. No UI, player, file I/O or
// engine locks on the load worker. A newer load invalidates the stamp.
namespace commit {
using Cleanup=void(*)(void*);
inline Cleanup original{};
inline std::atomic_uint stamp{};
inline bool observed() {
    return state.pending.load() && stamp.load(std::memory_order_acquire)==state.serial.load();
}
void afterName(void* list) {
    const auto ticket=state.serial.load();
    const bool pending=state.pending.load();
    original(list);
    if (!pending || ticket!=state.serial.load() || !state.pending.load()) return;
    const auto* manager=RE::BGSSaveLoadManager::GetSingleton();
    if (manager && reinterpret_cast<std::uintptr_t>(manager)+0xBE0==reinterpret_cast<std::uintptr_t>(list))
        stamp.store(ticket,std::memory_order_release);
}
}

inline std::uint64_t fileTime() {
    FILETIME t{};
    GetSystemTimeAsFileTime(&t);
    return (std::uint64_t{t.dwHighDateTime}<<32)|t.dwLowDateTime;
}
inline std::uint32_t cellId(const RE::PlayerCharacter* p) {
    return p && p->parentCell ? static_cast<std::uint32_t>(p->parentCell->GetFormID()) : 0;
}
inline bool eligible(RE::PlayerCharacter* p) {
    return p && p->IsPlayerRef() && cellId(p) && p->IsInZeroGravity() && p->GetGravityScale()==0.f &&
           !static_cast<RE::TESObjectREFR*>(p)->IsDead(false) && !p->IsInWater() && !p->IsParalyzed();
}
inline std::optional<Resume> currentEva() noexcept {
    Resume value{};
    if (!evaQuery || !evaQuery(&value,sizeof value) || !value.ticket ||
        value.digest==storage::detail::Digest{} || !checkpoint::validPoint(value.xyz)) return {};
    return value;
}
inline bool sameSelection(const Resume& a,const Resume& b) {
    return a.ticket==b.ticket && a.digest==b.digest && a.xyz.x==b.xyz.x &&
        a.xyz.y==b.xyz.y && a.xyz.z==b.xyz.z && (!a.cell || a.cell==b.cell);
}
inline bool closeTo(Vec a,Vec b) {
    const auto delta=a-b;
    return checkpoint::validPoint(a) && checkpoint::validPoint(b) && delta.dot(delta)<=.25f;
}
inline bool validArrival(RE::PlayerCharacter* player,const Resume& active,const Record& record) {
    if (!active.cell || !eligible(player) || cellId(player)!=active.cell) return false;
    const auto actual=xyz(player->GetPosition());
    return closeTo(actual,active.xyz) && closeTo(actual,record.position) &&
        closeTo(record.position,active.xyz) &&
        checkpoint::plan(record,active.cell,actual)!=checkpoint::Action::reject;
}
inline bool sameLiveOwner(RE::PlayerCharacter* player,Session expected) {
    if (!player || player!=RE::PlayerCharacter::GetSingleton() || !player->currentProcess) return false;
    const auto middle=player->currentProcess->middleHigh;
    if (!middle || !middle->charController.get() || !player->parentCell) return false;
    return expected==Session{reinterpret_cast<std::uintptr_t>(player),
        reinterpret_cast<std::uintptr_t>(player->parentCell),
        reinterpret_cast<std::uintptr_t>(middle->charController.get())};
}

// An intermediate ship interior or exit autosave can outlive the normal
// selected-name channel. Keep only an independently authenticated numeric
// ticket. An ordinary save never grants a new ticket or consumes this one.
// Caller holds state.mutex. No file I/O or player queries on a loader event.
std::optional<Resume> observeEva() {
    auto& e=state.eva;
    if (!e.watch.load()) return {};
    const auto active=currentEva();
    if (!active || Clock::now()>=state.deadline || (e.selected && !sameSelection(*e.selected,*active))) {
        if (e.selected) { e.reset(); published.clearPreview(); }
        return {};
    }
    if (!e.selected) {
        state.pending.store(false);
        state.prepared.reset();
        state.retry.reset();
        published.clearPreview();
    }
    e.selected=active;
    return active;
}
inline std::optional<Record> readEva(const Resume& active) {
    const auto bytes=storage::loadAuthenticated(state.directory,active.digest);
    const auto record=bytes ? checkpoint::decode(*bytes) : std::nullopt;
    if (!record || !closeTo(record->position,active.xyz)) return {};
    return record;
}
// Only an input tick which actually published its frame can release cover.
// A projection preview and a failed frame build are not acknowledgements.
void viewApplied(RE::PlayerCharacter* player,Session owner,const Pose& view,unsigned generation) noexcept {
    try {
        std::scoped_lock guard(state.mutex);
        auto& e=state.eva;
        if (!e.offered.actor || e.offered!=owner || !e.selected || !e.preview ||
            generation!=e.generation || generation!=resets.load() || menuMask.load() || !view.valid()) return;
        e.offered={};
        const auto active=currentEva();
        const auto& saved=e.preview->view;
        if (!active || !sameSelection(*e.selected,*active) || !sameLiveOwner(player,owner) ||
            !validArrival(player,*active,*e.preview) ||
            saved.up.dot(view.up)<.99999f || saved.right.dot(view.right)<.99999f ||
            saved.forward.dot(view.forward)<.99999f) return;
        e.appliedGeneration.store(generation);
        e.applied.store(active->ticket);
    } catch (...) {}
}
std::uint64_t evaAppliedTicket() noexcept {
    const auto& e=state.eva;
    const auto ticket=e.applied.load();
    if (!ticket || !installed.load() || e.appliedGeneration.load()!=resets.load()) return 0;
    const auto current=currentEva();
    return current && current->cell && current->ticket==ticket && e.applied.load()==ticket ? ticket : 0;
}
inline std::optional<fs::path> selected() {
    auto* manager=RE::BGSSaveLoadManager::GetSingleton();
    const auto* name=manager ? manager->mostRecentSaveGame : nullptr;
    if (!name) return {};
    const auto length=strnlen_s(name,260);
    if (!length || length>=260) return {};
    const auto leaf=checkpoint::basename(std::string_view(name,length));
    if (!leaf || state.directory.empty()) return {};
    return state.directory / *leaf;
}
void capture(RE::PlayerCharacter* p,const Pose& view,bool third,FlightMode mode) {
    const Record sample{cellId(p),xyz(p->GetPosition()),view,third,mode};
    std::scoped_lock guard(state.mutex);
    if (!state.pending.load()) state.last=sample;
}
void forget() {
    std::scoped_lock guard(state.mutex);
    state.last.reset();
}

void cancelLoad() {
    std::scoped_lock guard(state.mutex);
    state.pending.store(false);
    ++state.serial;
    state.last.reset();
    state.prepared.reset();
    state.retry.reset();
    state.eva.reset();
    published.clearPreview();
}

// Steam can finish publishing the .sfs after the game's success event.
// Retry only that exact name and only for a bounded period.
void pump(bool force=false) noexcept {
    if (!state.queued.load(std::memory_order_acquire)) return;
    try {
        const auto now=Clock::now();
        std::scoped_lock guard(state.mutex);
        if (!force && now<state.nextTry) return;
        state.nextTry=now+250ms;
        for (auto it=state.writes.begin();it!=state.writes.end();) {
            if (now>=it->deadline || storage::save(it->file,it->bytes,it->earliest)) {
                if (it->file==state.checkedFile && !state.prepared) state.checkedFile.clear();
                it=state.writes.erase(it);
            } else ++it;
        }
        state.queued.store(!state.writes.empty(),std::memory_order_release);
    } catch (...) { /* Leave pending writes for the next bounded retry. */ }
}

void onEvent(unsigned op,unsigned status) {
    const auto now=Clock::now();
    if (checkpoint::loadOp(op)) {
        // The loader dispatches status 1 inside a nested routine BEFORE
        // writing manager +70. Wait for the subsequent commit notification.
        std::scoped_lock guard(state.mutex);
        ++state.serial;
        state.last.reset();
        state.saving.reset();
        state.saveType=0;
        state.deadline=now+120s;
        state.commitDeadline=now+5s;
        state.prepared.reset();
        state.checkedFile.clear();
        state.previewRetry={};
        state.retry.reset();
        state.pending.store(status==1,std::memory_order_release);
        state.eva.reset(status==1);
        ++resets;
        published.publish({});
        return;
    }
    if (!checkpoint::saveOp(op)) return;
    {
        std::scoped_lock guard(state.mutex);
        if (status==0) {
            state.pending.store(false);
            state.prepared.reset();
            state.retry.reset();
            published.clearPreview();
            ++state.serial;
            state.saving.reset();
            state.saveType=op;
            state.began=fileTime();
            auto* p=RE::PlayerCharacter::GetSingleton();
            if (state.last && eligible(p) && state.last->cell==cellId(p)) {
                auto sample=*state.last;
                sample.position=xyz(p->GetPosition());
                if (checkpoint::encode(sample)) state.saving=sample;
            } else if (state.eva.watch.load() && state.eva.selected && state.eva.preview) {
                const auto active=currentEva();
                if (active && sameSelection(*state.eva.selected,*active) &&
                    validArrival(p,*active,*state.eva.preview)) {
                    auto sample=*state.eva.preview;
                    sample.cell=active->cell;
                    sample.position=xyz(p->GetPosition());
                    state.saving=sample;
                }
            }
            return;
        }
        const auto record=state.saving;
        const auto type=state.saveType;
        state.saving.reset();
        state.saveType=0;
        // Verified 1.16.244 dispatch uses success=1 for both save and
        // load. Value 4 is also reached on an aborted save path.
        if (status!=1) return;
        const auto file=selected();
        // Supersede any delayed write, even if the replacement was made
        // outside zero G. Two writes must never claim one reused slot.
        if (file) {
            std::erase_if(state.writes,[&](const Write& w) {
                return !_wcsicmp(w.file.c_str(),file->c_str());
            });
            state.queued.store(!state.writes.empty(),std::memory_order_release);
        }
        if (!record || op!=type) return;
        const auto bytes=checkpoint::encode(*record);
        if (!file || !bytes) return;
        if (state.writes.size()>=8) state.writes.erase(state.writes.begin());
        state.writes.push_back({*file,*bytes,state.began,now+30s});
        state.queued.store(true,std::memory_order_release);
    }
    pump(true);
}

struct Events final : RE::BSTEventSink<RE::SaveLoadEvent> {
    RE::BSEventNotifyControl ProcessEvent(const RE::SaveLoadEvent& e,
                                         RE::BSTEventSource<RE::SaveLoadEvent>*) override {
        try { onEvent(static_cast<unsigned>(e.opType),static_cast<unsigned>(e.status)); }
        catch (...) { /* Always let native event processing continue. */ }
        return RE::BSEventNotifyControl::kContinue;
    }
} events;

void place(const Record& record,Session live,unsigned serial,unsigned generation,Vec before) {
    // A one-shot SFSE task. Reacquire every object and recheck that the
    // user has not already moved, switched cells, entered a menu or reloaded.
    if (!state.canPlace || serial!=state.serial.load() || generation!=resets.load() || menuMask.load() || !installed.load() || currentEva()) return;
    auto* player=RE::PlayerCharacter::GetSingleton();
    if (!eligible(player) || cellId(player)!=record.cell || !player->currentProcess) return;
    auto* middle=player->currentProcess->middleHigh;
    if (!middle || !middle->charController.get()) return;
    const Session actual{reinterpret_cast<std::uintptr_t>(player),
        reinterpret_cast<std::uintptr_t>(player->parentCell),
        reinterpret_cast<std::uintptr_t>(middle->charController.get())};
    const auto pos=xyz(player->GetPosition());
    const auto drift=pos-before;
    if (actual!=live || drift.dot(drift)>.25f ||
        checkpoint::plan(record,cellId(player),pos)!=checkpoint::Action::positionAndView) return;
    const auto& v=record.position;
    player->SetPosition(RE::NiPoint3{v.x,v.y,v.z},true);
}

// The loader reports success on a worker before it publishes the name.
// Only notify from that thread. The game task / input callback can acquire
// a fresh player and camera after the name is committed. Never run flight,
// synthesize input, move a controller or capture another save from here.
bool awaitingName() {
    if (state.eva.watch.load()) {
        std::scoped_lock guard(state.mutex);
        if (const auto active=observeEva()) return !active->cell;
    }
    if (!state.pending.load() || !state.committed || state.committed()) return false;
    std::scoped_lock guard(state.mutex);
    if (!state.pending.load() || state.committed()) return false;
    if (Clock::now()<state.commitDeadline) return true;
    // Never guess which slot to use if a verified loader skipped its exit.
    state.pending.store(false);
    published.clearPreview();
    return false;
}
inline bool previewMenu() { return (menuMask.load() & ~2u)==0; }
void prepare() noexcept {
    if (state.eva.watch.load() && installed.load() && previewMenu()) try {
        std::optional<Record> sample;
        std::optional<Resume> active;
        const auto generation=resets.load();
        {
            std::scoped_lock guard(state.mutex);
            active=observeEva();
            if (active) {
                // Missing companions are normal for pre-mod saves. Probe
                // once while waiting, once on arrival, then at handoff.
                auto& tried=active->cell ? state.eva.triedArrived : state.eva.triedWaiting;
                if (!state.eva.preview && !tried) {
                    tried=true;
                    state.eva.preview=readEva(*active);
                }
                sample=state.eva.preview;
            }
        }
        if (active) {
            if (!active->cell || !sample) return;
            auto* player=RE::PlayerCharacter::GetSingleton();
            const auto frame=validArrival(player,*active,*sample) ? makePreview(player,sample->view) : std::nullopt;
            std::scoped_lock guard(state.mutex);
            const auto fresh=observeEva();
            if (fresh && sameSelection(*active,*fresh) && generation==resets.load() && previewMenu()) {
                if (frame) published.publish(*frame);
                else published.clearPreview();
            }
            return;
        }
    } catch (...) { return; }
    if (!state.pending.load(std::memory_order_acquire) || !state.committed) return;
    try {
        const auto serial=state.serial.load();
        const auto generation=resets.load();
        if (!state.committed() || !installed.load() || !previewMenu()) return;
        pump();
        std::optional<Record> record;
        {
            std::scoped_lock guard(state.mutex);
            if (!state.pending.load() || serial!=state.serial.load() || state.retry) return;
            if (Clock::now()>state.deadline) {
                state.pending.store(false);
                published.clearPreview();
                return;
            }
            const auto file=selected();
            if (!file) { published.clearPreview(); return; }
            // Never cache a sharing failure as a missing companion. The
            // game may still own its save file when the name first commits.
            if (*file!=state.checkedFile || (state.previewRetry!=Clock::time_point{} &&
                                            Clock::now()>=state.previewRetry)) {
                state.prepared.reset();
                published.clearPreview();
                bool busy=false;
                const auto bytes=storage::load(*file,&busy);
                if (bytes) state.prepared=checkpoint::decode(*bytes);
                state.checkedFile=*file;
                state.previewRetry=busy ? Clock::now()+50ms : Clock::time_point{};
            }
            record=state.prepared;
        }
        if (!record) return;
        auto* player=RE::PlayerCharacter::GetSingleton();
        std::optional<Frame> draft;
        if (eligible(player) && checkpoint::plan(*record,cellId(player),xyz(player->GetPosition()))
                                !=checkpoint::Action::reject)
            draft=makePreview(player,record->view);
        std::scoped_lock guard(state.mutex);
        if (!state.pending.load() || serial!=state.serial.load() || generation!=resets.load() ||
            state.retry || !previewMenu() || !installed.load()) return;
        if (!draft) { published.clearPreview(); return; }
        published.publish(*draft);
    } catch (...) { /* Resume can retry when gameplay begins. */ }
}

// A pending retry, a preview or an invalid save must leave the controls
// alone. Only hand off the new mode together with its verified live view.
std::optional<Pose> resume(RE::PlayerCharacter* player,Session live,bool idle,FlightMode& mode) noexcept {
    if (state.eva.watch.load()) try {
        pump(true);
        const auto generation=resets.load();
        std::scoped_lock guard(state.mutex);
        auto& e=state.eva;
        const auto active=observeEva();
        if (active) {
            if (!active->cell || menuMask.load() || generation!=resets.load()) return {};
            // The first playable sample is the only opportunity. Even a
            // missing/busy file cannot turn the player on a later frame.
            e.watch.store(false);
            const auto record=readEva(*active);
            const auto fresh=currentEva();
            if (!record || !fresh || !sameSelection(*active,*fresh) ||
                !sameLiveOwner(player,live) || !validArrival(player,*fresh,*record) ||
                generation!=resets.load() || menuMask.load()) {
                published.clearPreview();
                return {};
            }
            e.preview=record;
            e.offered=live;
            e.generation=generation;
            mode=record->mode;
            return record->view;
        }
        e.watch.store(false);
    } catch (...) { return {}; }
    if (!state.pending.load(std::memory_order_acquire)) return {};
    try {
        const auto now=Clock::now();
        const auto serial=state.serial.load(), generation=resets.load();
        pump(true);
        std::optional<Record> record;
        bool late=false;
        checkpoint::Action action=checkpoint::Action::reject;
        const auto pos=player ? xyz(player->GetPosition()) : Vec{};
        {
            std::scoped_lock guard(state.mutex);
            if (!state.pending.load() || serial!=state.serial.load() || menuMask.load() ||
                generation!=resets.load() || (state.committed && !state.committed())) return {};
            const auto finish=[&] {
                state.pending.store(false);
                state.retry.reset();
                state.prepared.reset();
            };
            const auto reject=[&]() -> std::optional<Pose> {
                finish();
                published.clearPreview();
                return {};
            };
            const auto file=selected();
            if (now>state.deadline || !file || !eligible(player)) return reject();
            late=state.retry.has_value();
            if (late && (!idle || now>=state.retry->until || state.retry->file!=*file ||
                         state.retry->owner!=live || state.retry->generation!=generation))
                return reject();
            // Recheck the contents when handing off from preview. A reused
            // name alone never identifies the selected save. During a brief
            // ship rebuild wait for a safe location before hashing again.
            if (late && state.prepared && *file==state.checkedFile &&
                checkpoint::plan(*state.prepared,cellId(player),pos)==checkpoint::Action::reject)
                return {};
            bool busy=false;
            const auto bytes=storage::load(*file,&busy);
            if (bytes) record=checkpoint::decode(*bytes);
            if (record) action=checkpoint::plan(*record,cellId(player),pos);
            if (action==checkpoint::Action::reject) {
                // Allow a reconstructed ship to finish placing the player.
                // Never relax the original cell or distance checks.
                const bool ship=record && (record->cell>>24)==0xff &&
                    (cellId(player)>>24)==0xff && checkpoint::validPoint(pos);
                if (!idle || (!busy && !ship)) return reject();
                if (!late) state.retry=Retry{*file,live,now+350ms,generation};
                state.checkedFile=*file;
                state.prepared=record;
                published.clearPreview();
                return {};
            }
            finish();
        }
        if (serial!=state.serial.load() || generation!=resets.load() || menuMask.load()) return {};
        // Late recovery is orientation-only. Never pull an active player
        // back to an earlier location after normal gameplay has begun.
        if (state.canPlace && !late && action==checkpoint::Action::positionAndView) {
            if (auto* tasks=SFSE::GetTaskInterface()) {
                tasks->AddTask([saved=*record,live,serial,generation,pos]{
                    place(saved,live,serial,generation,pos);
                });
            }
        }
        mode=record->mode;
        return record->view;
    } catch (...) { return {}; }
}

void start(const fs::path& folder,bool (*committed)()=nullptr,bool canPlace=false) {
    auto* source=RE::SaveLoadEvent::GetEventSource();
    auto* tasks=SFSE::GetTaskInterface();
    if (!source || !tasks || !folder.is_absolute()) return;
    state.directory=folder;
    // SFSE plugins live for the process lifetime. Resolve only the optional
    // versioned export after data load, never a game offset or borrowed object.
    const auto module=GetModuleHandleW(L"LMOSWorldTransferProbe.dll");
    evaQuery=module ? std::bit_cast<Query>(GetProcAddress(module,"LMOS_QueryEvaResumeR1")) : nullptr;
    state.canPlace=canPlace;
    state.committed=committed;
    tasks->AddPermanentTask([]{pump(); prepare();});
    source->RegisterSink(&events);
    saveBridge={capture,resume,forget,cancelLoad,prepare,awaitingName,viewApplied};
}
}
}
