#pragma once

#include <cstddef>
#include <filesystem>
#include <functional>
#include <span>
#include <string>

namespace ModuleFramework::Detail
{
using MetadataCallback = std::function<bool(std::span<const std::byte>)>;
using MetadataPredicate = std::function<bool(std::span<const std::byte>)>;

class NativeLibrary
{
public:
    virtual ~NativeLibrary() = default;

    virtual void* open(const std::filesystem::path& path, std::string& error) = 0;
    virtual bool close(void* handle, std::string& error) = 0;
    virtual void* symbol(void* handle, const char* name, std::string& error) = 0;

    // Payload views are valid only during the callback. False stops enumeration;
    // the method itself reports whether the scan succeeded (including no match).
    virtual bool scanMetadata(const std::filesystem::path& path,
        const ModuleFramework::Detail::MetadataCallback& callback, std::string& error) const = 0;
    virtual bool scanMetadata(void* handle,
        const ModuleFramework::Detail::MetadataCallback& callback, std::string& error) const = 0;

    // True from the predicate selects the library. The returned address is not
    // an owning loader handle and must not be dereferenced after the scan.
    // nullptr with an empty error means no match.
    virtual void* findLoadedLibrary(
        const ModuleFramework::Detail::MetadataPredicate& predicate, std::string& error) const = 0;
};
}
