#pragma once

void trailChecks(RE::NiAVObject& body,RE::NiAVObject& other) {
    using namespace trail;
    const auto frame=published.snapshot();
    const auto table=visualTable;
    const auto scaleFn=originalScale;
    const auto copyFn=originalCopy;
    static unsigned scaleCalls{}, copyCalls{};
    originalScale=[](void*,Node*) { ++scaleCalls; return 1.625f; };
    originalCopy=[](void* out,void* in) {
        ++copyCalls;
        std::memcpy(out,in,0x30);
        return out;
    };
    auto f=frame;
    f.third=true;
    f.body=&body;
    f.scene={};
    f.view=turnView({},0,0,pi*.5f);
    f.playerPosition=Vec{};
    f.playerHandle=0x8107;
    f.lift={0,0,.17f};
    f.time=Clock::now();
    published.publish(f);
    visualTable=0x12345;
    Node root{};
    root.local.translate={.32f,.66f,1.38f};
    root.local.scale=.85f;
    const auto raw=root.local;
    const auto origin=raw.translate;
    const auto expected=f.pivot()+f.lift+f.view.world(origin-f.pivot());
    constexpr float distance=25.f;
    const Vec endpoint=origin+Vec{0,distance,0};
    const auto put=[](auto& buffer,std::size_t offset,const auto& value) {
        std::memcpy(buffer.data()+offset,&value,sizeof value);
    };
    alignas(16) std::array<std::byte,0x3B0> ref{};
    alignas(16) std::array<std::byte,0x50> anim{};
    put(ref,0,visualTable);
    put(ref,0x28,0xFF001122u);
    put(ref,0x170,f.playerHandle);
    put(ref,0x224,distance);
    put(ref,0x388,anim.data());
    put(anim,0,&root);
    put(anim,0x10,origin);
    put(anim,0x20,Vec{0,1,0});
    put(anim,0x34,.2f);
    put(anim,0x3C,distance);
    const auto setup=[&](bool expectedUpdate) {
        const auto before=scaleCalls;
        const auto refCopy=ref;
        const auto animationCopy=anim;
        const auto initial=root.local;
        check(near(onStart(ref.data(),&root),1.625f) && scaleCalls==before+1,
              "trail scale forwarded once with native return");
        check(ref==refCopy && anim==animationCopy,
              "trail modifies only owned visuals and leaves reference and animation unchanged");
        if (expectedUpdate)
            check(closePoint(readPose(root.local).position,expected),"trail starts at the displayed socket");
        else
            check(!std::memcmp(&initial,&root.local,sizeof initial),"trail pass-through is byte exact");
    };
    setup(true);
    const auto pose=readPose(root.local);
    check(pose.valid() && closePoint(pose.position,expected) && near(pose.scale,raw.scale) &&
          near(root.local.rotate.entry[1].w,8.f) && closePoint(pose.forward,(endpoint-expected).unit()),
          "third-person display follows the lifted socket and retains native far point");

    // Mirror the paired native transform constructor and trailing XYZ copy.
    alignas(16) std::array<std::byte,0x500> pair{};
    RE::NiTransform particle{};
    particle.translate=origin;
    particle.rotate.entry[1]={0,0,-1,8};
    particle.rotate.entry[2]={0,1,0,9};
    const auto packet=[&](bool expectedUpdate) {
        const auto before=copyCalls;
        auto* dst=pair.data()+0x4C0;
        check(onPacket(dst,pair.data())==dst && copyCalls==before+1,
              "native particle copy invoked once and result preserved");
        std::memcpy(dst+0x30,pair.data()+0x30,16);
        const auto out=loadAt<RE::NiTransform>(dst,0);
        const auto p=readPose(out);
        check(p.valid() &&
              closePoint(p.position,expectedUpdate ? expected : origin) &&
              closePoint(p.up,expectedUpdate ? pose.forward : Vec{0,1,0}) &&
              near(out.rotate.entry[2].w,9.f) && near(out.scale,particle.scale),
              "particle and model align once with untouched padding");
    };
    put(pair,0,particle);
    put(pair,0x4B8,&other);
    packet(false);
    put(pair,0x4B8,ref.data());
    packet(true);
    packet(true);
    const auto first=readPose(loadAt<RE::NiTransform>(pair.data()+0x4C0,0));
    // The layer loop can reuse the corrected XYZ with different transverse
    // axes. The native source basis must survive the first copy intact.
    check(!std::memcmp(pair.data(),&particle,0x30),"first particle keeps original source basis");
    auto second=loadAt<RE::NiTransform>(pair.data(),0);
    second.rotate.entry[0]={0,0,1,11};
    second.rotate.entry[1]={1,0,0,12};
    put(pair,0,second);
    packet(true);
    const auto secondOut=loadAt<RE::NiTransform>(pair.data()+0x4C0,0);
    const auto axes=readPose(secondOut);
    check(closePoint(axes.right,first.forward*(-1.f)) && closePoint(axes.forward,first.right) &&
          secondOut.rotate.entry[0].w==11 && secondOut.rotate.entry[1].w==12 &&
          !std::memcmp(pair.data(),&second,sizeof second),"each layer keeps its twist and shared start");
    put(pair,0,particle);
    auto foreign=f;
    foreign.body=&other;
    published.publish(foreign);
    packet(false);
    published.publish(f);

    ref[0x3A4]=std::byte{1};
    const auto animationCopy=anim;
    const auto refCopy=ref;
    for (int i=0;i<=10;++i) {
        const float t=float(i)/10.f;
        root.local.translate=origin+Vec{0,distance*t,0};
        const auto before=scaleCalls;
        check(near(onFollow(ref.data(),&root),1.625f) && scaleCalls==before+1 &&
              closePoint(root.local.translate,expected*(1.f-t)+endpoint*t) &&
              refCopy==ref && animationCopy==anim,
              "visual interpolation converges to original endpoint without resetting progress");
    }
    root.local=raw;
    setup(false);
    canRefresh=true;
    setup(true);
    root.local=raw;
    ref[0x3A4]=std::byte{2};
    setup(false);
    ref[0x3A4]=std::byte{1};
    canRefresh=false;
    anim[0x48]=std::byte{1};
    onFollow(ref.data(),&root);
    check(!std::memcmp(&root.local,&raw,sizeof raw),"projected animation stays native");
    const auto projectOffset=[](void* out,const Vec* value)->void* {
        const auto v=*value+Vec{2,-3,1};
        const float point[]{v.x,v.y,v.z,1};
        std::memcpy(out,point,sizeof point);
        return out;
    };
    project=projectOffset;
    onFollow(ref.data(),&root);
    check(!std::memcmp(&root.local,&raw,sizeof raw),"mismatched projected origin stays native");
    put(anim,0x10,origin-Vec{2,-3,1});
    const auto projectedCopy=anim;
    for (int i=0;i<=10;++i) {
        const auto t=i*.1f;
        root.local.translate=origin+Vec{0,t*distance,0};
        onFollow(ref.data(),&root);
        check(closePoint(root.local.translate,expected*(1.f-t)+endpoint*t) && projectedCopy==anim,
              "projected visual interpolation has one correction and the same endpoint");
    }
    root.local=raw;
    ++f.generation;
    published.publish(f);
    onFollow(ref.data(),&root);
    check(!std::memcmp(&root.local,&raw,sizeof raw),"previous session display is rejected");
    --f.generation;
    published.publish(f);
    project=nullptr;
    put(anim,0x10,origin);
    anim[0x48]=std::byte{};
    put(anim,0,&other);
    onFollow(ref.data(),&root);
    put(anim,0,&root);
    check(!std::memcmp(&root.local,&raw,sizeof raw),
          "unrelated animation stays native");
    ref[0x3A4]=std::byte{};
    put(ref,0x170,f.playerHandle+1);
    setup(false);
    put(ref,0x170,f.playerHandle);
    put(ref,0,std::uintptr_t{333});
    setup(false);
    put(ref,0,visualTable);
    put(ref,0x224,std::numeric_limits<float>::quiet_NaN());
    setup(false);
    put(ref,0x224,0.f);
    setup(false);
    put(ref,0x3A0,distance/1.625f);
    setup(true);
    check(closePoint(readPose(root.local).forward,pose.forward),
          "finite visual cap is used when the native effect has no impact");
    root.local=raw;
    put(ref,0x224,distance);
    int collision{};
    root.collisionObject.ptr=&collision;
    setup(false);
    root.collisionObject.ptr=nullptr;
    root.local.translate.z=12;
    setup(false);
    root.local=raw;
    f.third=false;
    published.publish(f);
    setup(false);
    f.third=true;
    f.time-=std::chrono::seconds(1);
    published.publish(f);
    setup(false);
    published.publish({});
    setup(false);

    // At a close contact a lifted origin can be level with the far point
    // or beyond it. Exercise both vertical poles and inverted player views.
    auto contact=f;
    contact.time=Clock::now();
    contact.view=turnView({},0,0,pi);
    for (const float sign : {-1.f,1.f}) {
        auto model=Pose{{1,0,0},{0,0,sign},{0,-sign,0},contact.pivot()};
        contact.lift=model.forward*.25f;
        check(!segment(contact,model,.25f),"coincident display endpoints stay native");
        for (const float side : {0.f,.000002f,.25f}) {
            contact.lift=model.forward*.25f+Vec{side,0,0};
            const auto s=segment(contact,model,.125f);
            auto out=model;
            if (s) s->turn(out);
            check(s && out.valid() && closePoint(out.forward,(model.forward*.125f-contact.lift).unit(),.00001f),
                  "half-turn and near-opposite display axes stay orthonormal");
        }
        const auto across=segment(contact,model,.25f);
        check(across && closePoint(across->corrected,{-1,0,0}),"sideways contact preserves the far point");
    }
    for (float pitch : {pi/2,-pi/2,pi/2-.0002f,-pi/2+.0002f}) {
        auto model=turnView({},0,pitch,0);
        model.position=contact.pivot()+Vec{.2f,.3f,.42f};
        contact.lift={};
        published.publish(contact);
        writePose(root.local,model);
        onStart(ref.data(),&root);
        const auto rendered=readPose(root.local);
        auto layer=particle;
        const auto x=model.forward.cross({0,1,0}).unit();
        Pose basis{x,model.forward.cross(x),model.forward,model.position};
        writePose(layer,basis);
        put(pair,0,layer);
        auto* const dst=pair.data()+0x4C0;
        onPacket(dst,pair.data());
        std::memcpy(dst+0x30,pair.data()+0x30,16);
        const auto out=readPose(loadAt<RE::NiTransform>(dst,0));
        check(out.valid() && !closePoint(out.position,model.position) &&
              closePoint(out.position,rendered.position) && closePoint(out.up,rendered.forward),
              "vertical particle built from the native helper agrees with the inverted display");
        basis.forward=basis.right;
        writePose(layer,basis);
        put(pair,0,layer);
        onPacket(dst,pair.data());
        check(!std::memcmp(dst,&layer,0x30) && !std::memcmp(pair.data(),&layer,sizeof layer),
              "malformed particle axes pass through without moving the source");
    }

    // The engine can refresh a display with a new raw transform on
    // every tick. Combine refresh, particle copies and projected follow
    // over a full loop, with the same player and model identity.
    canRefresh=true;
    project=projectOffset;
    ref[0x3A4]=std::byte{1};
    anim[0x48]=std::byte{1};
    for (int i=0;i<=360;++i) {
        const float pitch=i*degrees;
        auto scene=turnView({},0,pitch,0);
        auto state=f;
        state.scene=scene;
        state.view=turnView(scene,0,0,pitch+.55f);
        state.time=Clock::now();
        published.publish(state);
        const Vec arm{.3f,.61f,.4f};
        scene.position=state.pivot()+scene.world(arm);
        const auto socket=state.pivot()+state.lift+state.view.world(arm);
        const auto farPoint=scene.position+scene.forward*distance;
        writePose(root.local,scene);
        onStart(ref.data(),&root);
        const auto model=readPose(root.local);
        check(model.valid() && closePoint(model.position,socket) &&
              closePoint(model.forward,(farPoint-socket).unit()),
              "refreshed display starts at the rotated player and keeps native contact");
        auto layer=particle;
        writePose(layer,Pose{scene.right,scene.up*(-1.f),scene.forward,scene.position});
        put(pair,0,layer);
        const auto copy=onPacket(pair.data()+0x4C0,pair.data());
        const auto output=readPose(loadAt<RE::NiTransform>(copy,0));
        check(closePoint(output.up,model.forward) && closePoint(loadAt<Vec>(pair.data(),0x30),socket),
              "particle shares refreshed model during a complete loop");
        put(anim,0x10,scene.position-Vec{2,-3,1});
        put(anim,0x20,scene.forward);
        for (float t : {0.f,.3f,1.f}) {
            root.local.translate=scene.position+scene.forward*(distance*t);
            onFollow(ref.data(),&root);
            check(closePoint(root.local.translate,socket*(1.f-t)+farPoint*t),
                  "projected interpolation joins the displayed origin to the same native contact");
        }
    }
    canRefresh=false;
    project=nullptr;

    // Same socket observed after a moving ship's translated/rotated rebase.
    f.renderBasis=turnView({},.8f,-.5f,.2f);
    f.renderBasis->position={-37,93,18};
    for (int i=-32;i<=32;++i) {
        f.time=Clock::now();
        f.view=turnView({},i*.03f,i*.127f,i*pi/16.f);
        const auto p=mapPose(f.scene,*f.renderBasis,readPose(raw));
        const auto a=segment(f,p,distance);
        const auto b=segment(f,readPose(raw),distance);
        check(a && b && closePoint(p.position+a->shift,
              mapPoint(f.scene,*f.renderBasis,origin+b->shift)) &&
              closePoint(a->corrected,f.renderBasis->world(b->corrected)),
              "scene and EVA draw-space effects agree through rolls and pitch");
    }
    pending={};
    visualTable=table;
    originalScale=scaleFn;
    originalCopy=copyFn;
    published.publish(frame);
}
