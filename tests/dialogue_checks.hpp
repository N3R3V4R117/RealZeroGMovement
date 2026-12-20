#pragma once

// A shot can cut to either speaker and its child camera can have a
// nontrivial rotation with respect to the parent (cinematic placement).
void* shotWorld(RE::NiAVObject* node,RE::NiUpdateData* data) {
    auto* result=nativeWorld(node,data);
    if (node->parent)
        writePose(node->world,mapPose({},readPose(node->parent->world),readPose(node->local)));
    return result;
}

void dialogueChecks(RE::PlayerCharacter& player,RE::PlayerCamera& cam,
                    RE::NiAVObject& camera,RE::NiAVObject& body,
                    auto& manager,auto& tick,const auto& render) {
    using Mode=RE::CameraState;
    const auto menu=[](std::string_view name,bool open) { menus.ProcessEvent({name,open},nullptr); };
    const auto same=[](const Pose& a,const Pose& b) {
        return a.up.dot(b.up)>.99999f && a.forward.dot(b.forward)>.99999f &&
            a.right.dot(b.right)>.99999f && (a.position-b.position).dot(a.position-b.position)<1.e-7f;
    };
    RE::NiAVObject lens{},foreign{},otherRoot{},otherCamera{};
    lens.parent=&camera;
    foreign.parent=&otherRoot;
    updateWorld=shotWorld;
    const auto shot=[&](const Pose& local,float angle) {
        // Convert regular pose order to the NiCamera child order.
        const Pose child{local.forward,local.up,local.right,local.position};
        writePose(lens.local,child);
        const auto unmodified=lens.local;
        const auto native=mapPose({},readPose(lens.parent->world),local);
        const auto expected=turnView(native,0,0,angle);
        for (int pass=0;pass<3;++pass) {
            const int before=updates;
            check(conversation::compose(&lens,nullptr)==&lens && updates==before+1,
                  "compose forwards once and preserves native result");
            const auto p=readPose(lens.world);
            check(same({p.up,p.right,p.forward,p.position},expected),
                  "retain bank about each shot's own view axis without accumulating roll");
            check(std::memcmp(&lens.local,&unmodified,sizeof unmodified)==0 &&
                  lens.world.rotate.entry[1].w==8 && lens.world.rotate.entry[2].w==9 &&
                  lens.world.scale==unmodified.scale,"native child local, scale and row padding preserved");
        }
    };
    const auto start=[&](Mode mode,const Pose& view) {
        manager[0x1D4]=std::byte{1};
        cam.mode=mode;
        cam.target=player.nativeHandle;
        cam.cameraRoot.ptr=&camera;
        lens.parent=&camera;
        camera.local={};
        camera.local.translate={.37f,-2.7f,1.43f};
        player.gravity=1;
        wanted={};
        tick();
        player.gravity=0;
        tick();
        pilot.flight.view=view;
        tick();
        render(camera);
        check(published.matches(&camera) && same(published.snapshot().view,view),
              "enter conversation from a real flight frame");
    };
    auto npc=turnView({},-.49f,.71f,0);
    npc.position={.3f,1.2f,.29f};
    auto reverse=turnView({},2.93f,-.3f,.09f);
    reverse.position={-1.4f,4.1f,-.27f};
    SkinTest skin(&body), bystander(&otherRoot);
    RE::NiAVObject face{};
    face.name="C_Head";
    face.parent=&body;
    face.world=skin.head;
    const auto previousChild=body.child;
    body.child=&face;
    for (auto mode : {Mode::kFirstPerson,Mode::kThirdPerson}) {
        for (float tilt : {0.f,pi*.5f,-pi*.5f,pi,-2.4f,.34f}) {
            const auto view=turnView(turnView(turnView({},.2f,0,0),0,.42f,0),0,0,tilt);
            start(mode,view);
            const auto original=camera.local;
            shot(npc,0);
            cam.mode=Mode::kDialogue;
            cam.target=0x718;
            // Camera state changes before the event, input, or task.
            auto base=turnView({},-.41f,.29f,-.55f);
            base.position={3,7,-11};
            writePose(camera.local,base);
            render(camera);
            check(same(base,readPose(camera.world)),"leave conversation parent and boom native");
            shot(npc,tilt);
            wanted={{.63f,.52f,-.33f},.14f,.78f};
            const auto raw=tick();
            check(!std::memcmp(&raw,&wanted,sizeof raw) && same(pilot.flight.view,view),
                  "normal dialogue controls and no movement injection");
            const auto speaking=published.snapshot();
            check(published.holding && published.dialogue==&camera && published.visual==&body &&
                  published.body==&body && !published.arms && !published.camera &&
                  !obstruction::path(speaking) && !trail::eligible(speaking) &&
                  speaking.sideJet==SideJet::none,"dialogue turns the player without enabling flight");
            skin.submit(true);
            const Pose drawn=readPose(skin.gotHead);
            auto expected=view;
            expected.position=xyz(skin.head.translate);
            check(same(drawn,expected),"character holds flight rotation around the speaker's animated face");
            const auto feet=xyz(skin.gotFoot.translate)-drawn.position;
            const auto diff=feet-view.world(xyz(skin.foot.translate)-expected.position);
            check(diff.dot(diff)<1.e-7f,"body remains rigid relative to the face through dialogue");
            bystander.submit(false);
            menu("DialogueMenu",true);
            shot(npc,tilt);
            shot(reverse,tilt);
            menu("PauseMenu",true);
            published.frame.time-=std::chrono::minutes(12);
            published.source.time-=std::chrono::minutes(12);
            shot(reverse,tilt);
            menu("PauseMenu",false);
            foreign.local=lens.local;
            conversation::compose(&foreign,nullptr);
            check(!std::memcmp(&foreign.local,&foreign.world,sizeof foreign.local),"unrelated camera ignored");
            menu("ContainerMenu",true);
            menu("InventoryMenu",true);
            menu("MessageBoxMenu",true);
            shot(reverse,tilt);
            skin.submit(true);
            menu("MessageBoxMenu",false);
            menu("ContainerMenu",false);
            shot(npc,tilt);
            skin.submit(true);
            menu("InventoryMenu",false);
            shot(npc,tilt);
            // A later preview in the same dialogue is not a transfer.
            menu("InventoryMenu",true);
            skin.submit(false);
            shot(reverse,0);
            menu("InventoryMenu",false);
            skin.submit(true);
            shot(reverse,tilt);
            menu("DialogueMenu",false);
            // The state can outlive the menu. Do not level on a last cut.
            shot(npc,tilt);
            wanted={};
            cam.mode=mode;
            cam.target=player.nativeHandle;
            camera.local=original;
            manager[0x1D4]=std::byte{};
            tick();
            render(camera);
            check(same(published.snapshot().view,view) && published.camera==&camera &&
                  !published.dialogue && published.holding,"restore full pose before controls unlock");
            shot(npc,0);
            manager[0x1D4]=std::byte{1};
            tick();
            check(!published.holding && same(pilot.flight.view,view),"return to the original flight angles");
        }
    }

    // A first-person cut can reveal a new model after the dialogue
    // begins. Lose both transient objects and recover the same pilot.
    {
        const auto view=turnView({},0,0,pi*.5f);
        start(Mode::kFirstPerson,view);
        auto& controller=player.currentProcess->middleHigh->charController.ptr;
        auto* original=controller;
        int renewed{};
        player.loadedData.data3D.ptr=nullptr;
        controller=nullptr;
        cam.mode=Mode::kDialogue;
        cam.target=0x718;
        tick();
        menu("DialogueMenu",true);
        published.refreshMenu();
        check(published.holding && !published.visual,"dialogue holds through a missing rig");
        shot(npc,pi*.5f);
        RE::NiAVObject replacement{};
        SkinTest visible(&replacement);
        face.parent=&replacement;
        replacement.child=&face;
        player.loadedData.data3D.ptr=&replacement;
        controller=&renewed;
        for (const auto offset : {Vec{},Vec{.4f,-.61f,.1f}}) {
            player.location=offset;
            setXYZ(replacement.world.translate,offset);
            setXYZ(visible.head.translate,offset+Vec{.1f,.33f,1.64f+offset.z});
            face.world=visible.head;
            published.refreshMenu();
            visible.submit(true);
            auto expected=view;
            expected.position=xyz(visible.head.translate);
            check(same(readPose(visible.gotHead),expected),"face tracks the current speaking pose after rig swap");
            menu("InventoryMenu",true);
            visible.submit(false);
            menu("InventoryMenu",false);
            visible.submit(true);
            check(same(readPose(visible.gotHead),expected),"overlay close retains swapped rig and updated face");
            skin.submit(false);
            bystander.submit(false);
            shot(reverse,pi*.5f);
        }
        player.location={};
        face.parent=&body;
        face.world=skin.head;
        player.loadedData.data3D.ptr=&body;
        controller=nullptr;
        menu("DialogueMenu",false);
        cam.mode=Mode::kFirstPerson;
        cam.target=player.nativeHandle;
        tick();
        check(published.holding,"wait for controller while returning to gameplay");
        controller=&renewed;
        tick();
        check(!published.holding && same(pilot.flight.view,view) &&
              pilot.flight.owner.controller==reinterpret_cast<uintptr_t>(controller),
              "same player returns with the new controller and original orientation");
        controller=original;
        tick();
        check(!same(pilot.flight.view,view),"controller change outside dialogue is still a new session");
    }

    // In a staged EVA shot the head and native close-up are in render
    // space, whereas the gameplay pivot and activation are in cell space.
    for (auto mode : {Mode::kFirstPerson,Mode::kThirdPerson}) {
        start(mode,turnView({},0,0,pi));
        const auto local=readPose(camera.local);
        auto transform=turnView({},.6f,.4f,-.8f);
        transform.position={52,-11,80};
        const auto staged=mapPose({},transform,local);
        for (int i=0;i<2;++i) {
            if (i) tick();
            writePose(camera.local,staged);
            render(camera);
            writePose(camera.local,local);
        }
        writePose(body.world,transform);
        SkinTest stagedSkin(&body);
        writePose(stagedSkin.head,mapPose({},transform,readPose(stagedSkin.head)));
        face.world=stagedSkin.head;
        menu("DialogueMenu",true);
        published.refreshMenu();
        stagedSkin.submit(true);
        const auto drawn=readPose(stagedSkin.gotHead);
        const auto diff=drawn.position-xyz(stagedSkin.head.translate);
        check(drawn.up.dot(transform.up)<-.99999f && diff.dot(diff)<1.e-7f,
              "staged reverse shot keeps inverted face at the director target");
        shot(reverse,pi);
        menu("DialogueMenu",false);
        body.world={};
        face.world=skin.head;
        tick();
    }

    // CCC can place a camera before the menu, in either regular
    // perspective, or in the dedicated state with the NPC as target.
    // Compare the entire output to the unmodified native compositor.
    const auto directed=[&](const Pose& local) {
        writePose(lens.local,{local.forward,local.up,local.right,local.position});
        const auto localBefore=lens.local;
        const auto parentBefore=lens.parent->world;
        auto reference=lens;
        shotWorld(&reference,nullptr);
        const int before=updates;
        check(conversation::compose(&lens,nullptr)==&lens && updates==before+1,
              "forward one camera composition without a second projection");
        check(!std::memcmp(&reference.world,&lens.world,sizeof lens.world) &&
              !std::memcmp(&localBefore,&lens.local,sizeof localBefore) &&
              !std::memcmp(&parentBefore,&lens.parent->world,sizeof parentBefore),
              "cinematic placement, roll and parent are exactly the director's");
    };
    for (auto mode : {Mode::kFirstPerson,Mode::kThirdPerson}) {
        for (float tilt : {pi*.5f,-pi*.5f,pi,-.93f}) {
            const auto view=turnView(turnView({},0,.31f,0),0,0,tilt);
            conversation::cinematic.store(true);
            start(mode,view);
            const auto original=camera.local;
            cam.mode=Mode::kDialogue;
            cam.target=0x718;
            auto base=turnView({},.28f,.13f,.05f);
            base.position={-1.39f,13.61f,-2.67f};
            writePose(camera.local,base);
            render(camera);
            check(same(readPose(camera.world),base),"cinematic root unchanged before first menu event");
            directed(npc);
            tick();
            menu("DialogueMenu",true);
            for (auto local : {npc,reverse,turnView({},-.73f,.09f,-.12f)}) {
                local.position=local.position+Vec{.42f,.7f,.04f};
                directed(local);
                skin.submit(true);
                auto expected=view;
                expected.position=xyz(skin.head.translate);
                check(same(readPose(skin.gotHead),expected),"the cinematic player still holds their rotation");
                bystander.submit(false);
            }
            menu("PauseMenu",true);
            directed(reverse);
            menu("PauseMenu",false);
            cam.mode=mode;
            cam.target=player.nativeHandle;
            published.refreshMenu();
            render(camera);
            directed(npc);
            directed(reverse);
            camera.local=original;
            menu("DialogueMenu",false);
            tick();
            check(!published.holding && same(pilot.flight.view,view),"cinematic exit retains the pilot basis");
            conversation::cinematic.store(false);
            menu("DialogueMenu",true);
            shot(reverse,tilt);
            menu("DialogueMenu",false);
            tick();
        }
    }

    // With no dedicated state, vanilla and cinematic menu-driven shots
    // can stay in either normal view or change perspective between cuts.
    for (float pole : {pi*.5f,-pi*.5f}) {
        constexpr float tilt=-1.12f;
        start(Mode::kFirstPerson,turnView(turnView({},0,pole,0),0,0,tilt));
        manager[0x1D4]=std::byte{};
        tick();
        menu("DialogueMenu",true);
        render(camera);
        shot({},tilt);
        cam.mode=Mode::kThirdPerson;
        cam.cameraRoot.ptr=&otherCamera;
        published.refreshMenu();
        shot(npc,0);
        lens.parent=&otherCamera;
        shot(reverse,tilt);
        cam.target=0x412;
        published.refreshMenu();
        shot(reverse,0);
        cam.mode=Mode::kFlight;
        published.refreshMenu();
        shot(npc,0);
        cam.mode=Mode::kPhotoMode;
        published.refreshMenu();
        shot(reverse,0);
        cam.mode=Mode::kDialogue;
        published.refreshMenu();
        shot(reverse,tilt);
        menu("LoadingMenu",true);
        menu("DialogueMenu",false);
        menu("LoadingMenu",false);
        shot(reverse,0);
        check(!published.holding && !published.dialogue,"generation changes cancel conversation pose");
    }

    start(Mode::kThirdPerson,turnView({},0,0,pi));
    cam.mode=Mode::kDialogue;
    tick();
    shot(npc,pi);
    player.gravity=1;
    published.refreshMenu();
    shot(npc,0);
    check(!published.holding,"gravity changes cancel conversation pose");
    tick();
    menu("DialogueMenu",true);
    shot(npc,0);
    menu("DialogueMenu",false);
    check(!published.holding && !published.dialogue,"ordinary gravity conversation unaffected");
    body.child=previousChild;
    updateWorld=nativeWorld;
    camera.local={};
    cam.mode=Mode::kFirstPerson;
    cam.target=player.nativeHandle;
    player.gravity=0;
    wanted={};
}
