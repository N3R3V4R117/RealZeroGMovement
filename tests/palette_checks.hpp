#pragma once

// Keep the native offsets in these doubles. The renderer can consume the
// pointer array only during this call, so capture results inside the stub.
struct TestSkin {
    std::byte pad[0x20]{};
    PaletteInputs input{};
    void* boneData{};
    RE::NiAVObject* root{};
};
struct TestGeometry {
    std::byte pad[0x1B0]{};
    TestSkin* skin{};
};
struct TestPacket {
    void* center{};
    unsigned* index{};
    void* inverseRoot{};
    TestGeometry* geometry{};
    void* output{};
};
static_assert(offsetof(TestSkin,input)==0x20 && offsetof(TestSkin,root)==0x38);
static_assert(offsetof(TestGeometry,skin)==0x1B0 && offsetof(TestPacket,geometry)==0x18);

struct SkinTest {
    RE::NiTransform head, foot, gotHead{}, gotFoot{};
    const void* inputs[3]{&head, nullptr, &foot};
    TestSkin skin{};
    TestGeometry geometry{};
    Vec offset{};
    std::array<std::byte,0x60-sizeof(Vec)> gap{};
    TestPacket packet{};
    Vec seen{};
    unsigned calls{};
    bool expectPrivate{}, nest{};

    explicit SkinTest(RE::NiAVObject* owner) {
        skin.root=owner;
        skin.input={3, 222, inputs};
        geometry.skin=&skin;
        packet.geometry=&geometry;
        head.translate={0,.25f,1.72f};
        foot.translate={.1f,-.25f,.12f};
        foot.scale=.75f;
    }

    void submit(bool rotated);
    void exercise(RE::NiAVObject& body, RE::NiAVObject& other, RE::NiAVObject& camera);
};
static_assert(offsetof(SkinTest,packet)-offsetof(SkinTest,offset)==0x60);
SkinTest* active{};
std::uint32_t nativePalette(const void* table, void* packet) {
    auto& s = *active;
    ++s.calls;
    check(&s.packet==packet, "native packet address preserved");
    s.seen=s.offset;
    check((table!=&s.skin.input)==s.expectPrivate, "expected skin input identity");
    if (!s.expectPrivate) return 57;
    const auto data=loadAt<PaletteInputs>(table,0);
    check(data.count==3 && data.reserved==222 && data.worlds!=s.inputs &&
          data.worlds[0]!=&s.head && !data.worlds[1] && data.worlds[2]!=&s.foot, "private sparse bone list");
    if (s.nest) {
        s.nest=false;
        s.expectPrivate=false;
        check(onPalette(&s.skin.input, &s.packet)==57,"reentry forwarded");
        s.expectPrivate=true;
    }
    s.gotHead=loadAt<RE::NiTransform>(data.worlds[0],0);
    s.gotFoot=loadAt<RE::NiTransform>(data.worlds[2],0);
    return 57;
}
void SkinTest::submit(bool rotated) {
    active=this;
    expectPrivate=rotated;
    const auto before=calls;
    const unsigned expected=nest ? 2u : 1u;
    const auto original=skin.input;
    const auto h=head, f=foot;
    const auto result=onPalette(&skin.input, &packet);
    check(result==57 && calls==before+expected, "single native call and return preserved");
    check(std::memcmp(&skin.input,&original,sizeof original)==0 && std::memcmp(&head,&h,sizeof h)==0 &&
          std::memcmp(&foot,&f,sizeof f)==0, "live palette and bones untouched");
}
void SkinTest::exercise(RE::NiAVObject& body, RE::NiAVObject& other, RE::NiAVObject& camera) {
    auto frame=published.snapshot();
    const auto saved=frame;
    frame.playerPosition.reset();
    published.publish(frame);
    const auto before=body.world;
    const auto oldHead=head, oldFoot=foot;
    nest=true;
    submit(true);
    check(near(gotHead.translate.x,.8f) && near(gotHead.translate.y,.25f) && near(gotHead.translate.z,.92f),
          "head rotated a quarter turn around torso");
    check(near(gotFoot.translate.x,-.8f) && near(gotFoot.translate.y,-.25f) && near(gotFoot.translate.z,.82f),
          "foot rotated about the same center");
    check(near(gotHead.rotate.entry[2].x, camera.world.rotate.entry[2].x) &&
          near(gotHead.rotate.entry[0].z, camera.world.rotate.entry[0].z) &&
          near(gotHead.rotate.entry[2].z, 0), "body upright on screen as room turns");
    check(gotFoot.scale==.75f && gotHead.rotate.entry[0].w==7 && gotFoot.rotate.entry[2].w==9, "scale and W lanes preserved");
    submit(true);
    check(near(gotHead.translate.x,.8f) && near(gotHead.rotate.entry[0].z,-1) &&
          !std::memcmp(&body.world,&before,sizeof before), "repeated frames neither drift nor double roll");
    skin.root=&other;
    submit(false);
    other.parent=&body;
    submit(false); // A direct child alone is insufficient to establish ownership.
    other.parent=nullptr;
    skin.root=&body;
    TestSkin unrelated;
    geometry.skin=&unrelated;
    submit(false);
    geometry.skin=&skin;
    frame.time-=std::chrono::seconds(1);
    published.publish(frame);
    submit(false);
    frame=saved;
    frame.view=turnView({},0,0,-pi/2);
    published.publish(frame);
    submit(true);
    check(near(gotHead.translate.x,-.8f) && near(gotHead.rotate.entry[0].z,1),"reverse bank");
    frame.view=turnView({},0,0,pi);
    published.publish(frame);
    submit(true);
    check(near(gotHead.translate.z,.12f) && near(gotFoot.translate.z,1.72f),"inverted hold");
    frame.view={};
    published.publish(frame);
    submit(false);
    // The actor pitch can be zero throughout a playtest. The view is the
    // authoritative pitch for an upright body when the camera is available.
    frame.view=turnView({},0,pi/2,0);
    published.publish(frame);
    submit(true);
    check(near(gotHead.translate.y,-.8f) && near(gotHead.translate.z,1.17f),"camera pitch follows torso pivot");
    options.flight.pitchBody=false;
    submit(false);
    options.flight.pitchBody=true;
    frame.view=turnView({},0,pi,0);
    published.publish(frame);
    submit(true);
    check(near(gotHead.translate.y,-.25f) && near(gotHead.translate.z,.12f),"body stays inverted over the pole");
    published.publish(saved);
    frame=saved;
    frame.playerPosition.reset();
    published.publish(frame);
    // Body faces -X, while the camera still looks along +Y. Bank about the
    // view, keeping the body's animated heading and scaled pivot.
    body.world.translate={90,-25,17};
    body.world.scale=1.5f;
    body.world.rotate.entry[0]={0,1,0,0};
    body.world.rotate.entry[1]={-1,0,0,0};
    head.translate={90,-25,19};
    head.rotate=body.world.rotate;
    submit(true);
    check(near(gotHead.translate.x,90.62f) && near(gotHead.translate.y,-25) &&
          near(gotHead.translate.z,18.38f) && near(gotHead.rotate.entry[2].x,1) &&
          near(gotHead.rotate.entry[0].y,1),"yawed body banks with the camera while strafing");
    frame=saved;
    frame.playerPosition.reset();
    frame.scene=turnView({},-pi/2,0,0);
    frame.view=turnView(frame.scene,0,0,pi/2);
    published.publish(frame);
    submit(true);
    check(near(gotHead.translate.x,90) && near(gotHead.translate.y,-24.38f) &&
          near(gotHead.translate.z,18.38f) && near(gotHead.rotate.entry[2].y,1),"camera and scaled body facing -X");
    published.publish(saved);
    body.world=before;
    head=oldHead;
    foot=oldFoot;
    body.world.scale=0;
    submit(false);
    body.world=before;
    skin.input.count=PaletteBuffer::limit+1;
    submit(false);
    skin.input.count=3;
    foot.translate.z=std::numeric_limits<float>::quiet_NaN();
    submit(false);
    foot=oldFoot;
    submit(true);

    // Model a separate head/hair mesh and a real stack packet. Live bones
    // stay upright. Both the palette builder and its caller must receive
    // the center of the rotated vertices relative to the same owner.
    const auto close=[](Vec a,Vec b){ const auto d=a-b; return d.dot(d)<1.e-8f; };
    frame=saved;
    frame.scene={};
    frame.third=true;
    frame.lift={0,0,.13f};
    const Vec origin{15,-21,8};
    frame.playerPosition=origin;
    setXYZ(body.world.translate,origin);
    packet.center=&offset;
    gap.fill(std::byte{0x3F});
    const auto sentinel=gap;
    head.translate=origin+Vec{.1f,.08f,1.7f};
    foot.translate=origin+Vec{-.05f,-.1f,1.5f};
    const auto nativeOffset=(head.translate+foot.translate)*.5f-origin;
    for (int i=-180; i<=180; i+=5) {
        frame.view=turnView({},0,0,static_cast<float>(i)*degrees);
        frame.time=Clock::now();
        published.publish(frame);
        offset=nativeOffset;
        submit(true);
        const auto expected=(gotHead.translate+gotFoot.translate)*.5f;
        check(close(origin+offset,expected) && close(seen,offset) &&
              gap==sentinel && packet.center==&offset,"instance and palette share new center and preserve adjacent data");
        const auto relative=gotHead.translate-seen-origin;
        check(close(origin+offset+relative,gotHead.translate),"recentering leaves displayed vertex position unchanged");
    }
    offset={.1f,.2f,.3f};
    submit(true);
    check(close(offset,{.1f,.2f,.3f}),"unrecognized native center is untouched");
    Vec elsewhere=nativeOffset;
    packet.center=&elsewhere;
    submit(true);
    check(close(elsewhere,nativeOffset),"ignore unrelated center storage");
    packet.center=&offset;
    offset=nativeOffset;
    skin.root=&other;
    submit(false);
    check(close(offset,nativeOffset),"no recentering for a different actor");
    skin.root=&body;
    frame.third=false;
    frame.arms=&body;
    frame.body=&other;
    published.publish(frame);
    submit(true);
    check(close(offset,nativeOffset),"first-person palette keeps its native center");
    packet.center=nullptr;
    body.world=before;
    head=oldHead;
    foot=oldFoot;
    published.publish(saved);

    // Three asymmetrical points change the extreme vertex after rotation.
    SkinExtent extent{};
    extent.include({3,0,4},true);
    extent.include({1,1,5},false);
    extent.include({0,2,9},false);
    check(close(extent.center(),{1.5f,1,6.5f}),"axis extremes rather than average of all bone positions");
}
