#pragma once
#include <cstdint>
#include <cstring>
#include <initializer_list>

namespace rzg::hooks {
using Address=std::uintptr_t;
using Bytes=std::initializer_list<std::uint8_t>;

// Only for dispatch slots with the same live arguments and return type.
// Never use a predecessor for private geometry, bounds or scratch packets.
template<class Retain,class Jump>
Address predecessor(Address observed, Address native, Address ours, Retain retain, Jump jump) {
    if (!observed || observed==ours) return 0;
    if (observed==native || retain(observed)) return observed;
    // A single unconditional stub may route input to a resident plugin.
    // Capture only the retained image function, never the private page.
    const auto target=jump(observed);
    if (!target || target==ours || target==native || target==observed) return 0;
    return retain(target) ? target : 0;
}

template<class ReadJump>
bool unchanged(Address observed,Address captured,ReadJump read) {
    return observed && captured && (captured==observed || read(observed)==captured);
}

// CommonLib returns the previous destination *after* writing. Check the
// live opcode and complete destination before giving it a call or jump.
template<class Write>
bool redirect(Address site,std::uint8_t opcode,Address original,Write write) {
    const auto* p=reinterpret_cast<const std::uint8_t*>(site);
    if (*p!=opcode) return false;
    std::int32_t delta{};
    std::memcpy(&delta,p+1,sizeof delta);
    if (site+5+delta!=original) return false;
    return write()==original && *p==opcode && std::memcmp(p+1,&delta,sizeof delta)!=0;
}

// The two assembly bridges replace comparisons, never another call.
template<class Write>
bool compare(Address site,Bytes expected,Write write) {
    const auto* p=reinterpret_cast<const std::uint8_t*>(site);
    if (expected.size()!=5 || *expected.begin()==0xE8 || std::memcmp(p,expected.begin(),5)) return false;
    write();
    return *p==0xE8;
}

inline constexpr Address sweeps[]{0x1E98AA2,0x1E98B92,0x1E98CC8,0x1E98D34};
inline constexpr Address endpoint=0x1E99111;

enum class Collision { native, sweepsOnly, complete };
template<class Wrap,class Compare>
Collision installCollision(bool safeSweeps,bool safeEndpoint,Wrap wrap,Compare compareAt) {
    // Partial installations stay pass-through. The caller publishes the
    // live state resolver only once all four sweeps have succeeded.
    if (!safeSweeps) return Collision::native;
    for (const auto site:sweeps)
        if (!wrap(site)) return Collision::native;
    if (!safeEndpoint || !compareAt(endpoint,Bytes{0x41,0x83,0x7E,0x50,0x06}))
        return Collision::sweepsOnly;
    return Collision::complete;
}
}
