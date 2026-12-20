#pragma once

void menuPoseChecks(RE::PlayerCharacter& player, RE::PlayerCamera& cam,
                    RE::NiAVObject& camera, RE::NiAVObject& body,
                    auto& manager, auto& tick, const auto& render) {
    using Mode=RE::CameraState;
    const auto menu=[](std::string_view name,bool open) {
        menus.ProcessEvent({name,open},nullptr);
    };
    const auto same=[](const Pose& a,const Pose& b) {
        const auto difference=a.position-b.position;
        return a.up.dot(b.up)>.99999f && a.forward.dot(b.forward)>.99999f &&
            difference.dot(difference)<1.e-7f;
    };
    const auto lock=[&](bool blocked) { manager[0x1D4]=blocked ? std::byte{} : std::byte{1}; };
    const auto start=[&](Mode mode,const Pose& view) {
        player.gravity=1;
        cam.mode=mode;
        cam.target=player.nativeHandle;
        player.loadedData.data3D.ptr=&body;
        camera.local={};
        body.world={};
        camera.local.translate={.27f,-3,1.53f};
        wanted={};
        lock(false);
        tick();
        player.gravity=0;
        tick();
        pilot.flight.view=view;
        render(camera);
        tick();
        render(camera);
        return readPose(camera.world);
    };
    const auto nativeInputOnly=[&] {
        wanted={{.6f,-.8f,.15f},.5f,-.6f};
        const auto result=tick();
        check(std::memcmp(&result,&wanted,sizeof result)==0,"menu and photo controls stay native");
        wanted={};
    };
    RE::NiAVObject other{};
    SkinTest playerSkin(&body), npcSkin(&other);
    home=alt=false;
    foreground=true;
    realTimeDelta=cameraSpeed=nullptr;
    for (const auto mode : {Mode::kFirstPerson,Mode::kThirdPerson}) {
        for (float bank : {pi*.5f,pi,-2.37f}) {
            const auto view=turnView(turnView({},.36f,-.41f,0),0,0,bank);
            const auto before=start(mode,view);
            if (mode==Mode::kThirdPerson) playerSkin.submit(true);
            const auto head=readPose(playerSkin.gotHead);
            menu("PauseMenu",true);
            // No input and no task updates for an arbitrarily long pause.
            published.frame.time-=std::chrono::minutes(45);
            published.source.time-=std::chrono::minutes(45);
            render(camera);
            check(same(before,readPose(camera.world)),"long pause keeps the exact displayed camera");
            nativeInputOnly();
            if (mode==Mode::kThirdPerson) {
                playerSkin.submit(true);
                check(same(head,readPose(playerSkin.gotHead)),"paused model does not drift");
            }
            npcSkin.submit(false);
            lock(true);
            menu("PauseMenu",false);
            render(camera);
            check(same(before,readPose(camera.world)),"resume draw before first input keeps pitch, yaw, bank and boom");
            for(int i=0;i<4;i++) {
                nativeInputOnly();
                render(camera);
                check(same(before,readPose(camera.world)),"view stays held through blocked input");
            }
            lock(false);
            tick();
            render(camera);
            check(!published.holding && same(before,readPose(camera.world)),"no shift when control returns");

            menu("PauseMenu",true);
            menu("PhotoModeMenu",true);
            menu("PauseMenu",false);
            cam.mode=Mode::kPhotoMode;
            cam.target=0;
            const auto local=camera.local;
            for (int i=0;i<17;i++) {
                auto freely=turnView({},.53f*i,-.11f*i,.3f*i);
                freely.position={1.3f*i,-6.f+.5f*i,1.2f};
                writePose(camera.local,freely);
                if (i==3) menu("PhotoModeMenu",false);
                if (i==7) menu("PhotoModeMenu",true);
                nativeInputOnly();
                published.refreshMenu();
                render(camera);
                check(same(freely,readPose(camera.world)) && !published.matches(&camera),
                      "photo camera can orbit and roll, including with its UI hidden");
                const auto f=published.snapshot();
                check(!obstruction::path(f) && f.third && f.body==&body && jets::current(f,&body),
                      "only the photo subject and attached effects are rotated");
                playerSkin.submit(true);
                npcSkin.submit(false);
                const auto shown=readPose(playerSkin.gotHead);
                check(shown.up.dot(view.up)>.99999f && shown.forward.dot(view.forward)>.99999f,
                      "photo subject retains the pilot basis from either POV");
                if (mode==Mode::kThirdPerson)
                    check(same(head,shown),"free camera motion never moves the frozen character");
            }
            menu("PhotoModeMenu",false);
            render(camera);
            check(same(readPose(camera.local),readPose(camera.world)),"delayed camera exit remains free");
            cam.mode=Mode::kTween;
            nativeInputOnly();
            playerSkin.submit(true);
            check(!published.matches(&camera) && readPose(playerSkin.gotHead).up.dot(view.up)>.99999f,
                  "transition keeps the rotated subject while the game owns the camera");
            cam.mode=mode;
            cam.target=player.nativeHandle;
            camera.local=local;
            lock(true);
            published.refreshMenu();
            render(camera);
            check(same(before,readPose(camera.world)),"camera exits Photo Mode before controls unlock");
            lock(false);
            tick();
            render(camera);
            check(same(before,readPose(camera.world)),"Photo Mode leaves gameplay rotation intact");
        }
    }

    // Container transfer can draw immediately, or lock input before any
    // menu event. HUD quick loot can skip the open and close events.
    for (const auto mode : {Mode::kThirdPerson,Mode::kFirstPerson,Mode::kIronSights}) {
        for (const float roll : {pi/2,pi,-2.37f}) {
            const auto view=turnView(turnView({},.5f,-.73f,0),0,0,roll);
            const auto before=start(mode,view);
            if (mode==Mode::kThirdPerson) playerSkin.submit(true);
            const auto head=readPose(playerSkin.gotHead);
            const auto kept=[&](const char* description) {
                render(camera);
                const auto f=published.snapshot();
                check(same(before,readPose(camera.world)) && f.held && !f.preview &&
                      f.sideJet==SideJet::none && !published.strafing.load(),description);
                if (mode==Mode::kThirdPerson) {
                    playerSkin.submit(true);
                    check(same(head,readPose(playerSkin.gotHead)),"storage preserves the player skeleton");
                } else check(f.arms && published.matches(f.arms),"storage retains the first-person arm rig");
                npcSkin.submit(false);
            };
            const auto resume=[&] {
                lock(false);
                tick();
                render(camera);
                check(!published.holding && same(view,pilot.flight.view) && same(before,readPose(camera.world)),
                      "first playable frame agrees with the held orientation");
            };
            for (const auto name : {"ContainerMenu","BarterMenu","PickpocketMenu","BookMenu",
                                    "DataSlateMenu","TerminalMenu","GenesisTerminalMenu","SecurityMenu",
                                    "LockpickingMenu","MessageBoxMenu","TextInputMenu","MissionBoard",
                                    "ResearchMenu","WeaponsCraftingMenu","ArmorCraftingMenu","ShipRefuelMenu",
                                    "DrugsCraftingMenu","IndustrialCraftingMenu","FoodCraftingMenu",
                                    "FavoritesMenu","SleepWaitMenu"}) {
                menu(name,true);
                kept("immediate interaction draw keeps yaw, pitch, roll and camera distance");
                published.frame.time-=std::chrono::minutes(8);
                kept("a long modal pause survives without a single input or task tick");
                nativeInputOnly();
                kept("interacting never remaps menu controls");
                menu(name,false);
                kept("immediate close draw before input is still banked");
                resume();
            }
            lock(true);
            nativeInputOnly();
            kept("HUD-only activation keeps the last draw");
            published.returningUntil=Clock::now()-std::chrono::seconds(1);
            nativeInputOnly();
            kept("active input lock outlasts the final handoff timeout");
            resume();

            lock(true);
            nativeInputOnly();
            kept("input lock before the opening event");
            menu("ContainerMenu",true);
            menu("InventoryMenu",true);
            menu("MessageBoxMenu",true);
            kept("nested inventory and transfer confirmation");
            menu("MessageBoxMenu",false);
            menu("PauseMenu",true);
            kept("pause over a transfer");
            menu("PauseMenu",false);
            menu("ContainerMenu",false);
            kept("storage can close before its inventory pane");
            menu("InventoryMenu",false);
            nativeInputOnly();
            kept("no upright gap while controls are still locked");
            resume();

            menu("InventoryMenu",true);
            render(camera);
            check(same(before,readPose(camera.world)) && !published.visual,
                  "standalone inventory holds only the lens and leaves the preview alone");
            menu("ContainerMenu",true);
            kept("inventory can open before the transfer event");
            menu("InventoryMenu",false);
            kept("inventory can close before the container");
            menu("ContainerMenu",false);
            resume();
        }
    }

    // A real interaction can briefly replace a controller. Keep player
    // rotations local to this one handle, cell and nearby position.
    {
        const auto view=turnView({},0,0,-1.77f);
        const auto before=start(Mode::kThirdPerson,view);
        int replacementController{};
        auto& current=player.currentProcess->middleHigh->charController.ptr;
        auto* old=current;
        menu("ContainerMenu",true);
        current=nullptr;
        nativeInputOnly();
        render(camera);
        check(same(before,readPose(camera.world)),"controller gap during storage");
        current=&replacementController;
        menu("ContainerMenu",false);
        tick();
        render(camera);
        check(same(before,readPose(camera.world)) && !published.holding,
              "same-player controller replacement keeps its activation view");
        current=old;
        tick();
        start(Mode::kThirdPerson,view);
        menu("ContainerMenu",true);
        cam.target=0x718;
        published.refreshMenu();
        render(camera);
        check(!published.matches(&camera) && same(readPose(camera.local),readPose(camera.world)),
              "a storage menu never banks a foreign camera");
        cam.target=player.nativeHandle;
        menu("ContainerMenu",false);
        tick();
        menu("ContainerMenu",true);
        menu("LoadingMenu",true);
        menu("ContainerMenu",false);
        menu("LoadingMenu",false);
        render(camera);
        check(!published.holding && !published.visual && same(readPose(camera.local),readPose(camera.world)),
              "an activation that loads a new area drops the old view");
        tick();
        check(pilot.flight.view.up.z>.99999f,"new area starts from its own angle");
        start(Mode::kThirdPerson,view);
        menu("ContainerMenu",true);
        player.gravity=1;
        published.refreshMenu();
        menu("ContainerMenu",false);
        check(!published.holding && !published.visual,"gravity cancels storage pose");
        tick();
        menu("ContainerMenu",true);
        nativeInputOnly();
        check(!published.holding && !published.visual,"ordinary gravity activation is untouched");
        menu("ContainerMenu",false);
        player.gravity=0;
        tick();
    }

    const auto inverted=turnView({},0,0,pi);
    start(Mode::kFirstPerson,inverted);
    // Camera state may precede the menu event. The body may stream in later.
    player.loadedData.data3D.ptr=nullptr;
    cam.mode=Mode::kPhotoMode;
    nativeInputOnly();
    check(!published.visual.load(),"missing body cannot select a different actor");
    RE::NiAVObject replacement{};
    SkinTest newSkin(&replacement);
    player.loadedData.data3D.ptr=&replacement;
    published.refreshMenu();
    newSkin.submit(true);
    playerSkin.submit(false);
    check(near(readPose(newSkin.gotHead).up.z,-1),"newly loaded third-person body is inverted");
    cam.mode=Mode::kFirstPerson;
    player.loadedData.data3D.ptr=&body;
    tick();

    // Even a first-person EVA photo may render the entire character in
    // a rotated space far from the physics character's local position.
    for (auto mode : {Mode::kFirstPerson,Mode::kThirdPerson}) {
        start(mode,inverted);
        const auto local=readPose(camera.local);
        auto transform=turnView({},.6f,.4f,-.8f);
        transform.position={52,-11,80};
        const auto staged=mapPose({},transform,local);
        writePose(camera.local,staged);
        render(camera);
        writePose(camera.local,local);
        tick();
        writePose(camera.local,staged);
        render(camera);
        writePose(camera.local,local);
        writePose(body.world,transform);
        SkinTest stagedSkin(&body);
        writePose(stagedSkin.head,mapPose({},transform,readPose(stagedSkin.head)));
        menu("PhotoModeMenu",true);
        published.refreshMenu();
        stagedSkin.submit(true);
        const auto photoHead=readPose(stagedSkin.gotHead);
        const auto sceneHead=transform.local(photoHead.position-transform.position);
        check(photoHead.up.dot(transform.up)<-.99999f && near(sceneHead.z,.2523f) &&
              near(sceneHead.y,.25f),"EVA photo transforms around the displayed pivot");
        menu("PhotoModeMenu",false);
        body.world={};
        tick();
    }

    const auto before=start(Mode::kThirdPerson,inverted);
    lock(true);
    nativeInputOnly();
    menu("PauseMenu",true);
    menu("InventoryMenu",true);
    playerSkin.submit(false);
    menu("InventoryMenu",false);
    cam.mode=Mode::kTween;
    menu("PauseMenu",false);
    playerSkin.submit(true);
    check(!published.matches(&camera),"do not turn a transition camera on the immediate close draw");
    cam.mode=Mode::kThirdPerson;
    published.refreshMenu();
    render(camera);
    check(same(before,readPose(camera.world)),"input lock before pause and nested menu preserve pose");
    lock(false);
    tick();
    menu("PauseMenu",true);
    menu("LoadingMenu",true);
    menu("PauseMenu",false);
    menu("LoadingMenu",false);
    render(camera);
    check(!published.holding && same(readPose(camera.local),readPose(camera.world)),"loading discards held frame");
    tick();
    check(pilot.flight.view.up.z>.99999f,"old pause cannot override a different save");

    start(Mode::kThirdPerson,inverted);
    menu("PhotoModeMenu",true);
    int differentCell{};
    auto* oldCell=player.parentCell;
    player.parentCell=&differentCell;
    published.refreshMenu();
    check(!published.holding && !published.visual.load(),"reject a different player session");
    menu("PhotoModeMenu",false);
    player.parentCell=oldCell;

    start(Mode::kThirdPerson,inverted);
    menu("PauseMenu",true);
    player.gravity=1;
    published.refreshMenu();
    menu("PauseMenu",false);
    check(!published.holding && !published.visual.load(),"returning gravity retires the held pose");
    tick();
    menu("PhotoModeMenu",true);
    nativeInputOnly();
    check(!published.visual.load() && !published.holding,"ordinary gravity photo remains native");
    menu("PhotoModeMenu",false);
    camera.local={};
    cam.mode=Mode::kFirstPerson;
    player.gravity=0;
    wanted={};
}
