#pragma once

#include "NativeLibrary.hpp"

namespace ModuleFramework::Detail
{
class LinuxNativeLibrary final : public ModuleFramework::Detail::NativeLibrary
{
public:
    void* open(const std::filesystem::path& path, std::string& error) override;
    bool close(void* handle, std::string& error) override;
    void* symbol(void* handle, const char* name, std::string& error) override;
    std::optional<std::vector<std::byte>> readMetadata(
        const std::filesystem::path& path, std::string& error) const override;
    void* findLoadedLibrary(std::uint32_t id, std::string& error) const override;
};
}
