#pragma once

void laserChecks(RE::NiAVObject& body,RE::NiAVObject& other) {
    using Node=RE::NiAVObject;
    const auto originalFrame=published.snapshot();
    check(originalFrame.third && originalFrame.body==&body && originalFrame.arms,
          "third-person laser fixture has both player roots");
    Node mount{}, endpoint{}, sub{}, beam{};
    mount.name="WEAPON";
    mount.parent=&body;
    endpoint.name="LaserNode";
    endpoint.parent=&mount;
    endpoint.world.translate={.35f,.62f,1.35f};
    endpoint.world.scale=.8f;
    sub.parent=&endpoint;
    sub.world.translate={.32f,.55f,1.25f};
    sub.name="Child";
    laser::Record record{};
    record.player=1;
    record.source=&endpoint;
    record.beam=&beam;
    const auto old=updateLaser;
    static laser::Record* live{};
    static RE::NiTransform expected{}, unchanged{};
    static unsigned calls{};
    static bool wantCopy{}, result{};
    static int effect{};
    live=&record;
    updateLaser=[](void* arg) {
        ++calls;
        auto* rec=static_cast<laser::Record*>(arg);
        check((rec!=live)==wantCopy,"laser hook passes the correct record");
        if (wantCopy) {
            const auto* source=static_cast<const Node*>(live->source);
            check(rec->source!=source && rec->beam==live->beam &&
                  !std::memcmp(&source->world,&unchanged,sizeof unchanged),
                  "visual sample never mutates engine socket during native update");
            const auto* bytes=static_cast<const std::byte*>(rec->source);
            check(!std::memcmp(bytes+0x80,&expected,sizeof expected),
                  "visual beam reads the same position, axes, scale and padding as the rendered gear");
        }
        rec->effect=&effect;
        rec->intensity=.625f;
        rec->contact=result ? 1 : 0;
        return result;
    };
    const auto sample=[&](bool corrected,const Pose* expectedEye=nullptr) {
        const auto f=published.snapshot();
        const auto* source=static_cast<const Node*>(record.source);
        if (source) unchanged=source->world;
        wantCopy=corrected;
        expected=unchanged;
        if (corrected && expectedEye) {
            auto target=f.view;
            target.position=expectedEye->position;
            check(BodyMotion{*expectedEye,target}.apply(expected),"scene socket pivots around the current eye");
        } else if (corrected)
            check(applyBodyMotion(expected,*f.activeRoot(),f),"nontrivial laser visual motion");
        result=!result;
        record.contact=0xAB;
        record.effect=nullptr;
        record.intensity=0;
        const auto prior=calls;
        check(onLaser(&record)==result && calls==prior+1,"forward native result and call once");
        check(record.effect==&effect && record.intensity==.625f &&
              record.contact==static_cast<std::uint8_t>(result),"keep native visual outputs");
        check(record.source==source && (!source || !std::memcmp(&source->world,&unchanged,sizeof unchanged)),
              "preserve native visual input across updates");
    };
    sample(true);
    sample(true);
    record.source=&sub;
    sample(true);
    record.source=&endpoint;
    record.player=0;
    sample(false);
    record.player=1;
    mount.parent=&other;
    sample(false);
    mount.parent=originalFrame.arms;
    sample(false);
    mount.parent=&body;
    endpoint.name="LaserNodeOther";
    sample(false);
    endpoint.name="LaserNode";
    record.source=nullptr;
    sample(false);
    record.source=&endpoint;
    record.beam=nullptr;
    sample(false);
    record.beam=&beam;
    endpoint.world.scale=0;
    sample(false);
    endpoint.world.scale=.8f;
    auto f=originalFrame;
    f.time-=std::chrono::seconds(1);
    published.publish(f);
    sample(false);
    published.publish({});
    sample(false);
    f=originalFrame;
    f.third=false;
    f.time=Clock::now();
    f.scene={};
    f.view=turnView({},.53f,-.74f,1.2f);
    published.publish(f);
    sample(false);
    mount.parent=f.arms;
    sample(true);
    // A translated scene can still have a local first-person arm rig.
    f.scene.position={34,-21,9};
    f.view=turnView(f.scene,.53f,-.74f,1.2f);
    f.time=Clock::now();
    published.publish({});
    published.publish(f);
    endpoint.world.translate=f.scene.position+Vec{.2f,.6f,-.1f};
    sample(true,&f.scene);
    auto eye=turnView(f.scene,.4f,-.1f,0);
    eye.position=eye.position+Vec{0,.4f,.02f};
    published.cameraSample(f.camera,eye);
    endpoint.world.translate=eye.position+eye.world({.25f,.6f,-.1f});
    sample(true,&eye);
    endpoint.world.translate={.35f,.62f,1.35f};
    sample(true);
    endpoint.world.translate={5.f,-6.f,-10.f};
    sample(false);
    published.publish(originalFrame);
    updateLaser=old;
    live=nullptr;
}
