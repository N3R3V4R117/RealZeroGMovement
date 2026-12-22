#pragma once
#include <cstdint>
#include <cstring>
#include <span>

namespace rzg::command {
inline constexpr char name[]="RZGToggle";
inline constexpr unsigned index=0x1B5-0x100;
inline constexpr unsigned consoleCount=0x249, scriptCount=0x3CA;
inline constexpr std::uintptr_t commandsRva=0x5EB1050,scriptsRva=0x5EBD9C0;

// The 1.16.244 parser searches both live tables, scripts first. Its actual
// bounds differ from the older counts in this CommonLibSF snapshot.
template<class Record>
const char* bind(std::span<Record> commands,std::span<Record> scripts,
                 const char* unused,const char* empty,std::uintptr_t compiler,
                 typename Record::ExecuteFunction_t handler,const Record** occupied=nullptr) {
    if (occupied) *occupied=nullptr;
    if (commands.size()!=consoleCount || scripts.size()!=scriptCount)
        return "RZGToggle unavailable. Unexpected console table size.";
    const auto matches=[](const char* s) { return s && _stricmp(s,name)==0; };
    for (auto table : {scripts,commands})
        for (const auto& c : table)
            if (matches(c.functionName) || matches(c.shortName)) {
                if (occupied) *occupied=&c;
                return "Another command uses RZGToggle. Existing commands left unchanged.";
            }
    auto& slot=commands[index];
    // +38 selects the callback ABI (one byte). +40 is the vanilla parser.
    if (slot.output!=0x1B5 || slot.functionName!=unused || slot.helpString!=unused ||
        slot.shortName!=empty || slot.referenceFunction || slot.numParams || slot.params ||
        slot.executeFunction || *reinterpret_cast<const unsigned char*>(&slot.compileFunction)!=0 ||
        reinterpret_cast<std::uintptr_t>(slot.conditionFunction)!=compiler ||
        std::strcmp(unused,"<unused>") || *empty) {
        if (occupied) *occupied=&slot;
        return "RZGToggle unavailable. The reserved console entry is already in use or changed.";
    }
    slot.helpString="Switch Real Zero G Movement between free rotation and locked-angle strafing.";
    slot.executeFunction=handler;
    slot.functionName=name;
    return nullptr;
}
}
