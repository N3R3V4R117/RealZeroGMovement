#pragma once
void playerViewChecks(RE::PlayerCharacter& pc, RE::PlayerCamera& cam, RE::NiAVObject& camera,
                      RE::NiAVObject& arms, RE::NiAVObject& body, auto& manager, auto& tick, const auto& render) {
    using Mode=RE::CameraState;
    const float dt=1.f/60, speed=pi, delay=.4f;
    realTimeDelta=&dt;
    cameraSpeed=&speed;
    switchDelay=&delay;
    auto setHold=[&](float amount) {
        manager[0xB2]=std::byte{1};
        std::memcpy(manager.data()+0xAC,&amount,sizeof amount);
    };
    const auto close=[](Vec a,Vec b){return (a-b).dot(a-b)<1.e-7f;};
    pc.gravity=0;
    home=alt=false;
    wanted={};
    camera.local={};
    cam.mode=Mode::kFirstPerson;
    tick();
    const auto initial=pc.location;
    pc.location={-5,27,1};
    const auto height=options.flight.eyeHeight;
    for (auto mode : {Mode::kFirstPerson, Mode::kIronSights}) {
        cam.mode=mode;
        for (int angle=0;angle<=360;++angle) {
            const float roll=angle*degrees;
            const Vec xyz=pc.location+Vec{.04f*std::sin(roll),.012f,height+.05f*std::cos(roll)};
            camera.local.translate=xyz;
            pilot.flight.view=turnView({},0,0,roll);
            tick();
            for (int pass=0;pass<2;++pass) {
                render(camera);
                const auto actual=readPose(camera.world);
                check(!std::memcmp(&actual.position,&xyz,sizeof(Vec)) &&
                      close(actual.up,pilot.flight.view.up) && close(actual.forward,pilot.flight.view.forward),
                      "both first-person modes rotate in place at the current native eye");
                check(close(camera.local.translate,xyz),"repeat draw cannot modify the animated eye");
            }
        }
    }
    cam.mode=Mode::kFirstPerson;
    pc.location=initial;
    camera.local={};
    const auto saved=turnView(turnView({},0,.83f,0),0,0,pi);
    pilot.flight.view=saved;
    tick();
    render(arms);render(camera);
    tick();
    check(published.snapshot().previousEye.has_value(),"regular first-person pair established");
    render(arms);render(camera);
    cam.mode=Mode::kIronSights;
    tick();
    render(camera);
    check(!published.snapshot().previousEye && close(readPose(camera.world).up,saved.up),
        "no stale offset on the first aim frame");
    menus.ProcessEvent({"PauseMenu",true},nullptr);
    render(camera);
    check(!published.snapshot().third && close(readPose(camera.world).forward,saved.forward),
        "pause while aiming preserves the rotated first-person lens");
    menus.ProcessEvent({"PauseMenu",false},nullptr);
    tick();
    cam.mode=Mode::kFirstPerson;
    wanted={{},1,0};
    setHold(.12f);
    tick();
    check(!published.snapshot().orbitView && close(pilot.flight.view.forward,saved.forward),
        "POV tap keeps pilot basis in first person");
    cam.mode=Mode::kPCTransition;
    tick();
    cam.mode=Mode::kThirdPerson;
    camera.local.translate={.4f,-2.6f,1.68f};
    setHold(delay);
    tick();
    const auto firstSweep=obstruction::path(published.snapshot());
    render(camera);
    check(!published.snapshot().orbitView && close(pilot.flight.view.forward,saved.forward),
        "honor configured tap boundary during a native camera switch");
    const auto pivot=pc.location+Vec{0,0,options.flight.bodyPivot};
    const auto initialOffset=camera.local.translate-pivot;
    const auto firstLens=readPose(camera.world);
    check(firstSweep && close(firstSweep->project(camera.local.translate),firstLens.position) &&
          close(firstLens.local(firstLens.position-pivot-published.snapshot().lift),initialOffset),
          "first third-person frame after POV switch preserves shoulder and tests rotated collision");
    setHold(delay+.02f);
    for (int i=1;i<=60;++i) {
        const auto rates=tick();
        render(camera);
        const auto f=published.snapshot();
        const auto lens=readPose(camera.world);
        const auto sweep=obstruction::path(f);
        const float turn=i*speed*dt;
        const auto toward=saved.forward*std::cos(turn)+saved.right*std::sin(turn);
        check(f.orbitView && close(lens.forward,toward) && close(f.view.forward,saved.forward) &&
            close(f.view.up,saved.up) && rates.lookRight==0 && rates.lookUp==0,
            "hold spins around an inverted player without turning or double input");
        check(sweep && close(sweep->project(camera.local.translate),lens.position) &&
            close(lens.local(lens.position-pivot-f.lift),initialOffset),
            "collision, projected position and arm length follow the independent camera");
        const auto motion=bodyMotion(body,f);
        check(motion && close(motion->to.forward,saved.forward) && close(motion->to.up,saved.up),
            "the subject keeps the pilot rotation throughout the orbit");
    }
    manager[0xB2]=std::byte{};
    wanted={};
    tick();render(camera);
    check(!published.snapshot().orbitView && close(readPose(camera.world).forward,saved.forward),
        "release returns to the flight direction");
    setHold(1.f);
    wanted={{},0,1};
    tick();
    foreground=false;
    tick();
    check(!published.matches(&camera) && !pilot.orbitState.offset,"focus loss cancels orbit");
    foreground=true;
    pc.gravity=1;
    check(tick().lookUp==1 && !published.matches(&camera),"native POV outside zero G");
    manager[0xB2]=std::byte{};
    wanted={};
    camera.local={};
    realTimeDelta=cameraSpeed=switchDelay=nullptr;
}
