#include <RE/Starfield.h>
#include <RE/P/Projectile.h>
#include <RE/E/Events.h>
#include <RE/T/TESObjectWEAP.h>
#include <RE/S/Script.h>
#include <RE/C/ConsoleLog.h>
#include "console_slot.hpp"
#include "hook_policy.hpp"
#include <SFSE/SFSE.h>
#include "options.hpp"
#include "flight.hpp"
#include "cinematic.hpp"

#include <atomic>
#include <chrono>
#include <cstring>
#include <mutex>

extern "C" float RZGThrowPitch(RE::PlayerCharacter*);
extern "C" void RZGShotAngles(const rzg::Vec*,float*,float*);
extern "C" void* RZGShotOrigin(void*,const rzg::Vec*,void*);
extern "C" void RZGPatternAngles(const rzg::Vec*,float*,float*);
extern "C" void* RZGPatternOrigin(void*,const rzg::Vec*,void*);
extern "C" void RZGTrailAnimate(RE::NiAVObject*,float);
extern "C" bool RZGTrailProject(void*,const rzg::Vec*,rzg::Vec*);
extern "C" void RZGComparePitch();
extern "C" void RZGCheckEndpoint();
extern "C" float RZGCameraHeight(RE::TESObjectREFR*);

SFSE_PLUGIN_VERSION = []() noexcept {
    SFSE::PluginVersionData version{};
    version.PluginVersion({1, 1, 28});
    version.PluginName("RealZeroGMovement");
    version.AuthorName("N3R3V4R");
    version.UsesAddressLibrary(true);
    version.IsLayoutDependent(true);
    version.CompatibleVersions({SFSE::RUNTIME_SF_1_16_244});
    return version;
}();

namespace {
using namespace rzg;
static_assert(static_cast<unsigned>(RE::FormType::kACHR)==0x4B);
static_assert(offsetof(RE::TESForm,formType)==0x2E);
static_assert(sizeof(RE::ProjectileLaunchData)==0xF8 && sizeof(RE::Location)==0x18);
static_assert(offsetof(RE::ProjectileLaunchData,origin)==0 && offsetof(RE::ProjectileLaunchData,unk98)==0x98);
static_assert(offsetof(RE::ProjectileLaunchData,projectileBase)==0x30);
static_assert(offsetof(RE::ProjectileLaunchData,homingTarget)==0x50);
static_assert(offsetof(RE::ProjectileLaunchData,spell)==0x60 && offsetof(RE::ProjectileLaunchData,fromWeapon)==0x70);
static_assert(offsetof(RE::ProjectileLaunchData,shooter)==0x38);
static_assert(offsetof(RE::ProjectileLaunchData,destination)==0x24);
static_assert(RE::CameraState::kDialogue==17);
static_assert(offsetof(RE::PlayerCamera,cameraStates)+17*sizeof(void*)==0x210);
static_assert(offsetof(RE::TESForm, formID) == 0x28);
static_assert(offsetof(RE::TESObjectREFR, data) == 0x80);
static_assert(offsetof(RE::TESObjectREFR, loadedData) == 0xB8);
static_assert(offsetof(RE::Actor, currentProcess) == 0x228);
static_assert(offsetof(RE::Actor, boolBits) == 0x208);
static_assert(offsetof(RE::NiAVObject, parent) == 0x38 && offsetof(RE::NiAVObject, local) == 0x40);
static_assert(offsetof(RE::NiAVObject, world) == 0x80);
static_assert(offsetof(RE::NiAVObject, worldBound)==0x100 && offsetof(RE::NiAVObject,flags)==0x118);
static_assert(std::is_trivially_copyable_v<RE::NiTransform>);
static_assert(sizeof(RE::NiTransform) == 0x40);
static_assert(offsetof(RE::NiTransform, translate) == 0x30 && offsetof(RE::NiTransform, scale) == 0x3C);
static_assert(offsetof(RE::ButtonEvent, value) == 0x48);
}

static_assert(offsetof(RE::TESEquipEvent,actor)==0 && offsetof(RE::TESEquipEvent,baseObject)==8);
static_assert(offsetof(RE::TESEquipEvent,equipped)==0x12);
static_assert(offsetof(RE::TESObjectWEAP,formEditorID)==0x238);
namespace {
bool isSwitchItem(std::uint32_t id) {
    const auto* weapon=RE::TESForm::LookupByID<RE::TESObjectWEAP>(id);
    return weapon && std::string_view(weapon->formEditorID)=="RZG_ZeroGSwitch";
}
}

#include "heading.hpp"
#include "callbacks.hpp"
#include "persistence.hpp"
#include <shlobj.h>
#include "geometry_query.hpp"
#include "hook_owner.hpp"

extern "C" __declspec(dllexport) std::uint64_t RZG_EvaViewAppliedR1() noexcept {
    return persistence::evaAppliedTicket();
}

namespace { bool nativeGeometryPair{}; }
extern "C" IMAGE_DOS_HEADER __ImageBase;
extern "C" __declspec(dllexport) std::uint32_t __cdecl RZG_QueryGeometryHooksV1(
    std::uint32_t bytes, RZG::GeometryV1::Snapshot* out) noexcept {
    // The final install store publishes both forwarders, which are immutable
    // thereafter. The user's mode, menus, player and save state are irrelevant.
    if (!installed.load(std::memory_order_acquire) || precedingWorld || !nativeGeometryPair) return 0;
    using Address=std::uintptr_t;
    return rzg::geometry::report(bytes,out,reinterpret_cast<Address>(GetModuleHandleW(nullptr)),
        reinterpret_cast<Address>(&__ImageBase),reinterpret_cast<Address>(onWorld),
        reinterpret_cast<Address>(onBounds),reinterpret_cast<Address>(updateWorld),
        reinterpret_cast<Address>(submitBounds),[](Address at,Address& value) noexcept {
            SIZE_T count{};
            return ReadProcessMemory(GetCurrentProcess(),reinterpret_cast<const void*>(at),
                                     &value,sizeof(value),&count) && count==sizeof(value);
        });
}
static_assert(std::is_same_v<decltype(&RZG_QueryGeometryHooksV1),RZG::GeometryV1::Query>);

static_assert(offsetof(RE::TESForm,nativeHandle)==0x24);
static_assert(offsetof(RE::BGSSaveLoadManager,mostRecentSaveGame)==0x70);
static_assert(offsetof(RE::SaveLoadEvent,opType)==0x0C && offsetof(RE::SaveLoadEvent,status)==0x0D);


namespace {
#include "display_checks.hpp"

// CCC owns its complete camera whenever it is enabled. A stale INI
// by itself must not disable the ordinary Starfield dialogue bank.
CinematicSettings cinematicSettings;
void detectCinematicCamera() {
    auto module=GetModuleHandleW(L"CinematicConversationCameraSF.dll");
    if (!module) return;
    // If settings are unavailable, leave shots to the loaded director.
    conversation::cinematic.store(true);
    wchar_t path[32768]{};
    const auto count=GetModuleFileNameW(module,path,32768);
    if (!count || count>=32768) return;
    try {
        cinematicSettings.bind(std::filesystem::path(path));
        conversation::cinematic.store(cinematicSettings.enabled);
    } catch (...) {
        // Keep movement available even when a plugin path can't be read.
    }
}

const void* activeThirdPerson(void* object,const Frame& f) {
    const auto* camera=RE::PlayerCamera::GetSingleton();
    if (!camera || camera!=object || camera->cameraRoot.get()!=f.camera ||
        !camera->currentState || !camera->IsInThirdPerson()) return nullptr;
    const auto* state=camera->currentState;
    static const auto base=REX::FModule::GetExecutingModule().GetBaseAddress();
    if (loadAt<std::uintptr_t>(state,0)!=base+0x4D05BC8 ||
        loadAt<const void*>(state,0x48)!=camera ||
        loadAt<std::uint32_t>(state,0x50)!=RE::CameraState::kThirdPerson ||
        loadAt<std::uint32_t>(camera,0xB0)!=f.playerHandle) return nullptr;
    auto* actor=RE::PlayerCharacter::GetSingleton();
    if (!actor || !actor->IsPlayerRef() || actor->nativeHandle!=f.playerHandle ||
        !actor->parentCell) return nullptr;
    // Sweep the actual rotating shoulder until it reaches the vanilla
    // position. Zoom and distance overrides stop on the first gravity tick.
    if (f.settling()) {
        if (expired(f) || f.owner.actor!=reinterpret_cast<uintptr_t>(actor) ||
            f.owner.cell!=reinterpret_cast<uintptr_t>(actor->parentCell)) return nullptr;
    } else if (!actor->IsInZeroGravity() || actor->GetGravityScale()!=0.f) return nullptr;
    return state;
}

static_assert(offsetof(RE::SCRIPT_FUNCTION,executeFunction)==0x30);
static_assert(offsetof(RE::SCRIPT_FUNCTION,compileFunction)==0x38);
static_assert(offsetof(RE::SCRIPT_FUNCTION,conditionFunction)==0x40);
static_assert(sizeof(RE::SCRIPT_FUNCTION)==0x58);

void showMode(const char* message) {
    if (auto* console=RE::ConsoleLog::GetSingleton())
        console->PrintLine("Real Zero G Movement - %s",message);
}
bool toggleFromConsole(const RE::SCRIPT_PARAMETER*,const char*,RE::TESObjectREFR*,
                       RE::TESObjectREFR*,RE::Script*,RE::ScriptLocals*,float*,std::uint32_t*) {
    showMode(consoleSwitch.request());
    return true;
}
void registerConsole(std::uintptr_t base) {
    const REL::Relocation<std::uintptr_t> commands{RE::ID::Script::GetConsoleCommands};
    const REL::Relocation<std::uintptr_t> scripts{RE::ID::Script::GetScriptCommands};
    const REL::Relocation<std::uintptr_t> log{RE::ID::ConsoleLog::Singleton};
    const REL::Relocation<std::uintptr_t> print{RE::ID::ConsoleLog::Print};
    if (commands.offset()!=command::commandsRva || scripts.offset()!=command::scriptsRva ||
        log.offset()!=0x61DF7A0 || print.offset()!=0x1EAA980)
        return errors::startup("RZGToggle unavailable. Console address mismatch.");
    const auto table=[](const auto& start,std::size_t n) {
        return std::span(reinterpret_cast<RE::SCRIPT_FUNCTION*>(start.address()),n);
    };
    const RE::SCRIPT_FUNCTION* occupied{};
    if (const auto* error=command::bind(table(commands,command::consoleCount),table(scripts,command::scriptCount),
                                       reinterpret_cast<const char*>(base+0x4BB1108),
                                       reinterpret_cast<const char*>(base+0x4AF4430),
                                       base+0xC16DD0,toggleFromConsole,&occupied)) {
        if (!occupied) return errors::startup(error);
        const auto site=reinterpret_cast<std::uintptr_t>(&occupied->executeFunction)-base;
        errors::startup(error,{site,hooks::ownerOfTarget(reinterpret_cast<std::uintptr_t>(occupied->executeFunction))});
    }
}

// Keep a reference for the lifetime of each installed predecessor.
// Validate executable image ownership of both the slot and SFSE entry.
// A module name alone never authorizes forwarding.
bool retainDirectPlugin(std::uintptr_t target) {
    if (!target) return false;
    HMODULE module{};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS,
                            reinterpret_cast<LPCWSTR>(target),&module)) return false;
    const auto image=reinterpret_cast<std::uintptr_t>(module);
    if (module!=GetModuleHandleW(nullptr) && module!=reinterpret_cast<HMODULE>(&__ImageBase) &&
        RZG::GeometryV1::detail::imageCode(image,target) &&
        RZG::GeometryV1::detail::imageCode(image,reinterpret_cast<std::uintptr_t>(
            GetProcAddress(module,"SFSEPlugin_Load")))) return true;
    FreeLibrary(module);
    return false;
}

// Use the checked value as the compare operand so a different plugin
// installing a handler between preflight and publication always wins.
bool claimSlot(std::uintptr_t table,unsigned index,std::uintptr_t expected,auto callback) {
    auto* slot=reinterpret_cast<void**>(table)+index;
    if (reinterpret_cast<std::uintptr_t>(slot)%alignof(void*)) return false;
    DWORD old{};
    if (!VirtualProtect(slot,sizeof(void*),PAGE_READWRITE,&old)) return false;
    void* before=reinterpret_cast<void*>(expected);
    void* after=reinterpret_cast<void*>(callback);
    auto* observed=InterlockedCompareExchangePointer(slot,after,before);
    DWORD ignored{};
    if (!VirtualProtect(slot,sizeof(void*),old,&ignored))
        errors::startup("Could not restore a callback table's page protection.");
    return observed==before && *slot==after;
}

void install(SFSE::MessagingInterface::Message* message) {
    if (message->type != SFSE::MessagingInterface::kPostDataLoad || installed.load()) return;
    auto* ui = RE::UI::GetSingleton();
    if (!ui) {
        return errors::stop("UI unavailable");
    }

    // Only 1.16.244.0 is supported. Verify each slot before changing it.
    const auto base = REX::FModule::GetExecutingModule().GetBaseAddress();
    // Keep the command available to explain failed movement compatibility checks.
    registerConsole(base);
    const auto at=[base](std::uintptr_t offset,hooks::Bytes bytes) {
        return !std::memcmp(reinterpret_cast<const void*>(base+offset),bytes.begin(),bytes.size());
    };
    const auto wrap=[&](std::uintptr_t site,auto hook,std::uintptr_t originalRva) {
        const auto address=base+site;
        return hooks::redirect(address,0xE8,base+originalRva,[&] {
            return REL::GetTrampoline().write_call<5>(address,hook);
        });
    };
    const auto comparison=[&](std::uintptr_t site,hooks::Bytes bytes,auto hook) {
        return hooks::compare(base+site,bytes,[&] {
            REL::GetTrampoline().write_call<5>(base+site,hook);
        });
    };
    REL::Relocation<std::uintptr_t> manager{RE::VTABLE::PlayerControls__Manager[8]};
    REL::Relocation<std::uintptr_t> camera{RE::VTABLE::NiNode[0]};
    REL::Relocation<std::uintptr_t> model{RE::VTABLE::BSFadeNode[0]};
    const auto slot = [](auto& table, int index) {
        return reinterpret_cast<const std::uintptr_t*>(table.address())[index];
    };
    // Resolve only known locations for a failed feature. A destination
    // identifies the current handler, not necessarily the author of a patch.
    const auto callInfo=[base](std::initializer_list<std::uintptr_t> sites) {
        for (const auto site:sites) {
            auto module=hooks::ownerOfCall(base+site);
            if (!module.empty()) return errors::Hook{site,std::move(module)};
        }
        return errors::Hook{sites.size() ? *sites.begin() : 0,{}};
    };
    const auto slotInfo=[&](auto& table,std::uintptr_t expected,int index) {
        if (table.offset()!=expected) return errors::Hook{};
        return errors::Hook{expected+sizeof(void*)*index,hooks::ownerOfTarget(slot(table,index))};
    };
    REL::Relocation<std::uintptr_t> particle{REL::ID(478216)};
    REL::Relocation<std::uintptr_t> mesh{REL::ID(498008)}, dynamicMesh{REL::ID(498139)},
                                    legacyMesh{REL::ID(498258)}, third{REL::ID(459751)};
    constexpr int boundSlot=0x4E;
    const auto meshLayout=[&](auto& table,std::uintptr_t offset) {
        return table.offset()==offset && slot(table,0x4F)==base+0x2BDD030 &&
               slot(table,0x56)==base+0x2BDB590;
    };
    const auto meshInfo=[&](auto& table,std::uintptr_t expected) {
        if (table.offset()!=expected) return errors::Hook{};
        if (slot(table,boundSlot)==base+0x2BD87C0) {
            if (slot(table,0x4F)!=base+0x2BDD030) return slotInfo(table,expected,0x4F);
            if (slot(table,0x56)!=base+0x2BDB590) return slotInfo(table,expected,0x56);
        }
        return slotInfo(table,expected,boundSlot);
    };
    if (!meshLayout(mesh,0x4EF0380))
        return errors::stop("Player mesh functions changed. Movement disabled.",meshInfo(mesh,0x4EF0380));
    std::uintptr_t displayCheck{};
    if (!verifiedDisplay([&](std::uintptr_t offset,hooks::Bytes bytes) {
            displayCheck=offset;
            return at(offset,bytes);
        }))
        return errors::stop("Player mesh or world transform code changed. Movement disabled.",callInfo({displayCheck}));
    constexpr auto inputSlot = 1;
    constexpr auto worldSlot = 0x4F;
    static_assert(0x4EEFB60+sizeof(void*)*worldSlot==RZG::GeometryV1::worldSlot);
    static_assert(0x4EF0380+sizeof(void*)*boundSlot==RZG::GeometryV1::boundsSlot);
    constexpr std::uint8_t dispatch[]{
        0x48,0x8D,0x94,0x24,0xC0,0x00,0x00,0x00, 0x49,0x8D,0x48,0x20, 0xC5,0xF8,0x77,
        0xE8,0xFB,0x25,0x00,0x00, 0xC5,0xFA,0x10,0x84,0x24,0x20,0x01,0x00,0x00
    };
    constexpr std::uint8_t callee[]{
        0x4C,0x8B,0xDC,0x56,0x48,0x81,0xEC,0xD0,0x00,0x00,0x00,0x8B,0x01,0x48,0x8B,0xF2,
        0x85,0xC0,0x0F,0x84,0xBB,0x01,0x00,0x00,0x49,0x89,0x5B,0x08,0x48,0x8B,0x59,0x08
    };
    constexpr std::uint8_t tail[]{
        0x48,0x8B,0xD3,0x48,0x8B,0xCF,0x48,0x8B,0x5C,0x24,0x30,0x48,0x83,0xC4,0x20,0x5F,
        0xE9,0x36,0xF3,0xFF,0xFF
    };
    constexpr std::uint8_t renderer[]{
        0x48,0x8B,0xC4,0x53,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x41,0x57,0x48,0x81,
        0xEC,0x50,0x02,0x00
    };
    const auto jump=base+0x2BDD055;
    const auto geometry=base+0x2BDC390;
    if (std::memcmp(reinterpret_cast<const void*>(jump-16),tail,sizeof tail) ||
        std::memcmp(reinterpret_cast<const void*>(geometry),renderer,sizeof renderer))
        return errors::stop("Player geometry submission changed. Movement disabled.",callInfo({0x2BDD055,0x2BDC390}));
    // Verify the class independently of who composes its world transform.
    const bool particleSafe=particle.offset()==0x4D8CD48 &&
        slot(particle,0x49)==base+0x2BD46C0 && slot(particle,0x4A)==base+0x2BD4750 &&
        slot(particle,0x50)==base+0x2BD4840;
    const auto matchesBytes=[base](std::uintptr_t offset,const auto& signature) {
        return !std::memcmp(reinterpret_cast<const void*>(base+offset),signature,sizeof signature);
    };
    const auto call = base + 0x2BDCC30;
    const auto original = base + 0x2BDF230;
    if (std::memcmp(reinterpret_cast<const void*>(call-15), dispatch, sizeof dispatch) ||
        std::memcmp(reinterpret_cast<const void*>(original), callee, sizeof callee)) {
        return errors::stop("Skin palette functions changed. Movement disabled.",callInfo({0x2BDCC30,0x2BDF230}));
    }
    if (manager.offset()!=0x4C43F70 || camera.offset()!=0x4EEFB60)
        return errors::stop("Input or camera table mismatch. Movement disabled.");
    const auto inputTarget=slot(manager,inputSlot);
    const auto inputHandler=hooks::predecessor(inputTarget,base+0x12C5730,
        reinterpret_cast<std::uintptr_t>(onInput),retainDirectPlugin,hooks::inputJump);
    if (!inputHandler)
        return errors::stop("Player input slot has an unrecognized target. No input hook installed.",
                            {manager.offset()+sizeof(void*)*inputSlot,hooks::ownerOfTarget(inputTarget)});
    const auto worldTarget=base+RZG::GeometryV1::worldNative;
    const auto cameraTarget=slot(camera,worldSlot);
    if (cameraTarget!=worldTarget && !retainDirectPlugin(cameraTarget))
        return errors::stop("Camera update has an unrecognized handler. Movement disabled.",
                            slotInfo(camera,0x4EEFB60,worldSlot));
    REL::Relocation<std::uintptr_t> delta{REL::ID(936961)};
    REL::Relocation<std::uintptr_t> speed{REL::ID(926204)};
    if (delta.offset()!=0x5FBF9AC || speed.offset()!=0x5F55FA0) {
        return errors::stop("timing or camera speed mismatch");
    }
    realTimeDelta=reinterpret_cast<const float*>(delta.address());
    cameraSpeed=reinterpret_cast<const float*>(speed.address());
    REL::Relocation<std::uintptr_t> povDelay{REL::ID(925959)};
    if (povDelay.offset()==0x5F55448)
        switchDelay=reinterpret_cast<const float*>(povDelay.address());
    else errors::startup("Perspective switch delay unavailable. Using 0.25 seconds.");
    baseInput=reinterpret_cast<InputFn>(base+0x12C5730);
    processInput=reinterpret_cast<InputFn>(inputHandler);
    if (cameraTarget!=worldTarget) precedingWorld=reinterpret_cast<UpdateFn>(cameraTarget);
    const auto boundsTarget=base+RZG::GeometryV1::boundsNative;
    updateWorld=reinterpret_cast<UpdateFn>(worldTarget);
    submitBounds=reinterpret_cast<UpdateFn>(boundsTarget);
    submitPalette=reinterpret_cast<PaletteFn>(original);
    submitGeometry=reinterpret_cast<UpdateFn>(geometry);

    // Private skin and rigid submissions must go directly to the verified
    // game reader. Shared NiNode dispatch has its own entry and callback.
    if (!hooks::redirect(jump,0xE9,geometry,[&] {
            return REL::GetTrampoline().write_jmp<5>(jump,onGeometry);
        })) return errors::stop("Could not install player geometry callback.",callInfo({jump-base}));
    if (!wrap(call-base,onPalette,original-base))
        return errors::stop("Could not install skin palette callback.",callInfo({call-base}));
    if (!claimSlot(camera.address(),worldSlot,cameraTarget,precedingWorld ? onSharedWorld : onWorld))
        return errors::stop("Could not install camera callback. Movement disabled.",slotInfo(camera,0x4EEFB60,worldSlot));
    if (!hooks::unchanged(inputTarget,inputHandler,hooks::inputJump) ||
        !claimSlot(manager.address(),inputSlot,inputTarget,onInput))
        return errors::stop("Could not install player input callback. Movement disabled.",slotInfo(manager,0x4C43F70,inputSlot));
    ui->RegisterSink<RE::MenuOpenCloseEvent>(&menus);

    // Never let a model-only predecessor service NiNode, dialogue or FX.
    // The arm displacement code can use the current live pose instead.
    if (model.offset()!=0x4D6A920 || slot(model,worldSlot)!=worldTarget ||
        !claimSlot(model.address(),worldSlot,worldTarget,onWorld))
        errors::startup("Skipping the separate model update. Arm and jet alignment may differ.",
                        slotInfo(model,0x4D6A920,worldSlot));

    // A bounds reader receives a temporary player transform. Only claim
    // stock handlers. The other two mesh classes remain independent.
    std::uintptr_t boundsCheck{};
    if (verifiedBounds([&](std::uintptr_t offset,hooks::Bytes bytes) {
            boundsCheck=offset;
            return at(offset,bytes);
        })) {
        const auto takeBounds=[&](auto& table,std::uintptr_t offset) {
            return meshLayout(table,offset) && slot(table,boundSlot)==boundsTarget &&
                   claimSlot(table.address(),boundSlot,boundsTarget,onBounds);
        };
        const bool primary=takeBounds(mesh,0x4EF0380);
        nativeGeometryPair=primary && !precedingWorld;
        if (!primary)
            errors::startup("Skipping base mesh bounds correction and geometry API v1. Player gear may clip.",
                            meshInfo(mesh,0x4EF0380));
        if (!takeBounds(dynamicMesh,0x4EF2890))
            errors::startup("Skipping dynamic mesh bounds correction.",meshInfo(dynamicMesh,0x4EF2890));
        if (!takeBounds(legacyMesh,0x4EF4990))
            errors::startup("Skipping legacy mesh bounds correction.",meshInfo(legacyMesh,0x4EF4990));
    } else {
        errors::startup("Skipping all mesh bounds corrections and geometry API v1. Player gear may clip.",
                        callInfo({boundsCheck}));
    }
    if (precedingWorld && GetModuleHandleW(L"LMOSWorldTransferProbe.dll"))
        errors::startup("Shared camera handler active. Spacewalk cannot verify the direct geometry route.",
                        {RZG::GeometryV1::worldSlot,hooks::ownerOfTarget(cameraTarget)});

    if (particleSafe) {
        particleTable=particle.address();
        if (slot(particle,worldSlot)!=worldTarget ||
            !claimSlot(particle.address(),worldSlot,worldTarget,onParticle))
            errors::startup("Skipping boost pack particle world placement. Jet updates are checked separately.",
                            slotInfo(particle,0x4D8CD48,worldSlot));
    } else {
        errors::Hook info{};
        for (auto index:{0x49,0x4A,0x50}) {
            info=slotInfo(particle,0x4D8CD48,index);
            if (!info.module.empty()) break;
        }
        errors::startup("Skipping boost pack particle placement and jet updates.",std::move(info));
    }

    // A private beam transform is safe only for the known game reader.
    updateLaser=reinterpret_cast<LaserFn>(base+0xFBDD00);
    if (!verifiedBeam(at) || !wrap(0x102BD43,onLaser,0xFBDD00))
        errors::startup("Skipping laser sight and beam correction, including MagPulse and Magshear.",callInfo({0x102BD43,0xFBDD00}));
    // The solver is shared by the first burst and each live light update.
    // Keep both calls native if one cannot be claimed. A separate guard
    // covers particle layers bound to a private BSValueNode.
    REL::Relocation<std::uintptr_t> solveFlash{REL::ID(104906)},refreshFlash{REL::ID(104907)},
                                    flashNode{REL::ID(473463)};
    flash::original=reinterpret_cast<flash::Solve>(base+0x1B36D80);
    flash::refresh=reinterpret_cast<flash::Refresh>(base+0x1B36FD0);
    std::uintptr_t flashMismatch{};
    const auto checkFlash=[&](std::uintptr_t address,hooks::Bytes bytes) {
        if (at(address,bytes)) return true;
        flashMismatch=address;
        return false;
    };
    flash::enabled=solveFlash.offset()==0x1B36D80 && verifiedFlash(checkFlash) &&
                   wrap(0x1B370E8,flash::onSolve,0x1B36D80) && wrap(0x1B37429,flash::onSolve,0x1B36D80);
    if (!flash::enabled) {
        auto info=callInfo({0x1B370E8,0x1B37429,0x1B36D80});
        if (flashMismatch && info.module.empty()) info.rva=flashMismatch;
        errors::startup("Skipping muzzle flash correction, including light and particles.",std::move(info));
    } else if (refreshFlash.offset()==0x1B36FD0 && flashNode.offset()==0x4D73D58 &&
               slot(flashNode,0x4F)==base+0x24AB300 && slot(flashNode,0x51)==base+0x2BD25F0 &&
               verifiedFlashAnchor(checkFlash) && wrap(0x1B36AB7,flash::onRefresh,0x1B36FD0)) {
        flash::nodeTable=flashNode.address();
    } else {
        auto info=callInfo({0x1B36AB7,0x1B36FD0});
        if (flashMismatch && info.module.empty()) info.rva=flashMismatch;
        if (flashNode.offset()==0x4D73D58 && slot(flashNode,0x4F)!=base+0x24AB300)
            info=slotInfo(flashNode,0x4D73D58,0x4F);
        else if (flashNode.offset()==0x4D73D58 && slot(flashNode,0x51)!=base+0x2BD25F0)
            info=slotInfo(flashNode,0x4D73D58,0x51);
        errors::startup("Skipping attached muzzle flash particles. Flash and light placement remain available.",
                        std::move(info));
    }
    REL::Relocation<std::uintptr_t> drawTrail{REL::ID(81506)},trailLens{REL::ID(113461)};
    trail::originalScale=reinterpret_cast<trail::ScaleFn>(base+0x1B08D90);
    trail::originalDraw=reinterpret_cast<trail::Draw>(drawTrail.address());
    trail::originalLens=reinterpret_cast<trail::Lens>(trailLens.address());
    trail::originalCopy=reinterpret_cast<trail::CopyFn>(base+0x2CF1F0);
    const auto tracerTable=base+0x4CC9DC8;
    std::uintptr_t trailMismatch{};
    const auto checkTrail=[&](std::uintptr_t address,hooks::Bytes bytes) {
        if (at(address,bytes)) return true;
        trailMismatch=address;
        return false;
    };
    if (drawTrail.offset()==0x126CB80 && *reinterpret_cast<const std::uintptr_t*>(tracerTable+0x9D0)==base+0x1B07160 &&
        verifiedTrail(checkTrail) && wrap(0x1B07C55,trail::onStart,0x1B08D90) &&
        wrap(0x1B085C8,RZGTrailAnimate,0x126CB80) && wrap(0x1B081D6,trail::onPacket,0x2CF1F0))
        trail::visualTable=tracerTable;
    else {
        constexpr auto entry=0x4CC9DC8+0x9D0;
        const auto handler=*reinterpret_cast<const std::uintptr_t*>(base+entry);
        auto info=handler!=base+0x1B07160 ? errors::Hook{entry,hooks::ownerOfTarget(handler)}
            : callInfo({0x1B07C55,0x1B085C8,0x1B081D6,0x126CB80,0x1B08D90,0x2CF1F0});
        if (trailMismatch && info.module.empty()) info.rva=trailMismatch;
        errors::startup("Skipping projectile trail correction, including refresh and projection.",std::move(info));
    }
    if (trail::visualTable) {
        trail::firstEnabled=trailLens.offset()==0x1E93980 && verifiedTrailLens(checkTrail) &&
                            wrap(0x1B077CA,RZGTrailProject,0x1E93980);
        if (!trail::firstEnabled) {
            auto info=callInfo({0x1B077CA,0x1E93980});
            if (trailMismatch && info.module.empty()) info.rva=trailMismatch;
            errors::startup("Skipping first-person projectile trails. Third-person correction remains available.",
                            std::move(info));
        }
    }

    // The native reticle and secondary origin already use the composed
    // camera. Only the incoming raw muzzle still belongs to the unrolled rig.
    REL::Relocation<std::uintptr_t> gunRequest{REL::ID(105062)},gunAngles{REL::ID(107238)};
    REL::Relocation<std::uintptr_t> muzzleLocation{REL::ID(36206)};
    const bool nativeAngles=gunAngles.offset()==0x1C25900 && verifiedAngleReader(at);
    if (gunRequest.offset()==0x1B52510 && nativeAngles &&
        muzzleLocation.offset()==0x2CCF70 && verifiedShotContext(at) &&
        verifiedMuzzleOrigin(at) && verifiedMuzzleAim(at)) {
        shot::original=reinterpret_cast<shot::Angles>(gunAngles.address());
        shot::location=reinterpret_cast<shot::Location>(muzzleLocation.address());
        // No partial correction if one of the two sites is unavailable.
        shot::ready=wrap(0x1B52B29,RZGShotOrigin,0x2CCF70) &&
                    wrap(0x1B52F22,RZGShotAngles,0x1C25900);
    }
    if (!shot::ready)
        errors::startup("Skipping player muzzle rotation. Native gun aiming remains active.",
                        callInfo({0x1B52B29,0x1B52F22,0x2CCF70,0x1C25900}));

    // The per-barrel override uses its own Location constructor and
    // replaces both inputs, even when the initial pair was unavailable.
    REL::Relocation<std::uintptr_t> patternSource{REL::ID(81753)},pattern{REL::ID(81924)};
    REL::Relocation<std::uintptr_t> barrelLocation{REL::ID(36277)};
    if (nativeAngles && patternSource.offset()==0x128F5B0 && pattern.offset()==0x129A550 &&
        barrelLocation.offset()==0x2D0620 && verifiedPattern(at)) {
        shot::patternAngles=reinterpret_cast<shot::Angles>(gunAngles.address());
        shot::patternLocation=reinterpret_cast<shot::Location>(barrelLocation.address());
        shot::patternReady=wrap(0x129A71F,RZGPatternAngles,0x1C25900) &&
                           wrap(0x129A766,RZGPatternOrigin,0x2D0620);
    }
    if (!shot::patternReady)
        errors::startup("Skipping per-barrel rotation. Native barrel patterns remain active.",
                        callInfo({0x129A71F,0x129A766,0x128F697,0x129A5C5,0x2D0620,0x1C25900}));

    // The rig-space answer is safe only when both launch paths can
    // transform it back to scene space. Never redirect the shared solver.
    REL::Relocation<std::uintptr_t> sightSolver{REL::ID(107244)},sightUpdate{REL::ID(81798)};
    if (shot::ready && shot::patternReady) {
        shot::sight=reinterpret_cast<shot::Sight>(sightSolver.address());
        if (sightSolver.offset()!=0x1C25DE0 || sightUpdate.offset()!=0x1292990 ||
            !verifiedSight(at) || !wrap(0x1A81AF5,shot::onSight,0x1C25DE0))
            errors::startup("Skipping player sight convergence correction.",
                            callInfo({0x1A81AF5,0x1A81B02,0x1C25DE0,0x1292990}));
    } else {
        errors::startup("Skipping player sight convergence correction because a launch pair is unavailable.",
                        errors::Hook{0x1A81AF5,{}});
    }

    // These optional paths stay native if another plugin changed the
    // original selection, coordinate conversion or camera reads.
    REL::Relocation<std::uintptr_t> toDraw{REL::ID(57651)};
    REL::Relocation<std::uintptr_t> request{REL::ID(105062)},readPitch{REL::ID(102961)};
    constexpr std::uint8_t repeatDraw[]{
        0x80,0xBF,0xA4,0x03,0x00,0x00,0x00,0x74,0x13,0x41,0x8B,0x84,0x24,0x78,
        0x01,0x00,0x00,0xC1,0xE8,0x0C,0xA8,0x01,0x0F,0x84,0x3E,0x0E,0x00,0x00};
    constexpr std::uint8_t repeatSet[]{
        0xC6,0x87,0xA4,0x03,0x00,0x00,0x01,0x49,0x8B,0x45,0x00};
    constexpr std::uint8_t trailProjection[]{
        0xC5,0xF8,0x11,0x4D,0x90,0x41,0x80,0x78,0x48,0x00,0x74,0x12,0x48,0x8D,
        0x55,0x90,0x48,0x8D,0x8D,0x00,0x03,0x00,0x00,0xE8,0xF3,0x1C,0xE5,0xFE,
        0xEB,0x0F};
    constexpr std::uint8_t projectionEntry[]{
        0x48,0x83,0xEC,0x18,0x48,0x8B,0x05,0x3D,0x5E,0x66,0x05,0xC5,0xFA,0x10,
        0x02,0xC5,0xFA,0x10,0x52,0x04,0xC5,0xFA,0x5A,0xC0};
    constexpr std::uint8_t projectionEnd[]{
        0xC5,0xC9,0x14,0xCC,0xC5,0xF8,0x28,0x34,0x24,0x48,0x8B,0xC1,0xC5,0xD1,
        0x14,0xC3,0xC5,0xF9,0x5A,0xD1,0xC5,0xF9,0x5A,0xC8,0xC5,0xE8,0x16,0xC1,
        0xC5,0xF8,0x11,0x01,0x48,0x83,0xC4,0x18,0xC3};
    constexpr std::uint8_t throwOwner[]{
        0x48,0x8B,0xF9,0x33,0xDB,0x8B,0xF3,0x89,0x5C,0x24,0x40,0x48,0x8B,0x49,
        0x38,0x48,0x85,0xC9,0x0F,0x84,0xFF,0x1D,0x00,0x00,0xC6,0x85,0x68,0x05,
        0x00,0x00,0x01,0x44,0x8B,0xF3,0x80,0x79,0x2E,0x4B,0x4C,0x0F,0x44,0xF1};
    constexpr std::uint8_t throwPlayer[]{
        0x4C,0x3B,0x35,0xCD,0xED,0x30,0x04,0x0F,0x85,0x0E,0x0B,0x00,0x00};
    constexpr std::uint8_t throwType[]{
        0x48,0x8B,0x57,0x70,0x48,0x85,0xD2,0x0F,0x84,0x8F,0x01,0x00,0x00,0x48,
        0x8B,0x82,0x48,0x02,0x00,0x00,0x48,0x8B,0x48,0x50,0x83,0x79,0x38,0x0A,
        0x0F,0x85,0x0F,0x01,0x00,0x00};
    constexpr std::uint8_t throwAngles[]{
        0x48,0x8B,0x05,0x02,0xAA,0x68,0x04,0x8B,0x88,0xC8,0x02,0x00,0x00,0x89,
        0x4F,0x2C,0x48,0x8B,0x0D,0xC2,0x07,0x3F,0x04,0xE8,0x0D,0x95,0xF1,0xFF,
        0xC5,0xFA,0x11,0x47,0x24,0xE9,0xD3,0x06,0x00,0x00};
    constexpr std::uint8_t throwPitchEntry[]{
        0xF6,0x81,0x2A,0x11,0x00,0x00,0x08,0x74,0x22,0x48,0x8B,0x81,0x28,0x02,
        0x00,0x00,0x48,0x85,0xC0,0x74,0x16};
    trail::canRefresh=matchesBytes(0x1B0768F,repeatDraw) && matchesBytes(0x1B07D93,repeatSet);
    if (toDraw.offset()==0x95A250 && matchesBytes(0x1B08541,trailProjection) &&
        matchesBytes(0x95A250,projectionEntry) && matchesBytes(0x95A2BA,projectionEnd))
        trail::project=reinterpret_cast<trail::Project>(toDraw.address());
    if (trail::visualTable && !trail::canRefresh)
        errors::startup("Skipping projectile trail refresh. The repeat draw check failed.",
                        callInfo({0x1B0768F,0x1B07D93}));
    if (trail::visualTable && !trail::project)
        errors::startup("Skipping projectile trail projection. The coordinate conversion check failed.",
                        callInfo({0x1B08558,0x95A250}));
    bool throwInstalled=false;
    if (request.offset()==0x1B52510 && readPitch.offset()==0x1A6BF80 &&
        matchesBytes(0x1B52537,throwOwner) && matchesBytes(0x1B52664,throwPlayer) &&
        matchesBytes(0x1B5294C,throwType) && matchesBytes(0x1B52A57,throwAngles) &&
        matchesBytes(0x1A6BF80,throwPitchEntry)) {
        nativeThrowPitch=reinterpret_cast<ThrowPitchFn>(readPitch.address());
        throwInstalled=wrap(0x1B52A6E,RZGThrowPitch,0x1A6BF80);
    }
    if (!throwInstalled)
        errors::startup("Skipping grenade throw pitch correction. Using the game's throw direction.",
                        callInfo({0x1B52A6E,0x1A6BF80}));

    // Use the four stock sweeps only as a set. The last safety check
    // observes the solved endpoint before camera/actor collision dispatch.
    obstruction::original=reinterpret_cast<obstruction::Sweep>(base+0x1E8DC20);
    const auto collision=hooks::installCollision(third.offset()==0x4D05BC8 && verifiedSweeps(at),
        verifiedEndpoint(at),
        [&](auto site) { return wrap(site,obstruction::onSweep,0x1E8DC20); },
        [&](auto site,auto bytes) { return comparison(site,bytes,RZGCheckEndpoint); });
    if (collision==hooks::Collision::native) {
        errors::startup("Camera sweeps unavailable. Skipping rotated collision, the supplemental wall check, far camera distance and camera height.",
                        callInfo({hooks::sweeps[0],hooks::sweeps[1],hooks::sweeps[2],hooks::sweeps[3],0x1E8DC20}));
    } else {
        obstruction::liveState=activeThirdPerson;
        if (collision==hooks::Collision::sweepsOnly)
            errors::startup("Camera endpoint changed. Skipping the supplemental wall check.",callInfo({hooks::endpoint}));
    }
    // Limit manual interactions with live actors. Check the picker and manual activation
    // independently so another mod can own either path without chaining.
    REL::Relocation<std::uintptr_t> range{REL::ID(915607)}, noOrder{REL::ID(944497)};
    REL::Relocation<std::uintptr_t> actorCheck{REL::ID(82623)}, useFocus{REL::ID(102689)};
    constexpr std::uint8_t directActor[]{
        0x41,0x80,0x78,0x2E,0x4B,0x49,0x0F,0x44,0xD0,0x48,0x85,0xD2,0x74,0x1A,0xE8,
        0x15,0x26,0x00,0x00,0x84,0xC0,0x75,0x0D,0x48,0x8B,0x7D,0x80,0x48,0x89,0x7D,
        0x38,0xE9,0x01,0x10,0x00,0x00};
    constexpr std::uint8_t teammate[]{
        0x48,0x8B,0x5D,0xB8,0x48,0x85,0xDB,0x74,0x5F,0x48,0x8B,0xD3,0xE8,0x43,0x0F,
        0x00,0x00,0x0F,0xB6,0xF8,0x4C,0x8D,0x83,0x8C,0x00,0x00,0x00,0x48,0x8B,0xD3,
        0xE8,0x01,0x07,0x00,0x00,0x84,0xC0,0x74,0x2B,0x48,0x3B,0x5D,0x38,0x74,0x25,
        0x40,0x84,0xFF,0x74,0x20};
    constexpr std::uint8_t pickActor[]{
        0x48,0x89,0x5C,0x24,0x20,0x57,0x48,0x83,0xEC,0x60,0x48,0x8B,0xDA,0x40,0xB7,
        0x01,0x48,0x85,0xD2,0x0F,0x84,0x46,0x02,0x00,0x00,0x48,0x83,0xBA,0x28,0x02,
        0x00,0x00,0x00,0x0F,0x84,0x38,0x02,0x00,0x00};
    constexpr std::uint8_t delayedUse[]{
        0x48,0x8D,0x55,0x50,0x48,0x8B,0x0D,0x70,0xCA,0x50,0x04,0xE8,0xDB,0x00,0x00,
        0x00,0x90};
    constexpr std::uint8_t directUse[]{
        0x48,0x8D,0x55,0xA8,0x48,0x8B,0xCE,0xE8,0xBF,0x00,0x00,0x00,0x44,0x0F,0xB6,
        0xF8};
    constexpr std::uint8_t resolvedUse[]{
        0x48,0x89,0x54,0x24,0x10,0x55,0x53,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,
        0x41,0x57};
    constexpr std::uint8_t commandHandle[]{
        0x8B,0x05,0xA2,0xC1,0x79,0x04,0x39,0x81,0x74,0x0D,0x00,0x00};
    constexpr std::uint8_t commandMode[]{
        0x44,0x0F,0xB6,0xA6,0x78,0x0D,0x00,0x00,0x8B,0x5D,0x48};
    constexpr std::uint8_t pickLength[]{
        0xC5,0xFA,0x10,0x8E,0x40,0x0F,0x00,0x00,0xC5,0xF2,0x5F,0x2D,0x6E,0x81,0x4C,
        0x04};
    if (range.offset()==0x5F26F90 && noOrder.offset()==0x61FAE94 &&
        matchesBytes(0x1A5ECEC,commandHandle) && matchesBytes(0x1A3658D,commandMode) &&
        matchesBytes(0x1A5EE12,pickLength)) {
        reach::ordinary=reinterpret_cast<const float*>(range.address());
        reach::noCommand=reinterpret_cast<const std::uint32_t*>(noOrder.address());
        if (actorCheck.offset()==0x12E5910 && matchesBytes(0x12E5910,pickActor)) {
            reach::originalCandidate=reinterpret_cast<reach::Candidate>(actorCheck.address());
            if (!matchesBytes(0x12E32E8,directActor) || !wrap(0x12E32F6,reach::candidate,0x12E5910))
                errors::startup("Skipping NPC targeting distance correction.",callInfo({0x12E32F6}));
            if (!matchesBytes(0x12E49BC,teammate) || !wrap(0x12E49C8,reach::candidate,0x12E5910))
                errors::startup("Skipping teammate targeting distance correction.",callInfo({0x12E49C8}));
        } else {
            errors::startup("Skipping NPC and teammate targeting distance corrections. Actor check unavailable.",
                            callInfo({0x12E5910}));
        }
        if (useFocus.offset()==0x1A368A0 && matchesBytes(0x1A368A0,resolvedUse)) {
            reach::originalUse=reinterpret_cast<reach::Use>(useFocus.address());
            if (!matchesBytes(0x1A367B5,delayedUse) || !wrap(0x1A367C0,reach::use,0x1A368A0))
                errors::startup("Skipping delayed NPC interaction distance correction.",callInfo({0x1A367C0}));
            if (!matchesBytes(0x1A367D5,directUse) || !wrap(0x1A367DC,reach::use,0x1A368A0))
                errors::startup("Skipping direct NPC interaction distance correction.",callInfo({0x1A367DC}));
        } else {
            errors::startup("Skipping direct and delayed NPC interaction distance corrections. Activation check unavailable.",
                            callInfo({0x1A368A0}));
        }
    } else {
        errors::startup("Skipping NPC and teammate targeting and interaction distance corrections. Range or command check failed.",
                        callInfo({0x1A5ECEC,0x1A3658D,0x1A5EE12}));
    }

    // Far view normally loses its extra distance as upward pitch
    // approaches 0.6 rad. Gate just the comparison before the multiplier,
    // upstream of smoothing, camera collision and the visual orbit.
    REL::Relocation<std::uintptr_t> distance{REL::ID(113514)};
    constexpr std::uint8_t farMode[]{
        0x48,0x3B,0x1D,0xFA,0x59,0xFC,0x03,0x74,0x08,0xC5,0x7A,0x10,0x8F,0xE8,0x01,0x00,0x00,
        0x80,0xBF,0x8A,0x02,0x00,0x00,0x00,0x74,0x3D,0xC4,0xC1,0x78,0x28,0xCE,
        0xC4,0x41,0x78,0x2F,0xCD,0x73,0x15,0xC5,0xB2,0x58,0x05,0xBB,0xA7,0x0B,0x04,
        0xC5,0xFA,0x5E,0x15,0xB3,0xA7,0x0B,0x04,0xC4,0xC1,0x6A,0x5F,0xCD,
        0xC5,0xF2,0x59,0x0D,0x86,0xA7,0x0B,0x04,0xC5,0xF2,0x59,0x9F,0x28,0x02,0x00,0x00};
    constexpr std::uint8_t stateOwner[]{0x4D,0x8B,0xF0,0x4C,0x8B,0xEA,0x48,0x8B,0xF9};
    if (obstruction::liveState && (distance.offset()!=0x1E9B560 ||
        !matchesBytes(0x1E9B5BC,stateOwner) || !matchesBytes(0x1E9BA37,farMode) ||
        !comparison(0x1E9BA56,{0xC4,0x41,0x78,0x2F,0xCD},RZGComparePitch)))
        errors::startup("Skipping third-person far camera distance correction.",callInfo({0x1E9BA56}));

    // Both animated camera modes enter the same solver. Match its
    // frame-height call before it reads the requested lens. Leave the
    // solver entry and physics adapters available to other plugins.
    REL::Relocation<std::uintptr_t> solver{REL::ID(113497)},height{REL::ID(113452)};
    REL::Relocation<std::uintptr_t> pitch{REL::ID(101068)},scaleActor{REL::ID(63258)};
    REL::Relocation<std::uintptr_t> extra{REL::ID(926258)},animated{REL::ID(926252)};
    constexpr std::uint8_t solverOwner[]{
        0x4C,0x8B,0xFA,0x4C,0x8B,0xF1,0x45,0x33,0xE4,0x4C,0x89,0x65,0xE0};
    constexpr std::uint8_t heightCall[]{
        0x48,0x8B,0xCF,0xE8,0xE0,0xA9,0xFF,0xFF,0xC4,0xC1,0x7A,0x5C,0x96,0x38,
        0x02,0x00,0x00,0xC5,0x6A,0x58,0x54,0x24,0x48,0xC5,0x7A,0x11,0x54,0x24,
        0x48,0xC4,0xC1,0x7A,0x10,0x86,0x98,0x01,0x00};
    constexpr std::uint8_t heightEntry[]{
        0x48,0x89,0x5C,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57,0x48,0x83,0xEC,
        0x30,0xC5,0xF8,0x29,0x74,0x24,0x20,0x48,0x8B,0xF9};
    constexpr std::uint8_t cameraPair[]{
        0xC4,0xC1,0x7B,0x10,0x85,0x90,0x01,0x00,0x00,0xC4,0xC1,0x7B,0x11,0x85,
        0x9C,0x01,0x00,0x00,0x41,0x8B,0x85,0x98,0x01,0x00,0x00,0x41,0x89,0x85,
        0xA4,0x01,0x00,0x00};
    constexpr std::uint8_t cameraNodes[]{
        0x48,0x8B,0x87,0xF8,0x01,0x00,0x00,0x48,0x85,0xC0,0x0F,0x84,0x49,0x05,
        0x00,0x00,0x4C,0x39,0xA7,0x00,0x02,0x00,0x00,0x0F,0x84,0x3C,0x05,0x00,
        0x00,0x44,0x38,0x25,0x6D,0xA8,0x0B,0x04,0x0F,0x84,0x2F,0x05,0x00,0x00,
        0x4C,0x39,0xA7,0x10,0x02,0x00,0x00,0x0F,0x85,0x22,0x05,0x00,0x00,0xC5,
        0xFB,0x10,0x40,0x70};
    constexpr std::uint8_t requestPitch[]{
        0x49,0x8B,0xCF,0xE8,0x17,0x12,0xAA,0xFF,0xC5,0x78,0x28,0xC8};
    constexpr std::uint8_t pitchEntry[]{
        0x48,0x8B,0x81,0x28,0x02,0x00,0x00,0xC5,0xFA,0x10,0x89,0x80,0x00,0x00,
        0x00,0x48,0x85,0xC0,0x74,0x1F,0x48,0x8B,0x40,0x10,0x48,0x85,0xC0,0x74,
        0x0D,0xC5,0xFA,0x10,0x80,0xF4,0x03,0x00,0x00,0xC5,0xF2,0x58,0xC0,0xC3,
        0xC5,0xF8,0x57,0xC0,0xC5,0xF2,0x58,0xC0,0xC3,0xC5,0xF8,0x28,0xC1,0xC3};
    constexpr std::uint8_t scaleEntry[]{
        0x48,0x89,0x5C,0x24,0x08,0x57,0x48,0x83,0xEC,0x30,0x0F,0xB7,0x81,0xD0,
        0x00,0x00,0x00,0x48,0x8B,0xD9,0x48,0x8B,0xB9,0x98,0x00,0x00};
    constexpr std::uint8_t scaleCall[]{
        0xC5,0xFA,0x11,0xB7,0x60,0x02,0x00,0x00,0x48,0x8B,0xCB,0xE8,0xC9,0xC5,
        0xC9,0xFE};
    constexpr std::uint8_t aimState[]{
        0x88,0x86,0x90,0x02,0x00,0x00,0xC5,0xCA,0x59,0x05,0x7B,0x16,0x09,0x04};
    constexpr std::uint8_t aimZoom[]{
        0x44,0x38,0xBE,0x90,0x02,0x00,0x00,0x0F,0x84,0x2B,0x01,0x00,0x00};
    constexpr std::uint8_t aimBackup[]{
        0x8B,0x86,0x28,0x02,0x00,0x00,0x89,0x86,0x3C,0x02,0x00,0x00,0xC5,0xFA,
        0x10,0x05,0xC2,0xFE,0x0B,0x04,0xC5,0xFA,0x11,0x86,0x24,0x02,0x00,0x00};
    constexpr std::uint8_t zoomBlend[]{
        0xC5,0xFA,0x10,0xB7,0x64,0x02,0x00,0x00,0xC4,0xC1,0x78,0x2F,0xF5};
    constexpr std::uint8_t armHeading[]{
        0xC5,0xFA,0x10,0x9F,0x30,0x02,0x00,0x00,0xC4,0xC1,0x78,0x28,0xD5,0xC4,
        0xC1,0x78,0x28,0xCD,0x48,0x8D,0x4C,0x24,0x40,0xE8,0x79,0x24,0xD3,0x00};
    constexpr std::uint8_t skipCamera[]{
        0x80,0xB9,0xDD,0x02,0x00,0x00,0x00,0x74,0x07,0x32,0xC0};
    constexpr std::uint8_t skipState[]{
        0x48,0x3B,0x86,0xA8,0x01,0x00,0x00,0x0F,0x84,0x0D,0x02,0x00,0x00};
    bool heightInstalled=false;
    if (obstruction::liveState && solver.offset()==0x1E98380 && height.offset()==0x1E92ED0 &&
        pitch.offset()==0x193CC40 && scaleActor.offset()==0xB380B0 &&
        extra.offset()==0x5F56200 && animated.offset()==0x5F561C0 &&
        distance.offset()==0x1E9B560 &&
        matchesBytes(0x1E983E8,solverOwner) && matchesBytes(0x1E984E8,heightCall) &&
        matchesBytes(0x1E92ED0,heightEntry) && matchesBytes(0x1E96840,cameraPair) &&
        matchesBytes(0x1E9B92F,cameraNodes) && matchesBytes(0x1E9BA21,requestPitch) &&
        matchesBytes(0x193CC40,pitchEntry) && matchesBytes(0xB380B0,scaleEntry) &&
        matchesBytes(0x1E9BAD7,scaleCall) && matchesBytes(0x1E95DE7,aimState) &&
        matchesBytes(0x1E95EF9,aimZoom) && matchesBytes(0x1E95FEA,aimBackup) &&
        matchesBytes(0x1E9BBCB,zoomBlend) && matchesBytes(0x1E9BCEB,armHeading) &&
        matchesBytes(0x1E8DC78,skipCamera) && matchesBytes(0x1E8DD25,skipState)) {
        depth::originalHeight=reinterpret_cast<depth::Height>(height.address());
        depth::pitchOf=reinterpret_cast<depth::ActorValue>(pitch.address());
        depth::scaleOf=reinterpret_cast<depth::ActorValue>(scaleActor.address());
        depth::farDistance=reinterpret_cast<const float*>(extra.address());
        depth::animated=reinterpret_cast<const std::uint8_t*>(animated.address());
        heightInstalled=wrap(0x1E984EB,RZGCameraHeight,0x1E92ED0);
    }
    if (obstruction::liveState && !heightInstalled)
        errors::startup("Skipping third-person camera height correction.",
                        callInfo({0x1E984EB,0x1E92ED0,0x1E9BA24,0x193CC40,0x1E9BAE2,0xB380B0}));

    // The vanilla bank is optional. Never install a second director,
    // force projection, or search for a lens after a cinematic cut.
    const bool external=externalDialogueOwner(options.externalDialogueCamera,
        [](const wchar_t* name) { return GetModuleHandleW(name)!=nullptr; },
        [](const char* name) { return SFSE::GetPluginInfo(name)!=nullptr; });
    REL::Relocation<std::uintptr_t> lens{REL::ID(498033)};
    constexpr std::uint8_t composition[]{
        0x48,0x8B,0xD7,0x48,0x8B,0xCE,0xE8,0x26,0x08,0xFF,0xFF,
        0xC5,0xFB,0x10,0x86,0xB0,0x00,0x00,0x00};
    constexpr std::uint8_t projection[]{
        0x48,0x8D,0x96,0x80,0x00,0x00,0x00,0x48,0x8D,0x4C,0x24,0x50,0xE8,0xD2,0x08,0x00,0x00};
    if (!external && lens.offset()==0x4EF0D60 && slot(lens,worldSlot)==base+0x2BE4750 &&
        matchesBytes(0x2BE47CF,composition) && matchesBytes(0x2BE480D,projection) &&
        wrap(0x2BE47D5,conversation::compose,0x2BD5000)) {
        detectCinematicCamera();
    } else {
        conversation::cinematic.store(true);
        if (!external) {
            auto info=slotInfo(lens,0x4EF0D60,worldSlot);
            if (info.module.empty()) info=callInfo({0x2BE47D5});
            errors::startup("Dialogue lens changed. Leaving framing to the existing camera.",std::move(info));
        }
    }

    bool tickInstalled=false;
    if (particleTable && verifiedJetTick(at)) {
        jets::original=reinterpret_cast<jets::ParticleTick>(base+0x264F3E0);
        tickInstalled=wrap(0x2628B54,jets::onTick,0x264F3E0);
    }
    if (particleTable && !tickInstalled)
        errors::startup("Skipping boost pack jet placement during particle updates.",callInfo({0x2628B54,0x264F3E0}));
    // These three synchronous graph readers accept their original live
    // channel. Keep a separate, retained predecessor per axis. Validate
    // the game's registration, channel layout and native fallback first.
    REL::Relocation<std::uintptr_t> xChannel{REL::ID(452371)},yChannel{REL::ID(452365)},
        zChannel{REL::ID(452367)},playerGraph{REL::ID(452463)};
    const auto supported=[&](jets::Sample& previous,jets::Sample& native,
                             auto& table,std::uintptr_t offset,std::uintptr_t reader,
                             std::uintptr_t nameRva,const auto& name,
                             std::uintptr_t registration,const auto& nameCode,
                             std::uintptr_t owner,const auto& ownerCode,const auto& readCode) {
        if (table.offset()!=offset || !matchesBytes(nameRva,name) || !matchesBytes(registration,nameCode) ||
            !matchesBytes(owner,ownerCode) || !matchesBytes(reader,readCode)) return false;
        const auto observed=slot(table,2);
        if (!observed || (observed!=base+reader && !retainDirectPlugin(observed))) return false;
        native=reinterpret_cast<jets::Sample>(base+reader);
        previous=reinterpret_cast<jets::Sample>(observed);
        return true;
    };
    constexpr std::uint8_t actorBase[]{0x4D,0x8D,0x67,0xA0};
    constexpr std::uint8_t xName[]{
        0x48,0x8D,0x15,0xAB,0x24,0x28,0x03,0x48,0x8D,0x4C,0x24,0x60,0xE8,0x79,
        0x0C,0xE9,0x00};
    constexpr std::uint8_t xOwner[]{
        0x48,0x89,0x46,0x10,0x48,0x8D,0x05,0x46,0x0D,0x28,0x03,0x48,0x89,0x06,
        0x49,0x8D,0x47,0xA0,0x48,0x89,0x46,0x18,0x44,0x89,0x6E,0x0C};
    constexpr std::uint8_t xRead[]{
        0x48,0x8B,0x05,0x29,0x54,0x77,0x04,0xC5,0xFA,0x10,0x40,0x58,0xC5,0xFA,
        0x11,0x44,0x24,0x08,0x8B,0x44,0x24,0x08,0x89,0x41,0x0C,0xC3};
    constexpr std::uint8_t yName[]{
        0x48,0x8D,0x15,0xE7,0x23,0x28,0x03,0x48,0x8D,0x4C,0x24,0x68,0xE8,0x9D,
        0x0B,0xE9,0x00};
    constexpr std::uint8_t yOwner[]{
        0x48,0x89,0x46,0x10,0x48,0x8D,0x05,0x92,0x0C,0x28,0x03,0x48,0x89,0x06,
        0x4C,0x89,0x66,0x18,0x44,0x89,0x6E,0x0C};
    constexpr std::uint8_t yRead[]{
        0x48,0x8B,0x05,0x49,0x54,0x77,0x04,0xC5,0xFA,0x10,0x40,0x5C,0xC5,0xFA,
        0x11,0x44,0x24,0x08,0x8B,0x44,0x24,0x08,0x89,0x41,0x0C,0xC3};
    constexpr std::uint8_t zName[]{
        0x48,0x8D,0x15,0x45,0x23,0x28,0x03,0x48,0x8D,0x4C,0x24,0x70,0xE8,0xE3,
        0x0A,0xE9,0x00};
    constexpr std::uint8_t zOwner[]{
        0x48,0x89,0x46,0x10,0x48,0x8D,0x05,0x00,0x0C,0x28,0x03,0x48,0x89,0x06,
        0x49,0x8D,0x47,0xA0,0x48,0x89,0x46,0x18,0x44,0x89,0x6E,0x0C};
    constexpr std::uint8_t zRead[]{
        0x48,0x8B,0x05,0x69,0x54,0x77,0x04,0xC5,0xFA,0x10,0x40,0x60,0xC5,0xFA,
        0x11,0x44,0x24,0x08,0x8B,0x44,0x24,0x08,0x89,0x41,0x0C,0xC3};
    const bool xInstalled=playerGraph.offset()==0x4CBC2E8 && slot(playerGraph,13)==base+0x1A3A4D0 &&
        supported(jets::sampleX,jets::nativeX,xChannel,0x4CBBB88,0x1A6CFB0,0x4CBD2A8,"fControllerMoveXRaw",
                  0x1A3ADF6,xName,0x1A3AE37,xOwner,xRead) &&
        claimSlot(xChannel.address(),2,reinterpret_cast<std::uintptr_t>(jets::sampleX),jets::onSampleX);
    // Preserve the X cue independently, then preflight Y and Z as a pair.
    const bool yzBase=xInstalled && matchesBytes(0x1A3AD76,actorBase);
    const bool yReady=yzBase &&
        supported(jets::sampleY,jets::nativeY,yChannel,0x4CBBBB0,0x1A6CF90,0x4CBD2C0,"fControllerMoveYRaw",
                  0x1A3AED2,yName,0x1A3AF13,yOwner,yRead);
    const bool zReady=yReady &&
        supported(jets::sampleZ,jets::nativeZ,zChannel,0x4CBBBD8,0x1A6CF70,0x4CBD2D8,"fControllerMoveZRaw",
                  0x1A3AF8C,zName,0x1A3AFCD,zOwner,zRead);
    const bool yInstalled=zReady &&
        claimSlot(yChannel.address(),2,reinterpret_cast<std::uintptr_t>(jets::sampleY),jets::onSampleY);
    const bool zInstalled=yInstalled &&
        claimSlot(zChannel.address(),2,reinterpret_cast<std::uintptr_t>(jets::sampleZ),jets::onSampleZ);
    if (!xInstalled) {
        auto info=slotInfo(playerGraph,0x4CBC2E8,13);
        if (info.module.empty()) info=slotInfo(xChannel,0x4CBBB88,2);
        if (info.module.empty()) info=callInfo({0x1A6CFB0});
        errors::startup("Skipping boost pack jet animation corrections for X, Y and Z. X input unavailable.",std::move(info));
    } else if (!yInstalled) {
        // If Y is a supported predecessor and Z failed preflight, only Z
        // can explain the skip. Avoid attributing a failure to Y here.
        const bool zRejected=yReady && !zReady;
        auto info=!yzBase ? callInfo({0x1A3AD76}) :
            zRejected ? slotInfo(zChannel,0x4CBBBD8,2) : slotInfo(yChannel,0x4CBBBB0,2);
        if (yzBase && info.module.empty()) info=callInfo({zRejected ? 0x1A6CF70u : 0x1A6CF90u});
        errors::startup("Skipping boost pack jet animation corrections for Y and Z. X remains active.",std::move(info));
    } else if (!zInstalled) {
        errors::startup("Skipping boost pack jet animation correction for Z. X and Y remain active.",
                        slotInfo(zChannel,0x4CBBBD8,2));
    }
    REL::Relocation<std::uintptr_t> pc{REL::ID(452447)};
    REL::Relocation<std::uintptr_t> saveEvents{REL::ID(82710)};
    REL::Relocation<std::uintptr_t> saves{REL::ID(883588)};
    PWSTR docs{};
    // The position setter is optional. Another mod owning this slot
    // must not disable the independent angle save and load callbacks.
    const bool canPlace=pc.offset()==0x4CBC448 && slot(pc,0x137)==base+0x193B410;
    if (saveEvents.offset()==0x12EDC50 && saves.offset()==0x5E6D6E8 &&
        SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents,KF_FLAG_DEFAULT,nullptr,&docs)) && docs) {
        try {
            // Optional observation at the loader's common exit. Leave the
            // normal save service available if another mod owns this call.
            constexpr std::uint8_t loadCheck0[]{
                0x49,0x8D,0x8D,0xE0,0x0B,0x00,0x00,0xE8,0x95,0x42,0xFF,0xFF,0x49,0x8B,0x9D,
                0xC8,0x0B,0x00,0x00,0x48,0x85,0xDB,0x74,0x47,
            };
            constexpr std::uint8_t loadCheck1[]{
                0x48,0x89,0x5C,0x24,0x08,0x48,0x89,0x6C,0x24,0x10,0x48,0x89,0x74,0x24,0x18,
                0x57,0x48,0x83,0xEC,0x20,0x48,0x8B,0xF9,0x48,0x8B,
            };
            constexpr std::uint8_t loadCheck2[]{
                0x49,0x89,0x45,0x70,0x4C,0x8D,0x85,0xB0,0x00,0x00,0x00,0x48,0x8D,0x57,0x01,
                0x48,0x8B,0xC8,0xFF,0x15,0x42,0xEC,0x1F,0x02,0x45,0x89,0x7D,0x78,
            };
            constexpr std::uint8_t loadCheck3[]{
                0xE8,0xB7,0x8F,0x00,0x00,0x90,0x48,0x85,0xDB,0x74,
            };
            constexpr std::uint8_t loadCheck4[]{
                0x49,0x89,0x46,0x70,0x4C,0x8B,0xC6,0x48,0x8D,0x57,0x01,0x48,0x8B,0xC8,0xFF,
                0x15,0x40,0x5D,0x1F,0x02,0x45,0x89,0x7E,
            };
            const bool verified=
                matchesBytes(0x1841DBF,loadCheck0) &&
                matchesBytes(0x1836060,loadCheck1) &&
                matchesBytes(0x1841D36,loadCheck2) &&
                matchesBytes(0x1841BB4,loadCheck3) &&
                matchesBytes(0x184AC3C,loadCheck4);
            bool (*committed)()=nullptr;
            if (verified) {
                persistence::commit::original=reinterpret_cast<persistence::commit::Cleanup>(base+0x1836060);
                if (wrap(0x1841DC6,persistence::commit::afterName,0x1836060))
                    committed=persistence::commit::observed;
            }
            persistence::start(std::filesystem::path(docs)/L"My Games"/L"Starfield"/L"Saves",committed,canPlace);
            if (saveBridge.capture && !canPlace)
                errors::startup("Skipping saved position correction. Angle restoration remains available.",
                                slotInfo(pc,0x4CBC448,0x137));
            if (saveBridge.capture && !committed)
                errors::startup("Skipping the load completion callback. Using normal save and load events.",
                                callInfo({0x1841DC6,0x1836060}));
        } catch (...) {
            errors::startup("Save integration unavailable. Movement remains active.");
        }
    }
    if (!saveBridge.capture) errors::startup("Save integration unavailable. Movement remains active.");
    CoTaskMemFree(docs);
    // The camera can change while input is locked, including on a direct
    // switch from first person to Photo Mode. No save service is needed.
    if (auto* tasks=SFSE::GetTaskInterface()) {
        tasks->AddPermanentTask([]{
            if (!installed.load()) return;
            if (consoleSwitch.pending.load()) consoleSwitch.poll();
            if (consoleSwitch.result.load()) {
                if (auto* result=consoleSwitch.result.exchange(nullptr)) showMode(result);
            }
            errors::log.flush();
            // Mirror CCC's setting changes between conversations only.
            // No file queries on input, render or menu event callbacks.
            if (cinematicSettings.bound() && !(menuMask.load() & dialogueMenu) &&
                !conversation::active(RE::PlayerCamera::GetSingleton()) &&
                cinematicSettings.poll(Clock::now()))
                conversation::cinematic.store(cinematicSettings.enabled);
            if (published.holding.load()) published.refreshMenu();
            else if (conversation::active(RE::PlayerCamera::GetSingleton()))
                published.menuChanged(menuMask.load());
        });
    } else errors::startup("SFSE task interface missing. Delayed switch errors cannot be written.");
    // Optional small master. Starfield assigns its load index at runtime.
    // Subscribe only on a verified runtime. No changes to equip functions.
    REL::Relocation<std::uintptr_t> equipSource{REL::ID(64135)}, lookup{REL::ID(47401)};
    bool listening=false;
    if (equipSource.offset()==0xB99C40 && lookup.offset()==0x5DE3B0) {
        if (auto* source=RE::TESEquipEvent::GetEventSource()) {
            source->RegisterSink(&switchItem);
            listening=true;
        }
    }
    if (!listening) errors::startup("Radio events unavailable. Use RZGToggle or the hotkey.");
    installed.store(true);
}
}

SFSE_PLUGIN_LOAD(const SFSE::LoadInterface* sfse) {
    PWSTR docs{};
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_Documents,KF_FLAG_DEFAULT,nullptr,&docs)) && docs) {
        try {
            errors::log.path=std::filesystem::path(docs)/L"My Games"/L"Starfield"/L"SFSE"/L"Logs"/
                             L"RealZeroGMovement-errors.log";
        } catch (...) {}
    }
    CoTaskMemFree(docs);
    if (sfse->RuntimeVersion() != SFSE::RUNTIME_SF_1_16_244) {
        errors::stop("Unsupported Starfield version. Expected Steam 1.16.244.0.");
        return false;
    }
    SFSE::Init(sfse, {.log = false, .trampoline = true, .trampolineSize = 512});
    options = readOptions();
    if (!options.enabled) {
        errors::stop("Movement disabled by Enabled=0 in [Flight].");
        return true;
    }
    if (options.invalidKey)
        errors::startup("Invalid ToggleModeVK. Use a number such as 119 for F8. Defaulting to F8.");
    auto* messaging = SFSE::GetMessagingInterface();
    const bool ready=messaging && messaging->RegisterListener(install);
    if (!ready) errors::stop("Could not register the SFSE post-load listener.");
    return ready;
}
