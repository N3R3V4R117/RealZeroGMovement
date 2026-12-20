#pragma once

#include "flight.hpp"
#include <array>
#include <cstring>
#include <string>
#include <string_view>

namespace rzg::checkpoint {
struct Record {
    std::uint32_t cell{};
    Vec position{};
    Pose view{};
    bool third{};
    FlightMode mode{};
};
using Bytes=std::array<std::uint8_t,128>;

inline bool validPoint(Vec v) {
    return v.finite() && std::max({std::abs(v.x),std::abs(v.y),std::abs(v.z)})<10000000.f;
}

inline bool validMode(const FlightMode& mode) {
    if (!mode.normalMode) return mode.normalPitch==0.f;
    return mode.normalPitch>=FlightMode::minPitch-1.e-6f &&
           mode.normalPitch<=FlightMode::maxPitch+1.e-6f;
}

inline std::uint32_t checksum(const Bytes& bytes) {
    std::uint32_t value=2166136261u;
    for (std::size_t i=0;i<124;++i) value=(value^bytes[i])*16777619u;
    return value;
}

// Fixed little-endian fields for the supported x64 runtime. Never save
// pointers, animation state, engine structs, input or velocity.
inline std::optional<Bytes> encode(const Record& record) {
    if (!record.cell || !record.view.valid() || !validPoint(record.position) || !validMode(record.mode))
        return {};
    static_assert(sizeof(Vec)==12 && std::is_trivially_copyable_v<Vec>);
    Bytes data{};
    const auto put=[&](std::size_t i,const auto& value) {
        std::memcpy(data.data()+i,&value,sizeof value);
    };
    put(0,0x36475A52u); // RZG6
    put(4,1u);
    put(8,record.cell);
    put(12,std::uint32_t(record.third));
    put(16,record.position);
    put(28,record.view.right);
    put(40,record.view.forward);
    put(52,record.view.up);
    // Earlier RZG6 writers zeroed these fields and readers ignore them.
    // Pitch is relative to the chosen horizon, even at a vertical pole.
    put(64,std::uint32_t(record.mode.normalMode));
    put(68,record.mode.normalPitch);
    put(124,checksum(data));
    return data;
}
inline std::optional<Record> decode(const Bytes& data) {
    const auto word=[&](std::size_t i) {
        std::uint32_t v;
        std::memcpy(&v,data.data()+i,4);
        return v;
    };
    if (word(0)!=0x36475A52u || word(4)!=1 || !word(8) || word(12)>1 ||
        word(64)>1 || word(72)>1 || word(124)!=checksum(data)) return {};
    Record r{};
    r.cell=word(8);
    r.third=word(12)!=0;
    std::memcpy(&r.position,data.data()+16,12);
    std::memcpy(&r.view.right,data.data()+28,12);
    std::memcpy(&r.view.forward,data.data()+40,12);
    std::memcpy(&r.view.up,data.data()+52,12);
    r.mode.normalMode=word(64)!=0;
    std::memcpy(&r.mode.normalPitch,data.data()+68,4);
    // 1.1.14 centered saves used normal controls with zero local pitch.
    // Keep their saved view as the locked horizon. New saves leave byte 72 reserved.
    if (word(72) && (!r.mode.normalMode || r.mode.normalPitch!=0.f)) return {};
    if (!r.view.valid() || !validPoint(r.position) || !validMode(r.mode)) return {};
    return r;
}

inline std::optional<std::string> basename(std::string_view name) {
    if (name.ends_with(".sfs") || name.ends_with(".SFS")) name.remove_suffix(4);
    if (name.empty() || name.size()>240) return {};
    for (const char c : name)
        if (!((c>='A' && c<='Z') || (c>='a' && c<='z') || (c>='0' && c<='9') ||
              c=='_' || c=='-')) return {};
    return std::string(name)+".sfs";
}

inline bool saveOp(unsigned op) { return op==1 || op==3 || op==5 || op==7 || op==8; }
inline bool loadOp(unsigned op) { return op==2 || op==4 || op==6 || op==11; }

enum class Action { reject, view, positionAndView };
inline Action plan(const Record& r,std::uint32_t cell,Vec actual) {
    if (!r.cell || !cell || !r.view.valid() || !validPoint(r.position) || !validPoint(actual) ||
        !validMode(r.mode)) return Action::reject;
    const auto delta=r.position-actual;
    const float d2=delta.dot(delta);
    const auto temporary=[](std::uint32_t id){return (id>>24)==0xff;};
    // A new dynamic ship cell can have a different ID after reconstruction.
    // Only accept a near-identical local pose and leave placement to the ship.
    if (r.cell!=cell)
        return temporary(r.cell) && temporary(cell) && d2<=.25f ? Action::view : Action::reject;
    if (d2<=.000025f) return Action::view;
    // Never relocate across an unexplained scene change. In a dynamic cell
    // a large discrepancy may mean the ship is still being reconstructed.
    if (d2>(temporary(cell) ? 4.f : 1024.f)) return Action::reject;
    return Action::positionAndView;
}
}
