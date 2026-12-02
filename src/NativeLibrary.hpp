#pragma once

#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace ModuleFramework::Detail
{
class NativeLibrary
{
public:
    virtual ~NativeLibrary() = default;

    // Clear error on success (including no metadata or no matching library);
    // set a nonempty error on failure, regardless of its previous contents.

    virtual void* open(const std::filesystem::path& path, std::string& error) = 0;
    virtual bool close(void* handle, std::string& error) = 0;
    virtual void* symbol(void* handle, const char* name, std::string& error) = 0;

    virtual std::optional<std::vector<std::byte>> readMetadata(
        const std::filesystem::path& path, std::string& error) const = 0;

    // Non-owning load bias, not a loader handle. nullptr with no error means no match.
    virtual void* findLoadedLibrary(std::uint32_t id, std::string& error) const = 0;
};
}
