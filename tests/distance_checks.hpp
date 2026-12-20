#pragma once

extern "C" float RZGProbeDistance(const void*,const RE::PlayerCharacter*,float,float);

void distanceChecks(RE::PlayerCharacter& player,RE::PlayerCamera& cam,
                    RE::NiAVObject& camera,auto& tick) {
    using Mode=RE::CameraState;
    static int current{},other{};
    const auto prior=obstruction::liveState;
    obstruction::liveState=[](void* object,const Frame& f)->const void* {
        auto* pc=RE::PlayerCharacter::GetSingleton();
        return object==RE::PlayerCamera::GetSingleton() && pc->gravity==0 && pc->zero &&
               pc->nativeHandle==f.playerHandle ? &current : nullptr;
    };
    cam.mode=Mode::kThirdPerson;
    cam.cameraRoot.ptr=&camera;
    cam.target=player.nativeHandle;
    wanted={};
    tick();
    const auto valid=published.snapshot();
    RE::PlayerCharacter npc;
    const auto test=[&](const void* state, const RE::PlayerCharacter* actor,bool keep) {
        // Includes both sides of the pitch ramp, the observed steep
        // close-up, full distance, a temporary zoom and intermediate steps.
        for (float pitch : {-1.32f,-.855f,-.6f,-.39f,-.239f,0.f,.2f,.89f,1.41f}) {
            for (float zoom : {0.f,.23f,.77f,1.f,1.33f}) {
                const float expected=2.2f*zoom*(keep ? 1.f : std::clamp(1.f+pitch/.6f,0.f,1.f));
                check(near(RZGProbeDistance(state,actor,pitch,zoom),expected),
                      "actual far-camera branch preserves manual zoom and native non-player pitch ramp");
            }
        }
    };
    test(&current,&player,true);
    test(&other,&player,false);
    test(&current,&npc,false);
    cam.target=0x71;
    test(&current,&player,false);
    cam.target=player.nativeHandle;
    for (auto mode : {Mode::kFirstPerson,Mode::kDialogue,Mode::kPhotoMode,Mode::kFlight,Mode::kIronSights}) {
        cam.mode=mode;
        test(&current,&player,false);
    }
    cam.mode=Mode::kThirdPerson;
    menus.ProcessEvent({"DialogueMenu",true},nullptr);
    test(&current,&player,false);
    menus.ProcessEvent({"DialogueMenu",false},nullptr);
    tick();
    test(&current,&player,true);
    player.gravity=1;
    test(&current,&player,false);
    player.gravity=0;
    auto stale=valid;
    stale.time-=std::chrono::seconds(3);
    published.publish(stale);
    test(&current,&player,false);
    published.publish(valid);
    test(&current,&player,true);
    obstruction::liveState=prior;
    cam.mode=Mode::kFirstPerson;
    tick();
}
