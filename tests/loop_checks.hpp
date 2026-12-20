#pragma once

void loopChecks() {
    const Settings s{};
    const Session player{1,2,3};
    const float speed = pi/2;
    const auto sameBasis = [](const Pose& a, const Pose& b) {
        return near(a.right,b.right) && near(a.forward,b.forward) && near(a.up,b.up);
    };
    // Analytic scene basis, independent of the plugin's rotation routines.
    const auto sceneAt = [](float yaw, float elevation) {
        const float c=std::cos(yaw), t=std::sin(yaw);
        const float h=std::cos(elevation), z=std::sin(elevation);
        return Pose{{c,-t,0},{t*h,c*h,z},{-t*z,-c*z,h}};
    };
    const auto drive = [&](Flight& f, const Pose& scene, Axes a, float dt) {
        return f.step(player,a,dt,false,false,s,scene,speed) && a.valid() && f.view.valid();
    };

    // Decode the controller request with an independent horizontal basis.
    // Deliberately disagree with the visible view in both yaw and pitch.
    for (const bool first : {false,true}) {
        for (const float nativeYaw : {-2.9f,-1.1f,0.f,1.6f,3.1f}) {
            const auto horizontal=sceneAt(nativeYaw,0);
            for (const int angle : {-180,-125,-90,-56,0,32,90,136,180}) {
                const auto look=sceneAt(.63f,angle*degrees);
                for (const int bank : {-135,-90,0,90,180}) {
                    Flight sim{player,turnView(look,0,0,bank*degrees)};
                    for (const float amount : {-.95f,-.37f,0.f,.37f,.95f}) {
                        Axes request{{0,amount,0},0,0};
                        const auto stale=sceneAt(-2.31f,amount>0 ? 81.f*degrees : -78.f*degrees);
                        check(sim.step(player,request,1.f/60,false,false,s,stale,speed,first,nativeYaw),
                              "valid pitched movement");
                        check(near(horizontal.world(request.move),look.forward*amount),
                              "signed thrust follows the crosshair even when native yaw differs");
                        if (amount==0) check(request.move.dot(request.move)==0,"absolute zero at rest");
                        if (angle==0 && amount!=0)
                            check(request.move.z!=0,"level command suppresses fallback to stale native pitch");
                        if (first)
                            check(request.lookRight==0 && request.lookUp==0,"no feedback on centered look");
                    }
                }
            }
        }
    }

    // Roll using only the lateral stick. Probe all four look directions from
    // the same saved pose so a bad horizontal mapping cannot hide a bad pitch.
    for (const Pose& scene : {Pose{}, sceneAt(.91f,-.67f), sceneAt(-1.87f,1.32f)}) {
        for (int ticks : {-120,-80,-60,-30,0,30,60,80,120}) {
            Flight f{};
            check(drive(f,scene,{},0) && sameBasis(f.view,scene),"entry takes the current camera basis");
            check(f.mode.normalMode,"new flight starts with normal controls");
            f.switchMode();
            bool rolled=true;
            for (int i=0; i<std::abs(ticks); ++i)
                rolled &= drive(f,scene,{{ticks<0 ? -1.f : 1.f,0,0},0,0},1.f/60);
            const float bank=static_cast<float>(ticks)*s.speed/60;
            const Vec right=scene.right*std::cos(bank)-scene.up*std::sin(bank);
            const Vec up=scene.up*std::cos(bank)+scene.right*std::sin(bank);
            check(rolled && near(f.view.forward,scene.forward) && near(f.view.right,right) &&
                  near(f.view.up,up),"lateral input rolls about the viewing direction");
            for (float sign : {-1.f,1.f}) {
                const float dt=1.f/30;
                const float c=std::cos(speed*dt), t=sign*std::sin(speed*dt);
                auto yaw=f, pitch=f;
                check(drive(yaw,scene,{{},sign,0},dt) && near(yaw.view.forward,scene.forward*c+right*t) &&
                      near(yaw.view.up,up) && near(yaw.view.right,right*c-scene.forward*t),
                      "horizontal look stays screen-horizontal at any bank");
                check(drive(pitch,scene,{{},0,sign},dt) && near(pitch.view.forward,scene.forward*c+up*t) &&
                      near(pitch.view.right,right) && near(pitch.view.up,up*c-scene.forward*t),
                      "vertical look stays screen-vertical at any bank");
            }
        }
    }

    // In Test 2 the observed native view stopped near +81.8 and -78 degrees.
    // Keep the supplied scene there even as the desired view crosses both poles.
    for (int fps : {20,60,75,144,240}) {
        const float dt=1.f/static_cast<float>(fps);
        for (float sign : {-1.f,1.f}) {
            Flight f{};
            const auto start=sceneAt(.42f,0);
            const auto limit=sceneAt(.42f,(sign>0 ? 81.8f : -78.f)*degrees);
            check(drive(f,start,{},0),"loop entry");
            f.switchMode();
            bool follows=true;
            for (int frame=1; frame<=fps*12; ++frame) {
                const float angle=sign*speed*static_cast<float>(frame)*dt;
                follows &= drive(f,limit,{{},0,sign},dt) && sameBasis(f.view,sceneAt(.42f,angle));
            }
            check(follows && sameBasis(f.view,start),"three continuous end-over-end loops without a pole flip");
            for (int frame=0; frame<fps; ++frame)
                follows &= drive(f,limit,{},dt) && sameBasis(f.view,start);
            check(follows,"no drift toward the clamped native scene when look is released");
        }
    }

    Flight f{};
    check(drive(f,{},{},0) && f.mode.normalMode,"begin long flight in normal mode");
    f.switchMode();
    bool stable=true;
    for (int frame=0; frame<36000; ++frame) {
        const float time=static_cast<float>(frame)/60;
        stable &= drive(f,{},{{std::cos(time*.38f),.5f,0},std::sin(time*.71f),std::cos(time*.93f)},1.f/60);
        const Vec r=f.view.right, d=f.view.forward, u=f.view.up;
        const Vec cross{r.y*d.z-r.z*d.y,r.z*d.x-r.x*d.z,r.x*d.y-r.y*d.x};
        stable &= near(r.dot(r),1) && near(d.dot(d),1) && near(u.dot(u),1) &&
                  near(r.dot(d),0) && near(r.dot(u),0) && near(d.dot(u),0) && near(cross,u);
    }
    check(stable,"ten minutes of mixed input retain a right-handed orthonormal basis");
    const auto other=sceneAt(-1.41f,.49f);
    Axes idle{};
    check(f.step({1,4,3},idle,0,false,false,s,other,speed) && sameBasis(f.view,other) && f.mode.normalMode && near(f.mode.normalPitch,.49f),
          "new cell adopts its own camera orientation and resumes normal controls");
    f.reset();
    check(drive(f,{},{},0) && sameBasis(f.view,{}),"explicit reset drops the previous cell's orientation");
}
