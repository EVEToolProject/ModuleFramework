#pragma once

#include "NativeLibrary.hpp"

namespace ModuleFramework::Detail
{
class LinuxNativeLibrary final : public ModuleFramework::Detail::NativeLibrary
{
public:
    std::filesystem::path filename(std::string_view id) const override;
    void* open(const std::filesystem::path& path, std::string& error) override;
    bool close(void* handle, std::string& error) override;
    void* symbol(void* handle, const char* name, std::string& error) override;
    bool isNotMapped(std::string_view moduleId, std::string& error) const override;
    std::optional<ModuleFramework::Metadata> readMetadata(const std::filesystem::path& path, std::string& error) const override;
    std::optional<ModuleFramework::Metadata> readMetadata(void* handle, std::string& error) const override;
};
}
