#pragma once

void reachChecks(RE::PlayerCharacter& player,RE::PlayerCamera& cam,RE::NiAVObject& camera) {
    using Mode=RE::CameraState;
    const auto savedPlayer=player;
    const auto savedCam=cam;
    const auto savedWorld=camera.world;
    const auto savedMask=menuMask.exchange(0);
    const bool savedInstalled=installed.exchange(true);
    const auto priorCandidate=reach::originalCandidate;
    const auto priorUse=reach::originalUse;
    const auto priorOrdinary=reach::ordinary;
    const auto priorCommand=reach::noCommand;
    struct Calls {
        unsigned picks{}, uses{};
        void* context{};
        RE::TESObjectREFR* target{};
        RE::PlayerCharacter* activator{};
        void* slot{};
        bool selectable{true}, usable{true};
    };
    static Calls calls;
    calls={};
    reach::originalCandidate=[](void* context,RE::TESObjectREFR* target) {
        ++calls.picks;
        calls.context=context;
        calls.target=target;
        return calls.selectable;
    };
    reach::originalUse=[](RE::PlayerCharacter* actor,void* slot) {
        ++calls.uses;
        calls.activator=actor;
        calls.slot=slot;
        return calls.usable;
    };

    float limit=2.4f;
    const std::uint32_t idle=0xFFFFFFFFu;
    reach::ordinary=&limit;
    reach::noCommand=&idle;
    const auto command=[&](std::uint32_t handle,std::uint8_t scanner) {
        auto* bytes=reinterpret_cast<std::byte*>(&player);
        std::memcpy(bytes+0xD74,&handle,sizeof handle);
        std::memcpy(bytes+0xD78,&scanner,sizeof scanner);
    };
    command(idle,0);
    player.zero=player.playerReference=true;
    player.gravity=0;
    player.location={};
    cam.currentState=true;
    cam.target=player.nativeHandle;
    cam.cameraRoot.ptr=&camera;
    RE::TESObjectREFR npc;
    int context{};
    const auto pick=[&](RE::TESObjectREFR* target,bool expected) {
        const unsigned before=calls.picks;
        check(reach::candidate(&context,target)==expected,"zero-G focus respects ordinary reach and native rejection");
        check(calls.picks==before+1 && calls.context==&context && calls.target==target,
              "forward original focus arguments exactly once");
    };
    const auto use=[&](RE::PlayerCharacter* actor,RE::TESObjectREFR* target,bool forward) {
        struct Slot { RE::TESObjectREFR* ref; std::uint32_t guard; } slot{target,0x76543210u};
        const unsigned before=calls.uses;
        check(reach::use(actor,&slot)==(forward && calls.usable),"manual interaction respects current range and native result");
        check(calls.uses==before+(forward ? 1u : 0u) &&
              (!forward || (calls.activator==actor && calls.slot==&slot)),
              "reject before activation or forward exactly once with the original slot");
        check(slot.ref==target && slot.guard==0x76543210u,"caller retains the resolved reference and adjacent bytes");
    };
    const auto both=[&](bool expected) {
        pick(&npc,expected);
        use(&player,&npc,expected);
    };
    const auto infinity=std::numeric_limits<float>::infinity();
    for (auto mode : {Mode::kFirstPerson,Mode::kThirdPerson}) {
        cam.mode=mode;
        auto view=turnView({},0,0,mode==Mode::kFirstPerson ? pi*.5f : pi);
        view.position={70,-40,18};
        writePose(camera.world,view);
        // Recorded V24 dialogue samples 40, 66 and 91, all with the same
        // companion. The first two fall inside the 15 m teammate range.
        npc.location={1.9073486e-06f,12.355378f,-4.3482666f};
        player.location={-.23748632f,25.913658f,-5.719128f};
        both(false);
        player.location={-.05436343f,16.399868f,-4.3482695f};
        both(false);
        player.location={-.02002851f,13.5051985f,-4.34827f};
        both(true);

        player.location={};
        npc.location={0,0,-limit};
        both(true);
        npc.location={0,0,std::nextafter(limit,infinity)};
        both(false);
        npc.location={1.4f,1.4f,1.4f};
        both(false);
        npc.location={1.3f,1.3f,1.3f};
        both(true);
        // Re-evaluate the live slot even after the HUD accepted the NPC.
        pick(&npc,true);
        player.location={-1,0,0};
        use(&player,&npc,false);
        player.location={};
        pick(&npc,true);
        npc.location={0,0,4};
        use(&player,&npc,false);
        limit=4.5f;
        both(true);
        limit=2.4f;
        both(false);
    }

    command(0x1234u,0); both(true);
    command(idle,1); both(true);
    command(idle,0); both(false);
    npc.dead=true; both(true);
    npc.dead=false;
    npc.actor=false; both(true);
    npc.actor=true;
    player.gravity=.25f; both(true);
    player.gravity=0;
    player.zero=false; both(true);
    player.zero=true;
    cam.target=0x719u; both(true);
    cam.target=player.nativeHandle;
    for (auto mode : {Mode::kDialogue,Mode::kFlight,Mode::kPhotoMode}) {
        cam.mode=mode;
        both(true);
    }
    cam.mode=Mode::kThirdPerson;
    menuMask.store(dialogueMenu); both(true);
    menuMask.store(0);
    installed.store(false); both(true);
    installed.store(true);
    reach::noCommand=nullptr; both(true);
    reach::noCommand=&idle;
    reach::ordinary=nullptr; both(true);
    reach::ordinary=&limit;
    for (float malformed : {0.f,-1.f,infinity,std::numeric_limits<float>::quiet_NaN()}) {
        limit=malformed;
        both(true);
    }
    limit=2.4f;
    npc.location.z=infinity; both(true);
    npc.location.z=5.f;
    RE::PlayerCharacter other;
    use(&other,&npc,true);
    use(&player,nullptr,true);
    const auto before=calls.uses;
    check(reach::use(&player,nullptr) && calls.uses==before+1 && !calls.slot,"empty slot stays native");
    both(false);
    npc.location={.5f,0,0};
    calls.selectable=false;
    pick(&npc,false);
    calls.usable=false;
    use(&player,&npc,true);

    calls={};
    reach::originalCandidate=priorCandidate;
    reach::originalUse=priorUse;
    reach::ordinary=priorOrdinary;
    reach::noCommand=priorCommand;
    camera.world=savedWorld;
    cam=savedCam;
    player=savedPlayer;
    menuMask.store(savedMask);
    installed.store(savedInstalled);
}
