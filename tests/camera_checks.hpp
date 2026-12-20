#pragma once

// Simulate successive input, bounded native look, EVA staging, composition,
// and restoration. Compare the displayed pose against independent analytic
// rotations. Clamp the simulated native view at the observed Test 2 limits.
void cameraChecks(RE::PlayerCharacter& pc, RE::PlayerCamera& cam, RE::NiAVObject& camera,
                  auto& tick, const auto& render) {
    const float dt=1.f/60, speed=pi/2;
    realTimeDelta=&dt;
    cameraSpeed=&speed;
    home=false;
    const auto close=[](Vec a,Vec b){return near(a.x,b.x) && near(a.y,b.y) && near(a.z,b.z);};
    for (bool third : {false,true}) {
        cam.mode=third ? RE::CameraState::kThirdPerson : RE::CameraState::kFirstPerson;
        // Permute axes so EVA's render frame does not commute with pitch or roll.
        const auto mapped=[&](Vec v){return third ? Vec{v.z,v.x,v.y} : v;};
        float yaw=0, pitch=0;
        const auto advance=[&](Axes rates) {
            yaw+=rates.lookRight*speed*dt;
            pitch=std::clamp(pitch+rates.lookUp*speed*dt,-78*degrees,81.8f*degrees);
            const float c=std::cos(yaw),s=std::sin(yaw),h=std::cos(pitch),z=std::sin(pitch);
            const Pose scene{{c,-s,0},{s*h,c*h,z},{-s*z,-c*z,h},{1,2,3}};
            Pose staged{mapped(scene.right),mapped(scene.forward),mapped(scene.up),{13,-21,5}};
            writePose(camera.local,staged);
            render(camera);
            writePose(camera.local,scene);
            return readPose(camera.world);
        };
        pc.gravity=0;
        camera.local={};
        wanted={};
        advance(tick());
        if (pilot.flight.mode.normalMode) pilot.flight.switchMode();
        for(float sign : {1.f,-1.f}) {
            bool aligned=true, track=true;
            wanted={{},0,sign};
            for(int i=1;i<=240;++i) {
                const auto rates=tick();
                const auto out=advance(rates);
                const float theta=sign*speed*dt*static_cast<float>(i);
                const Vec forward{0,std::cos(theta),std::sin(theta)};
                const Vec up{0,-std::sin(theta),std::cos(theta)};
                const auto native=readPose(camera.local);
                const Vec pivot{0,0,options.flight.bodyPivot};
                const Vec mappedPivot=Vec{13,-21,5}+mapped(pivot+published.snapshot().lift-native.position);
                const auto shoulder=out.local(mappedPivot-out.position);
                aligned &= out.valid() && close(out.forward,mapped(forward)) && close(out.up,mapped(up)) &&
                           (third ? close(shoulder,native.local(pivot-native.position)) : close(out.position,Vec{13,-21,5})) &&
                           camera.world.rotate.entry[1].w==8;
                if (third)
                    track &= std::abs(rates.lookRight)<=8 && std::abs(rates.lookUp)<=8 &&
                             readPose(camera.local).forward.dot(forward)>.9f;
                else
                    track &= near(std::hypot(rates.lookRight,rates.lookUp),1.f);
            }
            check(aligned,"input through camera completes loop with the native eye position or shoulder offset");
            check(track,third ? "native orbit stays close and bounded across a pole crossing" :
                              "first-person look never amplifies the stick at a pole");
        }
        for(int bank=1;bank<=2;++bank) {
            wanted={{1,0,0},0,0};
            for(int i=0;i<60;++i) advance(tick());
            wanted={};
            const auto start=advance(tick());
            check(close(start.up,mapped(bank==1 ? Vec{1,0,0} : Vec{0,0,-1})),"roll by left stick alone");
            for(bool right : {true,false}) {
                wanted={{},right ? 1.f:0.f,right ? 0.f:1.f};
                const auto turned=advance(tick());
                const auto stepAxis=right ? start.right : start.up;
                check(close(turned.forward,start.forward*std::cos(dt*speed)+stepAxis*std::sin(dt*speed)),
                      "camera looks toward requested screen edge when sideways or inverted");
                wanted.lookRight*=-1;
                wanted.lookUp*=-1;
                advance(tick());
            }
        }
        pc.gravity=1;
        wanted={{1,0,0},.45f,-.6f};
        const auto native=tick();
        check(near(native.lookRight,.45f) && near(native.lookUp,-.6f) && near(native.move.x,1),
              "unmodified look and lateral input on returning to gravity");
    }
    realTimeDelta=nullptr;
    cameraSpeed=nullptr;
}

// The arm tree can be local while the eye includes a changing player
// translation. Only the animated orientation should reach the pinned rig.
void localEyeChecks(RE::PlayerCharacter& pc,RE::NiAVObject& camera,RE::NiAVObject& arms,
                    auto& tick,const auto& render) {
    const auto close=[](Vec a,Vec b){ return (a-b).dot(a-b)<1.e-8f; };
    const auto saved=pc.location;
    const float height=options.flight.eyeHeight;
    const Vec offset{0,-.02516f,height}, partOffset{.2f,.44f,-.17f};
    const Pose bias=turnView({},0,.42f,0);
    wanted={};
    pc.gravity=1;
    tick();
    pc.gravity=0;
    camera.local={};
    arms.local={};
    for (int i=0;i<=8;++i) {
        const float angle=static_cast<float>(i)*pi/4;
        pc.location={13.f+angle,-22.f,5.f-angle};
        const Pose root=turnView({},angle,0,0);
        auto live=turnView(root,0,.42f,0);
        live.position=root.world(offset);
        const auto view=turnView(turnView({},0,angle,0),0,0,angle);
        pilot.flight.view=view;
        tick();
        writePose(arms.local,root);
        render(arms);
        if (i) {
            const auto f=published.snapshot();
            check(f.previousEye.has_value(),"animated first-person orientation paired");
            auto part=live;
            part.position=live.position+live.world(partOffset);
            RE::NiTransform shape{};
            writePose(shape,part);
            check(applyBodyMotion(shape,arms,f),"local first-person motion applied");
            const auto drawn=readPose(shape);
            check(close(view.local(drawn.position-live.position),partOffset) && close(drawn.forward,view.forward),
                  "translated camera keeps local first-person screen framing through a loop");
        }
        live.position=live.position+pc.location+Vec{.018f*angle,.051f,-.08f};
        writePose(camera.local,live);
        render(camera);
        check(close(readPose(camera.world).position,live.position),"scene camera retains native animated position");
    }
    auto local=bias;
    local.position=offset;
    EyePair pair{{},local};
    check(close(armEye({}, {},pair,height).position,offset),"already local camera stays local");
    for (float x : {.70f,.81f,-.70f,-.81f}) {
        const Vec player{x,0,0};
        EyePair sample{{},local};
        check(close(armEye({}, {},sample,height).position,offset),"local eye stays local near cell origin");
        sample.camera.position=offset+player;
        check(close(armEye({}, {},sample,height).position,offset),"translated eye stays aligned across local threshold");
        sample.arms.position=player;
        check(close(armEye(sample.arms,{},sample,height).position,offset+player),"world-space arms retain player translation");
    }
    pair.camera.position=offset+Vec{78,-35,49};
    const Vec fallback{0,-.02516f,height};
    check(close(armEye({}, {},pair,height).position,fallback),"unrelated render translation uses fallback eye");
    pair.camera.position=offset+Vec{.24f,0,0};
    check(close(armEye({}, {},pair,height).position,fallback),"close scene eye cannot displace the local arm pivot");
    pc.location=saved;
}

// Reproduce the Test 3 first-person log with a centered right stick and a
// wildly divergent native scene. Simulate both possible arm-root modes.
void firstPersonChecks(RE::PlayerCharacter& pc, RE::PlayerCamera& cam, RE::NiAVObject& camera,
                       RE::NiAVObject& arms, auto& tick, const auto& render) {
    const float dt=1.f/60, speed=3.f;
    realTimeDelta=&dt;
    cameraSpeed=&speed;
    pc.gravity=0;
    cam.mode=RE::CameraState::kFirstPerson;
    camera.local={};
    arms.local={};
    wanted={};
    tick();
    const Pose desired=turnView(turnView({},.44f,0,0),0,.65f,0);
    pilot.flight.view=turnView(desired,0,0,1.21f);
    const auto target=pilot.flight.view;
    const auto close=[](Vec a,Vec b){ return (a-b).dot(a-b)<1.e-8f; };
    SkinTest sleeve(&arms);
    RigidFixture prop{};
    prop.shape.parent=&arms;
    prop.shape.name="Visual";
    for (const bool belowRoot : {true,false}) {
        pc.gravity=1;
        tick();
        pc.gravity=0;
        camera.local={};
        wanted={};
        tick();
        pilot.flight.view=target;
        for (int i=0;i<120;++i) {
            const auto direction=i%2==0 ? 1.f : -1.f;
            const float yaw=direction*2.17f, pitch=.4f;
            const Pose heading=turnView({},yaw,0,0);
            Pose live=turnView(heading,0,pitch,0);
            Pose native=belowRoot ? heading : live;
            native.position={.12f*direction,.09f*direction,.1f};
            live.position=native.position+native.world({.02f,-.02516f,options.flight.eyeHeight});
            testYaw=yaw;
            wanted={{0,.97f*direction,0},0,0};
            const auto a=tick();
            check(a.lookRight==0 && a.lookUp==0 && close(heading.world(a.move),target.forward*(.97f*direction)),
                  "first-person thrust does not drive native look");
            writePose(arms.local,native);
            writePose(camera.local,live);
            render(arms); // Test 4 recorded this order for every arm update.
            check(!std::memcmp(&arms.world,&arms.local,sizeof arms.world),"native arm and animated eye unchanged");
            if (i) {
                const auto sample=published.snapshot();
                check(sample.rawArms && sample.previousEye,"first-person animated eye is paired");
                const auto predicted=armEye(*sample.rawArms,sample.scene,sample.previousEye,options.flight.eyeHeight);
                check(close(predicted.position,live.position) && close(predicted.forward,live.forward) &&
                      close(predicted.up,live.up),"predicted and actual camera poses agree");
                Pose part=live;
                part.position=live.position+live.world({.2f,.48f,-.12f});
                writePose(sleeve.head,part);
                prop.shape.world=sleeve.head;
                sleeve.submit(true);
                onGeometry(&prop.shape,nullptr);
                const auto drawn=readPose(sleeve.gotHead);
                const auto held=readPose(submitted);
                check(close(target.local(drawn.position-live.position),{.2f,.48f,-.12f}) &&
                      close(drawn.forward,target.forward) && close(drawn.up,target.up) &&
                      close(held.position,drawn.position) && close(held.forward,drawn.forward),
                      "first-person skinned arms and rigid prop preserve animated eye offset");
            }
            render(camera);
            check(close(readPose(camera.world).forward,target.forward) && close(readPose(camera.world).position,live.position),
                  "late camera and rendered arms share the rotated eye");
        }
    }
    testYaw=0;
    localEyeChecks(pc,camera,arms,tick,render);
    camera.local={};
    arms.local={};
    wanted={};
    pc.gravity=1;
    tick();
    check(!published.snapshot().previousEye && !published.visual.load(),"leaving zero G clears the eye pair");
    realTimeDelta=nullptr;
    cameraSpeed=nullptr;
}

void shoulderChecks(RE::NiAVObject& camera,RE::NiAVObject& body,RE::NiAVObject& arms) {
    const auto close=[](Vec a,Vec b){ return (a-b).dot(a-b)<2.e-8f; };
    const Vec actor{2,12,-3}, pivot=actor+Vec{0,0,options.flight.bodyPivot};
    const auto saved=body.world;
    const Pose identity{};
    Pose eva=turnView({},.53f,-.98f,1.3f);
    eva.position={87,-61,13};
    for (const Pose& mapping : {identity,eva}) {
        const auto mapped=[&](Vec p){return mapping.position+mapping.world(p);};
        for (const float pitch : {-.88f,0.f,.69f}) {
            Pose scene=turnView(turnView({},.3f,0,0),0,pitch,0);
            for (const Vec offset : {Vec{.37f,-.95f,.4f},Vec{.52f,-3.5f,.53f},Vec{.18f,-.44f,.24f}}) {
                scene.position=pivot+scene.world(offset);
                const auto staged=mapPose({},mapping,scene);
                for (const float bank : {0.f,.52f,pi/2,pi,-pi/2}) {
                    auto desired=turnView(scene,0,0,bank);
                    if (bank<0) desired=turnView(desired,-.34f,1.8f,0);
                    Frame frame{&camera,&arms,&body,scene,desired,Clock::now(),true};
                    frame.playerPosition=actor;
                    frame.lift=headClearance(scene,desired,{0,0,1.6323f},options.flight.bodyPivot,1.f).lift;
                    published.publish({});
                    published.publish(frame);
                    writePose(camera.local,staged);
                    onWorld(&camera,nullptr);
                    // The pairing is with the restored scene pose from
                    // before the previous render-space staging.
                    published.publish(frame);
                    onWorld(&camera,nullptr);
                    const auto lens=readPose(camera.world);
                    check(close(lens.local(lens.position-mapped(pivot+frame.lift)),offset),"native shoulder, zoom and obstruction distance");
                    for (bool stagedActor : {false,true}) {
                        Pose root{};
                        root.position=actor;
                        if (stagedActor) root=mapPose({},mapping,root);
                        writePose(body.world,root);
                        const auto motion=bodyMotion(body,published.snapshot());
                        check(bool(motion),"valid common pivot for either actor space");
                        auto prop=scene;
                        prop.position=pivot+scene.world({.2f,.6f,.52f});
                        const auto expected=scene.local(prop.position-scene.position);
                        if (stagedActor) prop=mapPose({},mapping,prop);
                        RE::NiTransform data{};
                        writePose(data,prop);
                        check(motion->apply(data),"render native animation");
                        auto actual=readPose(data);
                        if (!stagedActor) actual=mapPose({},mapping,actual);
                        check(close(lens.local(actual.position-lens.position),expected) &&
                              close(lens.forward,actual.forward) && close(lens.up,actual.up),
                              "no second pitch or visible drift across roll, zoom, EVA and vertical look");
                    }
                }
            }
        }
    }
    body.world=saved;
    published.publish({});
}

void clearanceChecks() {
    RE::NiAVObject body{}, head{}, other{};
    body.child=&head;
    head.parent=&body;
    head.name="C_Head";
    Pose root{};
    root.position={3,-2,15};
    writePose(body.world,root);
    const Vec offset{.05f,.12f,1.71f};
    setXYZ(head.world.translate,root.position+offset);
    const auto live=headProbe(&body,0);
    check(near(live.scale,1.f) && near(live.offset.y,.12f) && near(live.offset.z,1.71f),"animated player head offset");
    head.parent=&other;
    check(near(headProbe(&body,0).offset.z,1.6323f),"foreign head cannot drive clearance");
    head.parent=&body;
    setXYZ(head.world.translate,root.position+Vec{0,0,35});
    check(near(headProbe(&body,0).offset.z,1.6323f),"outlying sample uses fallback");
    const Vec bind{0,0,1.6323f};
    const auto below=headClearance({},turnView({},0,0,pi),bind,.92f,1.f);
    check(near(below.center,.2077f) && near(below.lift.z,.1323f),"inverted head above native foot plane");
    for(int angle=-180;angle<=180;++angle) {
        const float theta=static_cast<float>(angle)*degrees;
        const auto correction=headClearance({},turnView({},0,0,theta),live.offset,.92f,1.f);
        const auto z=.92f+(.79f*std::cos(theta)) + turnView({},0,0,theta).right.z*.05f;
        check(near(correction.center,z) && near(correction.center+correction.lift.z,std::max(.34f,z)) &&
              !correction.lift.x && !correction.lift.y,"only the missing vertical clearance through a roll");
    }
    check(near(headClearance({},turnView({},0,0,pi),{0,0,3},.92f,1.f).lift.z,.5f),"lift cap");
}
