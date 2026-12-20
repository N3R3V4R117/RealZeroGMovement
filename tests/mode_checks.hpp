#pragma once

namespace mode_test {
void run(RE::PlayerCharacter& pc,RE::PlayerCamera& cam,RE::NiAVObject& camera,
         auto& manager,auto& tick,auto& render) {
    using Mode=RE::CameraState;
    const auto previous=options;
    const auto previousDt=realTimeDelta;
    const float dt=1.f/60;
    realTimeDelta=&dt;
    home=alt=false;
    foreground=true;
    testYaw=0;
    cam.target=pc.nativeHandle;
    const auto same=[](const Pose& a,const Pose& b) {
        const auto d=a.position-b.position;
        return a.right.dot(b.right)>.99999f && a.forward.dot(b.forward)>.99999f &&
            a.up.dot(b.up)>.99999f && d.dot(d)<1.e-7f;
    };
    const auto start=[&](Mode mode,float pitch,float roll) {
        pressedKey=0;
        wanted={};
        pc.gravity=0;
        ++resets;
        cam.mode=mode;
        camera.local={};
        camera.local.translate={.27f,-3,1.53f};
        tick();
        // Arrange an already rolled free-flight session for the lock tests.
        check(pilot.flight.mode.normalMode,"fresh entry has normal controls");
        pilot.flight.switchMode();
        pilot.flight.view=turnView(turnView(turnView({},.6f,0,0),0,pitch,0),0,0,roll);
        tick();
        render(camera);
        tick();
        render(camera);
        check(!pilot.flight.mode.normalMode,"free rotation available after activation");
        return readPose(camera.world);
    };
    check(options.toggleKey==119,"existing INI defaults");
    const auto item=[&](bool equipped,std::uint32_t id=switchID,RE::PlayerCharacter* actor=nullptr) {
        const RE::TESEquipEvent e{{actor ? actor : &pc},id,equipped};
        check(switchItem.ProcessEvent(e,nullptr)==RE::BSEventNotifyControl::kContinue,
              "never consume an equipment event");
    };
    // Exercise both ways into free rotation, starting at a native pitch.
    for (auto mode : {Mode::kFirstPerson,Mode::kIronSights,Mode::kThirdPerson})
    for (float pitch : {-.93f,0.f,1.21f})
    for (auto menu : {"FavoritesMenu","InventoryMenu",""}) {
        ++resets;
        cam.mode=mode;
        pc.gravity=0;
        camera.local={};
        const auto original=turnView(turnView({},.46f,0,0),0,pitch,0);
        writePose(camera.local,original);
        camera.local.translate={.27f,-3,1.53f};
        options.toggleKey=*menu ? 0 : 119;
        pressedKey=0;
        wanted={{1,0,0},0,0};
        const auto lateral=tick().move;
        check(pilot.flight.mode.normalMode && same(original,pilot.flight.view) &&
              near(pilot.flight.mode.normalPitch,pitch) && near(lateral.dot(original.right),1),
              "entry uses the existing pitch and strafes");
        wanted={{0,0,1},0,0};
        check(near(tick().move.z,1),"normal ascent stays vertical when entry was pitched");
        wanted={{},.65f,0};
        tick();
        check(near(pilot.flight.view.right.z,0) && near(pilot.flight.view.forward.z,std::sin(pitch)),
              "normal heading change keeps a level horizon");
        wanted={};
        const auto before=pilot.flight.view;
        render(camera);
        if (*menu) {
            menus.ProcessEvent({menu,true},nullptr);
            tick();
            item(true); item(false);
            tick();
            check(pilot.flight.mode.normalMode,"radio waits for gameplay");
            menus.ProcessEvent({menu,false},nullptr);
        } else pressedKey=119;
        tick(); tick();
        check(!pilot.flight.mode.normalMode && same(before,pilot.flight.view),
              "first radio or F8 enables free rotation at the same angle");
        pressedKey=0;
        wanted={{1,0,0},0,0};
        const auto move=tick().move;
        const auto rolled=pilot.flight.view;
        check(near(move.dot(move),0) && !same(before,rolled),"free sideways input rolls");
        if (*menu) { item(true); item(false); }
        else pressedKey=119;
        check(near(tick().move.dot(rolled.right),1) && pilot.flight.mode.normalMode &&
              same(rolled,pilot.flight.view),"second activation locks this angle and strafes");
        pressedKey=0;
        options=previous;
        wanted={};
    }
    RE::PlayerCharacter other;
    other.playerReference=false;
    for (auto mode : {Mode::kFirstPerson,Mode::kIronSights,Mode::kThirdPerson})
    for (auto menu : {"FavoritesMenu","InventoryMenu"})
    for (float roll : {0.f,pi*.5f,pi}) {
        options.toggleKey=0;
        start(mode,.74f,roll);
        auto begin=pilot.flight.view;
        menus.ProcessEvent({menu,true},nullptr);
        tick();
        item(true,switchID,&other);
        item(true,0xFE107800);  // identical local ID in a different small master
        item(true,0x10000800);
        item(true,0x01234567); // normal weapon
        item(false);
        check(!switchItem.pending.load(),"other weapons, releases and NPC equipment ignored");
        item(true);
        item(true);
        item(false);
        tick();
        check(switchItem.pending.load() && !pilot.flight.mode.normalMode,"retain one press through menu");
        menus.ProcessEvent({menu,false},nullptr);
        tick();
        tick();
        check(pilot.flight.mode.normalMode && same(begin,pilot.flight.view) && !switchItem.pending.load(),
              "auto-release can arrive before resuming the same tilted view");
        wanted={{1,0,0},0,0};
        check(near(tick().move.dot(begin.right),1),"radio selects strafe without keyboard");
        wanted={{},.2f,.3f};
        tick();
        const auto aimed=pilot.flight.view;
        wanted={};
        item(true);
        tick();
        item(true);
        tick();
        item(false);
        check(!pilot.flight.mode.normalMode && same(aimed,pilot.flight.view),"one toggle until auto-release");
        item(true); item(false); item(true); item(false); tick();
        check(!pilot.flight.mode.normalMode,"two complete taps before next frame cancel");
        options=previous;
        pressedKey=119;
        item(true); item(false); tick();
        check(pilot.flight.mode.normalMode,"keyboard plus radio in one tick switch once");
        pressedKey=0;
        tick();
        pressedKey=119;
        tick();
        check(!pilot.flight.mode.normalMode,"existing key still unlocks a radio lock");
        pressedKey=0;
        tick();
        item(true); item(false);
        ++resets;
        tick(); tick();
        check(pilot.flight.mode.normalMode && !switchItem.pending.load(),"no queued item across load");
        pc.gravity=1;
        item(true); item(false);
        check(!switchItem.pending.load(),"no switch under gravity");
        tick();
        pc.gravity=0;
        tick(); tick();
        check(pilot.flight.mode.normalMode,"no later switch after returning to flight");
    }
    start(Mode::kThirdPerson,.45f,pi);
    item(true); item(false);
    int replacementCell{};
    auto* initialCell=pc.parentCell;
    pc.parentCell=&replacementCell;
    tick(); tick();
    check(pilot.flight.mode.normalMode && !switchItem.pending.load(),"switch cannot transfer to a new cell");
    pc.parentCell=initialCell;
    start(Mode::kThirdPerson,.2f,pi);
    menus.ProcessEvent({"LoadingMenu",true},nullptr);
    item(true); item(false);
    menus.ProcessEvent({"LoadingMenu",false},nullptr);
    tick(); tick();
    check(pilot.flight.mode.normalMode && !switchItem.pending.load(),"equipment restored by loading ignored");

    for (auto mode : {Mode::kFirstPerson,Mode::kIronSights,Mode::kThirdPerson})
    for (float pitch : {-pi*.5f,-.46f,0.f,pi*.5f})
    for (float roll : {-pi*.5f,.71f,pi}) {
        const auto before=start(mode,pitch,roll);
        const auto origin=pilot.flight.view;
        tick();
        tick();
        pressedKey=119;
        wanted={{.65f,0,0},.7f,-.45f};
        const auto motion=tick().move;
        render(camera);
        check(pilot.flight.mode.normalMode &&
              same(before,readPose(camera.world)) && same(origin,pilot.flight.view) &&
              near(motion.dot(origin.right),.65f),"exact locked camera, view and immediate strafe");
        wanted={};
        tick();
        check(pilot.flight.mode.normalMode,"one edge per key hold");
        pressedKey=0;
        wanted={{-1,0,0},0,0};
        check(near(tick().move.dot(origin.right),-1) && same(origin,pilot.flight.view),"locked strafe");
        wanted={{},.3f,.5f};
        tick();
        render(camera);
        const auto angled=readPose(camera.world);
        const auto basis=pilot.flight.view;
        pressedKey=119;
        tick();
        render(camera);
        check(!pilot.flight.mode.normalMode && same(angled,readPose(camera.world)) &&
              same(basis,pilot.flight.view),"return to roll at the latest angle");
        pressedKey=0;
        wanted={{1,0,0},0,0};
        const auto move=tick().move;
        check(near(move.dot(move),0) && !same(basis,pilot.flight.view),"free roll is back");
    }
    start(Mode::kThirdPerson,0,pi);
    options.toggleKey=0;
    pressedKey=119;
    tick();
    options.toggleKey=120;
    tick();
    check(!pilot.flight.mode.normalMode,"disabled or rebound F8 ignored");
    pressedKey=120;
    tick();
    check(pilot.flight.mode.normalMode,"custom key toggles");
    pressedKey=0;
    tick();
    menus.ProcessEvent({"ContainerMenu",true},nullptr);
    pressedKey=120;
    tick();
    menus.ProcessEvent({"ContainerMenu",false},nullptr);
    tick();
    tick();
    check(pilot.flight.mode.normalMode,"no input leak from storage");
    pressedKey=0;
    tick();
    manager[0xB2]=std::byte{1};
    pressedKey=120;
    tick();
    manager[0xB2]=std::byte{};
    tick();
    check(pilot.flight.mode.normalMode,"free look blocks switch");
    pressedKey=0;
    tick();
    home=true;
    const auto saved=pilot.flight.view;
    tick();
    check(pilot.flight.mode.normalMode && same(saved,pilot.flight.view),"locked horizon survives level key");
    home=false;
    foreground=false;
    pressedKey=120;
    tick();
    foreground=true;
    tick();
    check(pilot.flight.mode.normalMode,"held key on refocus cannot switch modes");
    pressedKey=0;
    pc.gravity=1;
    tick();
    pressedKey=120;
    tick();
    pc.gravity=0;
    tick();
    check(pilot.flight.mode.normalMode,"gravity restores normal controls, held key on re-entry ignored");
    pressedKey=0;
    realTimeDelta=previousDt;
    options=previous;
    ++resets;
}
}
