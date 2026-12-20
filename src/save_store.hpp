#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <Windows.h>
#include <bcrypt.h>
#include <array>
#include <cstdint>
#include <cstring>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

namespace rzg::storage {
using Bytes=std::array<std::uint8_t,128>;

namespace detail {
using Path=std::filesystem::path;
using Digest=std::array<std::uint8_t,32>;

struct File {
    HANDLE handle{INVALID_HANDLE_VALUE};
    explicit File(HANDLE h) : handle(h) {}
    File(const File&)=delete;
    File& operator=(const File&)=delete;
    ~File() { if (handle!=INVALID_HANDLE_VALUE) CloseHandle(handle); }
    bool regular(bool directory=false) const {
        BY_HANDLE_FILE_INFORMATION info{};
        return handle!=INVALID_HANDLE_VALUE && GetFileType(handle)==FILE_TYPE_DISK &&
            GetFileInformationByHandle(handle,&info) &&
            !(info.dwFileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) &&
            !!(info.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)==directory;
    }
};

// The caller supplies a trusted save directory and one exact game filename.
// Reject device paths, alternate streams, ambiguous components and traversal.
inline bool validPath(const Path& path) {
    const auto& name=path.native();
    if (!path.is_absolute() || name.size()<7 || name[1]!=L':' ||
        name.find(L':',2)!=std::wstring::npos || name.find(L'\0')!=std::wstring::npos ||
        _wcsicmp(path.extension().c_str(),L".sfs")!=0) return false;
    for (const auto& item : path.relative_path()) {
        const auto& s=item.native();
        if (s.empty() || s.back()==L'.' || s.back()==L' ' ||
            s.find_first_of(L"<>\"|?*")!=std::wstring::npos) return false;
        for (const auto c : s) if (c<L' ') return false;
    }
    return true;
}

inline File directory(const Path& path) {
    return File{CreateFileW(path.c_str(),FILE_READ_ATTRIBUTES,FILE_SHARE_READ|FILE_SHARE_WRITE,
        nullptr,OPEN_EXISTING,FILE_FLAG_BACKUP_SEMANTICS|FILE_FLAG_OPEN_REPARSE_POINT,nullptr)};
}

inline File openRead(const Path& path) {
    return File{CreateFileW(path.c_str(),GENERIC_READ,FILE_SHARE_READ,nullptr,OPEN_EXISTING,
        FILE_FLAG_SEQUENTIAL_SCAN|FILE_FLAG_OPEN_REPARSE_POINT,nullptr)};
}

template<std::size_t N>
inline std::wstring hex(const std::array<std::uint8_t,N>& bytes) {
    constexpr wchar_t digits[]=L"0123456789abcdef";
    std::wstring result;
    result.reserve(2*N);
    for (const auto b : bytes) {
        result+=digits[b>>4];
        result+=digits[b&15];
    }
    return result;
}

inline std::optional<Digest> digest(const File& source,std::uint64_t earliest) {
    LARGE_INTEGER size{};
    FILETIME written{};
    if (!source.regular() || !GetFileSizeEx(source.handle,&size) ||
        size.QuadPart<64 || size.QuadPart>1024ll*1024*1024 ||
        !GetFileTime(source.handle,nullptr,nullptr,&written) ||
        ((std::uint64_t{written.dwHighDateTime}<<32)|written.dwLowDateTime)<earliest)
        return {};

    struct Sha256 {
        BCRYPT_ALG_HANDLE algorithm{};
        BCRYPT_HASH_HANDLE hash{};
        ~Sha256() {
            if (hash) BCryptDestroyHash(hash);
            if (algorithm) BCryptCloseAlgorithmProvider(algorithm,0);
        }
    } sha;
    if (BCryptOpenAlgorithmProvider(&sha.algorithm,BCRYPT_SHA256_ALGORITHM,nullptr,0)<0 ||
        BCryptCreateHash(sha.algorithm,&sha.hash,nullptr,0,nullptr,0,0)<0) return {};
    constexpr DWORD block=65536;
    auto buffer=std::make_unique<UCHAR[]>(block);
    auto remaining=size.QuadPart;
    while (remaining>0) {
        DWORD count{};
        if (!ReadFile(source.handle,buffer.get(),block,&count,nullptr) ||
            !count || count>remaining) return {};
        if (remaining==size.QuadPart && (count<4 || std::memcmp(buffer.get(),"BCPS",4))) return {};
        if (BCryptHashData(sha.hash,buffer.get(),count,0)<0) return {};
        remaining-=count;
    }
    Digest id{};
    if (BCryptFinishHash(sha.hash,id.data(),static_cast<ULONG>(id.size()),0)<0) return {};
    return id;
}

inline bool busy(DWORD error) {
    return error==ERROR_SHARING_VIOLATION || error==ERROR_LOCK_VIOLATION;
}

inline std::optional<Bytes> readRecord(const Path& path,bool* retry=nullptr) {
    const auto file=openRead(path);
    if (retry && file.handle==INVALID_HANDLE_VALUE) *retry=busy(GetLastError());
    LARGE_INTEGER size{};
    Bytes result{};
    DWORD count{};
    if (!file.regular() || !GetFileSizeEx(file.handle,&size) ||
        size.QuadPart!=static_cast<LONGLONG>(result.size()) ||
        !ReadFile(file.handle,result.data(),static_cast<DWORD>(result.size()),&count,nullptr) ||
        count!=result.size()) return {};
    return result;
}

inline bool publish(const Path& path,const Bytes& data) {
    if (const auto existing=readRecord(path)) return *existing==data;
    // Keep the temporary file exclusively open through the same-directory
    // rename. Both successful publication and failure cleanup refer to this
    // exact handle. Never replace a previous record, even in a writer race.
    const auto name=path.native();
    if (name.size()>=32767) return false;
    const auto bytes=static_cast<DWORD>(name.size()*sizeof(wchar_t));
    const auto capacity=static_cast<DWORD>(sizeof(FILE_RENAME_INFO))+bytes;
    auto memory=std::make_unique<std::byte[]>(capacity);
    auto* rename=std::construct_at(reinterpret_cast<FILE_RENAME_INFO*>(memory.get()));
    rename->ReplaceIfExists=FALSE;
    rename->FileNameLength=bytes;
    std::memcpy(rename->FileName,name.data(),bytes);
    std::array<std::uint8_t,16> nonce{};
    if (BCryptGenRandom(nullptr,nonce.data(),static_cast<ULONG>(nonce.size()),
                        BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0) return false;
    const auto temporary=path.parent_path()/(hex(nonce)+L".tmp");
    File file{CreateFileW(temporary.c_str(),GENERIC_WRITE|DELETE,0,nullptr,CREATE_NEW,
                          FILE_ATTRIBUTE_NORMAL,nullptr)};
    if (file.handle==INVALID_HANDLE_VALUE) return false;
    DWORD written{};
    if (WriteFile(file.handle,data.data(),static_cast<DWORD>(data.size()),&written,nullptr) &&
        written==data.size() && FlushFileBuffers(file.handle) &&
        SetFileInformationByHandle(file.handle,FileRenameInfo,rename,capacity)) return true;
    FILE_DISPOSITION_INFO discard{TRUE};
    SetFileInformationByHandle(file.handle,FileDispositionInfo,&discard,sizeof discard);
    return false;
}

// The game file stays open read-only with writers and deleters excluded
// until this exact digest's companion has been read or published.
inline std::optional<Bytes> access(const Path& exact,const Bytes* data,std::uint64_t earliest,
                                   bool* retry=nullptr) {
    if (!validPath(exact)) return {};
    const auto folder=exact.parent_path();
    const auto parent=directory(folder);
    if (!parent.regular(true)) return {};
    const auto source=openRead(exact);
    if (source.handle==INVALID_HANDLE_VALUE) {
        const auto error=GetLastError();
        if (retry) *retry=busy(error) || error==ERROR_FILE_NOT_FOUND;
        return {};
    }
    const auto id=digest(source,earliest);
    if (!id) return {};
    const auto store=folder/L"RealZeroGMovement";
    if (data && !CreateDirectoryW(store.c_str(),nullptr) && GetLastError()!=ERROR_ALREADY_EXISTS)
        return {};
    const auto guard=directory(store);
    if (!guard.regular(true)) return {};
    const auto path=store/(hex(*id)+L".rzg");
    if (!data) return readRecord(path,retry);
    if (!publish(path,*data)) return {};
    return *data;
}
}

inline bool save(const std::filesystem::path& exactSfs,const Bytes& data,
                 std::uint64_t earliestFiletime=0) noexcept {
    try { return detail::access(exactSfs,&data,earliestFiletime).has_value(); }
    catch (...) { return false; }
}

inline std::optional<Bytes> load(const std::filesystem::path& exactSfs,bool* retry=nullptr) noexcept {
    if (retry) *retry=false;
    try { return detail::access(exactSfs,nullptr,0,retry); }
    catch (...) { return {}; }
}

// Only for the SHA-256 already authenticated by Spacewalk against the
// selected game save. No manager filename or user-supplied path suffix.
inline std::optional<Bytes> loadAuthenticated(const std::filesystem::path& folder,
                                              const detail::Digest& digest) noexcept {
    try {
        if (!folder.is_absolute() || digest==detail::Digest{}) return {};
        const auto parent=detail::directory(folder);
        if (!parent.regular(true)) return {};
        const auto store=folder/L"RealZeroGMovement";
        const auto guard=detail::directory(store);
        if (!guard.regular(true)) return {};
        return detail::readRecord(store/(detail::hex(digest)+L".rzg"));
    } catch (...) { return {}; }
}
}
