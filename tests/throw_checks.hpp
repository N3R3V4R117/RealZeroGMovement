#pragma once
extern "C" float RZGProbeThrow(RE::PlayerCharacter*,void*);

void throwChecks(RE::PlayerCharacter& pc,RE::PlayerCamera& cam,auto& tick) {
    using Mode=RE::CameraState;
    static unsigned calls{};
    const auto prior=nativeThrowPitch;
    nativeThrowPitch=[](RE::PlayerCharacter*) { ++calls; return .15f; };
    const auto copy=[](auto& bytes,int at,auto value) {
        std::memcpy(bytes.data()+at,&value,sizeof value);
    };
    std::array<std::byte,0xF8> request{};
    request.fill(std::byte{0xAA});
    copy(request,0x38,static_cast<RE::TESObjectREFR*>(&pc));
    copy(request,0x2C,.27f);
    const auto baseline=request;
    const auto forward=[](float x,float z) {
        return Vec{std::sin(z)*std::cos(x),std::cos(z)*std::cos(x),-std::sin(x)};
    };
    const auto invoke=[&](RE::PlayerCharacter* actor) {
        const auto before=calls;
        const float value=RZGProbeThrow(actor,request.data());
        check(calls==before+1,"native throw view sampled once");
        return value;
    };
    pc.gravity=0;
    wanted={};
    tick();
    for (const auto mode : {Mode::kThirdPerson,Mode::kFirstPerson,Mode::kIronSights}) {
        cam.mode=mode;
        for (const float bank : {0.f,-pi/2,pi/2,pi}) {
            for (const float angle : {0.f,-pi/2,pi/2,-1.51f,1.53f,.74f,2.3f,pi}) {
                const auto attitude=turnView(turnView({},-.83f,0,bank),0,angle,0);
                pilot.flight.view=attitude;
                tick();
                const auto pitch=invoke(&pc);
                const auto yaw=loadAt<float>(request.data(),0x2C);
                const auto delta=forward(pitch,yaw)-attitude.forward;
                check(delta.dot(delta)<1.e-8f,"throw follows visible direction through roll and both poles");
                if (std::hypot(attitude.forward.x,attitude.forward.y)<1.e-6f)
                    check(yaw==.27f,"vertical view preserves the original heading");
                copy(request,0x2C,.27f);
                check(request==baseline,"throw origin and every unrelated field retained");
            }
        }
    }
    const auto untouched=[&](RE::PlayerCharacter* actor) {
        auto initial=request;
        check(invoke(actor)==.15f && request==initial,"excluded view or actor keeps original throw");
    };
    RE::PlayerCharacter other{};
    untouched(&other);
    copy(request,0x38,static_cast<RE::TESObjectREFR*>(&other));
    untouched(&pc);
    request=baseline;
    ++cam.target; untouched(&pc); --cam.target;
    pc.gravity=1; untouched(&pc); pc.gravity=0;
    pc.zero=false; untouched(&pc); pc.zero=true;
    installed=false; untouched(&pc); installed=true;
    menuMask=pauseMenu; untouched(&pc); menuMask=0;
    cam.mode=Mode::kDialogue; untouched(&pc); cam.mode=Mode::kIronSights;
    const auto throwFrame=published.snapshot();
    for (int i=0;i<7;++i) {
        auto f=throwFrame;
        switch(i) {
            case 0: ++f.generation; break;
            case 1: ++f.owner.controller; break;
            case 2: f.preview=true; break;
            case 3: f.orbitView=Pose{}; break;
            case 4: f.time-=std::chrono::seconds(1); break;
            case 5: f.dialogueRoot=f.camera; break;
            case 6: ++f.owner.cell; break;
        }
        published.publish(f);
        untouched(&pc);
    }
    nativeThrowPitch=prior;
    pc.gravity=1;
    cam.mode=Mode::kThirdPerson;
    tick();
}
