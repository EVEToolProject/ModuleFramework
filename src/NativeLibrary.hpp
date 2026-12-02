#pragma once

#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <string_view>

namespace ModuleFramework::Detail
{
struct Mapping
{
    std::uintptr_t address;
    std::string name;
};

class NativeLibrary
{
public:
    virtual ~NativeLibrary() = default;

    virtual std::filesystem::path filename(std::string_view id) const = 0;
    virtual void* open(const std::filesystem::path& path, std::string& error) = 0;
    virtual bool close(void* handle, std::string& error) = 0;
    virtual void* symbol(void* handle, const char* name, std::string& error) = 0;
    virtual std::optional<ModuleFramework::Detail::Mapping> mapping(void* handle, std::string& error) = 0;
    virtual bool isMapped(const ModuleFramework::Detail::Mapping& mapping) const noexcept = 0;
};
}
