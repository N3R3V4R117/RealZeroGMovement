#pragma once

extern "C" float RZGProbeHeight(RE::TESObjectREFR*,void*);

void depthChecks(RE::PlayerCharacter& pc,RE::PlayerCamera& cam,RE::NiAVObject& camera,auto& tick) {
    using Mode=RE::CameraState;
    using namespace depth;
    const auto savedLook=obstruction::liveState;
    const auto startLocation=pc.location;
    static std::array<std::byte,0x300> state{};
    state.fill(std::byte{});
    const auto put=[](auto& object,size_t at,auto value) {
        std::memcpy(reinterpret_cast<std::byte*>(&object)+at,&value,sizeof value);
    };
    static float pitch{},scale{};
    static unsigned calls{};
    static RE::TESObjectREFR* last{};
    float distance=2.2f;
    std::uint8_t animation=1;
    depth::animated=&animation;
    farDistance=&distance;
    pitchOf=[](RE::PlayerCharacter*) {return pitch;};
    scaleOf=[](RE::PlayerCharacter*) {return scale;};
    originalHeight=[](RE::TESObjectREFR* actor){++calls;last=actor;return 1.63f;};
    obstruction::liveState=[](void* object,const Frame& f)->const void* {
        const auto player=RE::PlayerCharacter::GetSingleton();
        return object==RE::PlayerCamera::GetSingleton() && player->gravity==0 && player->zero &&
               player->nativeHandle==f.playerHandle ? state.data() : nullptr;
    };
    cam.mode=Mode::kThirdPerson;
    cam.cameraRoot.ptr=&camera;
    cam.target=pc.nativeHandle;
    pc.location={-2.4f,14.7f,-4.f};
    wanted={};
    tick();
    const auto pivot=pc.location+Vec{0,0,options.flight.bodyPivot};
    put(state,0x1F8,&camera);
    put(state,0x200,&camera);
    const auto run=[](RE::TESObjectREFR* actor,void* storage){
        const auto before=calls;
        const auto h=RZGProbeHeight(actor,storage);
        check(h==1.63f && calls==before+1 && last==actor,"height call receives original actor exactly once");
    };
    const auto simulate=[&](Vec p){
        put(state,0x190,Pair{p,p});
        auto copy=state;
        run(&pc,state.data());
        const auto pair=loadAt<Pair>(state.data(),0x190);
        put(copy,0x190,Pair{pair.lens,pair.lens});
        check(copy==state,"change only the matched request and lens, preserving zoom and state");
        return pair.lens;
    };
    const auto nearVec=[](Vec a,Vec b){return (a-b).dot(a-b)<1.e-8f;};
    for (const auto actorScale:{.85f,1.f,1.15f}) {
        scale=actorScale;
        for (float yaw:{0.f,1.57f,3.001f,4.27f}) {
            put(state,0x230,yaw);
            for (float z:{0.f,.2f,.75f,1.f}) {
                put(state,0x28A,std::uint8_t(z>0));
                put(state,0x228,z);
                pitch=0;
                auto view=turnView({},yaw,0,0);
                const float reference=2.2f;
                const auto level=pivot-view.forward*((reference+z*distance)*scale)+view.right*.28f;
                check(nearVec(simulate(level),level),"do not move the native camera at level pitch");
                // Captured near view in EVA, including the steepest descent
                // to a 0.6 m orbit. Reconstruct the fixed height separately
                // from animated node Y. Also exercise the far zoom channel.
                struct Sample {float angle,arm;};
                constexpr Sample samples[]{{-.0431043f,2.1571f},{-.221587f,1.96759f},
                    {-.333323f,1.85202f},{-.55232f,1.62345f},{-.651861f,1.52570f},
                    {-1.232f,1.0155f},{-1.374f,1.0155f},{-.4f,1.8f}};
                for (auto sample:samples) {
                    tick();
                    pitch=sample.angle;
                    view=turnView(turnView({},yaw,0,0),0,-pitch,0);
                    const auto offset=view.right*.28f-view.up*.413f+Vec{0,0,.595f};
                    const auto request=pivot+offset-view.forward*((sample.arm+z*distance)*scale);
                    const auto fixed=simulate(request);
                    const auto corrected=view.local(fixed-pivot);
                    const auto initial=view.local(request-pivot);
                    check(near(-corrected.y,(reference+distance*z)*scale) &&
                          near(initial.x,corrected.x) && near(initial.z,corrected.z),
                          "steady sightline depth with native lateral, vertical and manual zoom");
                    check(nearVec(simulate(fixed),fixed),"never lengthen an already corrected camera");
                    for (float tilt:{0.f,pi*.5f,pi}) {
                        view.position=fixed;
                        const auto rolled=orbit(view,turnView(view,0,0,tilt),pivot);
                        check(near(rolled.forward.dot(pivot-rolled.position),-corrected.y),
                              "forward depth is invariant through a roll");
                    }
                }
            }
        }
    }
    // The camera moved outward partway through an upward pass in the
    // recording. Never reuse the older, shorter reference after that.
    const auto nearLevel=turnView({},0,.05f,0).forward;
    const auto extended=stabilize(pivot-nearLevel*2.04f,pivot,-.05f,0,1,0,1.76f);
    const auto steep=turnView({},0,1.31f,0).forward;
    const auto resumed=stabilize(pivot-steep*.59f,pivot,-1.31f,0,1,0,extended.reference);
    check(near((pivot-resumed.lens).dot(steep),2.04f),"keep the later full request on the same arc");
    pitch=-1.22f;scale=1;
    put(state,0x230,0.f);
    put(state,0x28A,std::uint8_t{});
    put(state,0x228,0.f);
    const auto upward=turnView({},0,-pitch,0).forward;
    const auto shortArm=pivot-upward*.54f;
    const auto unchanged=[&](){check(nearVec(simulate(shortArm),shortArm),"preserve excluded camera");};
    put(state,0x290,std::uint8_t{1});
    unchanged();
    check(published.snapshot().levelDepth==0,"aim zoom never becomes the level reference");
    put(state,0x290,std::uint8_t{});
    check(near((pivot-simulate(shortArm)).dot(upward),2.2f),"steep entry recovers without prior level sample");
    // A floor 1.1 m behind the player lies outside the old 0.54 m
    // request and inside the corrected one. Exercise the actual sweep
    // callback in the rolled display basis before continuing.
    {
        namespace t=obstruction_test;
        t::Fixture wall{};
        auto* prior=t::active;
        const auto oldSweep=obstruction::original;
        t::active=&wall;
        obstruction::original=t::sweep;
        const auto original=published.snapshot();
        auto pose=original;
        pose.scene=turnView({},0,-pitch,0);
        pose.view=turnView(turnView({},0,pi*.5f,0),0,0,pi);
        pose.initialBasis=true;
        published.publish(pose);
        wall.normal=pose.view.forward;
        const auto displayed=pivot+pose.lift;
        wall.point=displayed-wall.normal*1.1f;
        std::uintptr_t ref{};
        auto corrected=simulate(shortArm);
        check(near((pivot-corrected).dot(upward),2.2f),"longer arm enters the collision stage");
        const bool hit=obstruction::onSweep(&cam,&pivot,&corrected,.15f,&ref,nullptr,0);
        check(hit &&
              wall.queries==1 && near((pivot-corrected).dot(upward),.95f) && ref==0xAD12 &&
              near((displayed-wall.end).dot(wall.normal),2.2f),"wall shortens the corrected rolled camera request");
        check(nearVec(simulate(shortArm),pivot-upward*2.2f),"a hit does not set the free-flight depth");
        published.publish(original);
        obstruction::original=oldSweep;
        t::active=prior;
    }
    put(state,0x264,.2f);unchanged();put(state,0x264,0.f);
    put(state,0x210,&camera);unchanged();put(state,0x210,std::uintptr_t{});
    put(state,0x1F8,std::uintptr_t{});unchanged();put(state,0x1F8,&camera);
    put(cam,0x2DD,std::uint8_t{1});unchanged();put(cam,0x2DD,std::uint8_t{});
    put(cam,0x1A8,state.data());unchanged();put(cam,0x1A8,std::uintptr_t{});
    animation=0;unchanged();animation=1;
    pc.gravity=1;unchanged();pc.gravity=0;
    cam.target=0x777;unchanged();cam.target=pc.nativeHandle;
    for (auto mode:{Mode::kFirstPerson,Mode::kPhotoMode,Mode::kDialogue,Mode::kIronSights,Mode::kFlight}) {
        cam.mode=mode;unchanged();
    }
    cam.mode=Mode::kThirdPerson;
    menuMask.store(dialogueMenu);unchanged();menuMask.store(0);
    RE::PlayerCharacter npc;
    const auto saved=state;
    run(&npc,state.data());
    auto other=state;
    run(&pc,other.data());
    check(saved==state && saved==other,"only the player and matching live camera can change");
    put(state,0x19C,pivot);
    const auto mismatched=state;
    run(&pc,state.data());
    check(state==mismatched,"do not move an endpoint already shortened by collision");
    pitch=.2f;unchanged();
    pitch=std::numeric_limits<float>::quiet_NaN();unchanged();
    scaleOf=pitchOf=nullptr;
    originalHeight=nullptr;
    depth::animated=nullptr; farDistance=nullptr;
    obstruction::liveState=savedLook;
    pc.location=startLocation;
    cam.mode=Mode::kFirstPerson;
    tick();
    check(!published.snapshot().levelDepth,"no depth leak across camera changes");
}
