#pragma once
#include "../include/RealZeroGMovement/GeometryHooksV1.h"

namespace rzg::geometry {
namespace api=RZG::GeometryV1;

// Query only the two verified vtable entries. No game objects, movement
// state, mutable pointers into plugin storage or scene calls cross the ABI.
template<class Read>
api::Word report(api::Word bytes, api::Snapshot* out, api::Address game, api::Address provider,
                 api::Address world, api::Address bounds, api::Address updateWorld,
                 api::Address submitBounds, Read read) noexcept {
    if (!out || bytes!=sizeof(*out) || !game || !provider || !world || !bounds ||
        game==provider || world==bounds || updateWorld!=game+api::worldNative ||
        submitBounds!=game+api::boundsNative) return 0;
    api::Address w{},b{};
    if (!read(game+api::worldSlot,w) || w!=world ||
        !read(game+api::boundsSlot,b) || b!=bounds) return 0;
    *out={api::signature,api::version,sizeof(*out),api::steam116244,api::required,0,
          game,provider,{game+api::worldSlot,w,updateWorld},{game+api::boundsSlot,b,submitBounds}};
    return 1;
}
}
