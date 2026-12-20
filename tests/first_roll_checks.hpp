#pragma once

// Test the two rendering passes together. Captures show the arm root
// at zero with the pitch already in its basis, but the scene eye keeps
// its height along world Z. A local mesh never sees the room translation.
void firstRollChecks(RE::PlayerCharacter& pc, RE::PlayerCamera& cam,
                     RE::NiAVObject& camera, RE::NiAVObject& arms,
                     auto& tick, const auto& render) {
    using Mode=RE::CameraState;
    using Node=RE::NiAVObject;
    const auto oldLocation=pc.location;
    const auto oldUpdate=updateLaser;
    const auto oldMode=cam.mode;
    const auto close=[](Vec a,Vec b) { return (a-b).dot(a-b)<2.e-8f; };
    Node socket{},beam{},mount{};
    socket.name="LaserNode";
    socket.parent=&mount;
    mount.name="WEAPON";
    mount.parent=&arms;
    RigidFixture mesh{};
    mesh.shape.parent=&mount;
    SkinTest sleeve(&arms);
    laser::Record record{};
    record.player=1;
    record.source=&socket;
    record.beam=&beam;
    static Pose sent{};
    static const Node* live{};
    static unsigned calls{};
    live=&socket;
    updateLaser=[](void* arg) {
        const auto* const src=static_cast<laser::Record*>(arg)->source;
        sent=readPose(src==live ? live->world : loadAt<RE::NiTransform>(src,0x80));
        ++calls;
        return true;
    };
    const auto emit=[&](Pose input) {
        writePose(socket.world,input);
        const auto saved=socket.world;
        const auto count=calls;
        check(onLaser(&record) && calls==count+1 && record.source==&socket &&
              !std::memcmp(&saved,&socket.world,sizeof saved),"first-person socket forwarded once and left intact");
    };
    pc.gravity=1;
    wanted={};
    tick();
    const float height=options.flight.eyeHeight;
    const Vec bind{0,-.02516f,height};
    pc.gravity=0;
    const auto heading=turnView({},.43f,0,0);
    for (const auto mode : {Mode::kFirstPerson,Mode::kIronSights}) {
        cam.mode=mode;
        const bool aiming=mode==Mode::kIronSights;
        const Vec localPoint=aiming ? Vec{.06f,.72f,-.08f} : Vec{.19f,.63f,-.15f};
        for (int i=0;i<=360;++i) {
            // Cross the old 0.8 m fallback boundary in both directions.
            const float pitch=std::sin(i*degrees*2)*1.22f;
            const auto native=turnView(heading,0,pitch,0);
            const auto rotated=turnView(native,0,0,(i+21.f)*degrees);
            // Include a close pass through the cell origin. Around the
            // yaw axis the raw camera and arm pivots may even coincide.
            pc.location=aiming ? Vec{(i-180)*.002f,0,0} : Vec{14.f+.01f*i,-32.f,6.f};
            auto eye=native;
            eye.position=pc.location+heading.world(bind);
            // Room-space camera animation can move independently of the
            // origin-pinned arm pass. It must not feed back into that pass.
            if (i>15 && i<160)
                eye.position=eye.position+Vec{.11f*std::sin(i*degrees),.042f,-.055f};
            writePose(camera.local,eye);
            writePose(arms.local,native);
            if (!i) tick();
            pilot.flight.view=rotated;
            tick();
            render(arms);
            const auto localEye=native.world(bind);
            auto part=native;
            part.position=localEye+native.world(localPoint);
            writePose(mesh.shape.world,part);
            sleeve.head=mesh.shape.world;
            const bool moving=(i+21)%360!=0;
            if (moving) sleeve.submit(true);
            onGeometry(&mesh.shape,nullptr);
            const auto model=readPose(submitted);
            const auto seen=rotated.local(model.position-localEye);
            check(close(seen,localPoint) && close(model.forward,rotated.forward),
                  "room camera displacement must not slide the local first-person model");
            if (moving)
                check(close(readPose(sleeve.gotHead).position,model.position),
                      "sleeve and rigid equipment share one local pivot");
            auto source=native;
            source.position=eye.position+native.world(localPoint);
            emit(source); // The laser can precede the animated camera.
            const auto early=sent;
            render(camera);
            const auto screen=readPose(camera.world);
            check(!std::memcmp(&screen.position,&eye.position,sizeof(Vec)),
                  "roll must preserve native camera XYZ exactly in both first-person modes");
            emit(source);
            check(close(early.position,sent.position) && close(early.forward,sent.forward),
                  "when the native eye is unchanged, callback order cannot separate the laser");
            check(close(screen.forward,rotated.forward) && close(screen.up,rotated.up) &&
                  close(rotated.local(sent.position-eye.position),seen) &&
                  close(sent.forward,model.forward) && close(sent.up,model.up),
                  "scene laser and local attachment coincide in the displayed view");
            if (!aiming) {
                emit(part);
                check(close(sent.position,model.position) && close(sent.forward,model.forward),
                      "local laser and local equipment agree during a full turn");
            }
        }
    }
    live=nullptr;
    updateLaser=oldUpdate;
    pc.location=oldLocation;
    pc.gravity=1;
    tick();
    cam.mode=oldMode;
    camera.local={};
    arms.local={};
}
