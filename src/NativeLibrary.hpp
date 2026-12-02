#pragma once

#include <filesystem>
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
    virtual bool isNotMapped(std::string_view filename, std::string& error) const = 0;
};
}
