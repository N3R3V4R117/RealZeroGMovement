#include "save_store.hpp"

#include <fstream>
#include <iostream>
#include <iterator>
#include <stdexcept>

namespace fs=std::filesystem;
namespace store=rzg::storage;

namespace {
unsigned checks{};
void check(bool condition,const char* label) {
    if (!condition) throw std::runtime_error(label);
    ++checks;
}
void put(const fs::path& file,const std::string& bytes) {
    std::ofstream out(file,std::ios::binary|std::ios::trunc);
    out.write(bytes.data(),static_cast<std::streamsize>(bytes.size()));
    out.close();
    if (!out) throw std::runtime_error("could not write fixture");
}
std::string get(const fs::path& file) {
    std::ifstream in(file,std::ios::binary);
    return {std::istreambuf_iterator<char>{in},std::istreambuf_iterator<char>{}};
}
std::uint64_t written(const fs::path& path) {
    WIN32_FILE_ATTRIBUTE_DATA info{};
    if (!GetFileAttributesExW(path.c_str(),GetFileExInfoStandard,&info))
        throw std::runtime_error("missing file time");
    return (std::uint64_t{info.ftLastWriteTime.dwHighDateTime}<<32)|info.ftLastWriteTime.dwLowDateTime;
}
}

int main() try {
    std::array<wchar_t,32768> app{};
    const auto length=GetModuleFileNameW(nullptr,app.data(),static_cast<DWORD>(app.size()));
    check(length && length<app.size(),"test executable path");
    const auto folder=fs::path(app.data()).parent_path()/
        (L"mock saves \u03b1 "+std::to_wstring(GetCurrentProcessId())+L"-"+std::to_wstring(GetTickCount64()));
    check(fs::create_directory(folder),"create unique synthetic fixture");
    const auto game=folder/L"Save1_player.sfs";
    const auto other=folder/L"QuickSave2.SFS";
    const auto otherType=folder/L"Save1_player.tmp";
    const auto companions=folder/L"RealZeroGMovement";
    const auto first=companions/L"92599671dd44b71fb7ae9021364b6499f5c267e936507d88000883c6f97d48bd.rzg";
    const auto second=companions/L"89b20f8c614d934d2497f4df25baaea01979b1f0811e51cd8a984a870448b99b.rzg";
    const std::string shortSave="BCPS"+std::string(60,'X');
    const std::string large="BCPS"+std::string(140000,'Z');
    store::Bytes a{},b{};
    a.fill(0xA5);
    b.fill(0x5A);
    const auto reject=[&](const fs::path& path) {
        check(!store::save(path,a) && !store::load(path),"invalid or unavailable save was accepted");
    };
    reject(game);
    put(game,"BCPS");
    reject(game);
    put(game,std::string(128,'A'));
    reject(game);
    put(game,shortSave);
    put(otherType,shortSave);
    reject(otherType);
    reject(game.filename());
    reject(folder/L"."/game.filename());
    reject(folder/L"missing"/L".."/game.filename());
    reject(fs::path(game.native()+L":other.sfs"));
    reject(fs::path(game.native()+std::wstring(1,L'\0')+L"hidden.sfs"));
    check(!store::load(game) && !fs::exists(companions),"read created a companion folder");
    const auto timestamp=written(game);
    check(!store::save(game,a,timestamp+1) && !fs::exists(companions),"older save accepted");
    HANDLE writer=CreateFileW(game.c_str(),GENERIC_WRITE,FILE_SHARE_READ|FILE_SHARE_WRITE,
        nullptr,OPEN_EXISTING,FILE_ATTRIBUTE_NORMAL,nullptr);
    check(writer!=INVALID_HANDLE_VALUE,"open simulated save writer");
    reject(game);
    CloseHandle(writer);
    put(companions,"prior user file");
    reject(game);
    check(get(companions)=="prior user file","conflicting file overwritten");
    fs::remove(companions);
    check(store::save(game,a,timestamp),"exact timestamp accepted");
    check(fs::exists(first) && get(first)==std::string(128,static_cast<char>(0xA5)),
          "SHA256 name and exact byte layout");
    check(store::load(game)==a,"read matching companion");
    check(store::save(game,a),"retry identical publication");
    check(!store::save(game,b) && store::load(game)==a,"conflicting snapshot rejected");
    check(written(game)==timestamp && get(game)==shortSave,"native save modified");
    put(other,shortSave);
    check(store::load(other)==a,"identical native bytes have identical identity");
    put(other,large);
    check(!store::load(other),"changed bytes matched stale companion");
    check(store::save(other,b) && store::load(other)==b && fs::is_regular_file(second),
          "multi-block digest and uppercase extension");
    auto changed=large;
    changed.back()='Y';
    put(other,changed);
    check(!store::load(other),"save tail omitted from digest");
    put(other,large);
    check(store::load(other)==b && store::load(game)==a,"separate per-save data");
    put(first,"truncated");
    reject(game);
    check(get(first)=="truncated","damaged record replaced");
    put(first,std::string(129,'x'));
    reject(game);
    check(fs::file_size(first)==129,"oversized record replaced");
    check(std::distance(fs::directory_iterator(companions),fs::directory_iterator{})==2,
          "temporary file leaked");
    for (const auto& path : {first,second,companions,game,other,otherType,folder})
        if (!fs::remove(path)) throw std::runtime_error("fixture cleanup");
    std::cout<<"Save store checks passed: "<<checks<<'\n';
} catch (const std::exception& error) {
    std::cerr<<"FAIL "<<error.what()<<'\n';
    return 1;
}
