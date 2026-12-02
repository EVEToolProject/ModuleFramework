#pragma once

#include <ModuleFramework/Module.hpp>

#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace ModuleFramework::Detail
{
class NativeLibrary
{
public:
    virtual ~NativeLibrary() = default;

    virtual std::filesystem::path filename(std::string_view id) const = 0;
    virtual void* open(const std::filesystem::path& path, std::string& error) = 0;
    virtual bool close(void* handle, std::string& error) = 0;
    virtual void* symbol(void* handle, const char* name, std::string& error) = 0;
    virtual bool isNotMapped(std::string_view moduleId, std::string& error) const = 0;
    virtual std::optional<ModuleFramework::Metadata> readMetadata(const std::filesystem::path& path, std::string& error) const = 0;
    virtual std::optional<ModuleFramework::Metadata> readMetadata(void* handle, std::string& error) const = 0;
};
}
