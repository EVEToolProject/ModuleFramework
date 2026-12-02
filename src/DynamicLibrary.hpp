#pragma once

#include "NativeLibrary.hpp"
#include <ModuleFramework/LibraryStatus.hpp>
#include <ModuleFramework/Module.hpp>

#include <optional>

#include <vector>

namespace ModuleFramework::Detail
{
class DynamicLibrary
{
public:
    DynamicLibrary(ModuleFramework::Detail::NativeLibrary& native, std::uint32_t id);
    ~DynamicLibrary();

    DynamicLibrary(const ModuleFramework::Detail::DynamicLibrary&) = delete;
    ModuleFramework::Detail::DynamicLibrary& operator=(const ModuleFramework::Detail::DynamicLibrary&) = delete;

    bool discover(const std::vector<std::filesystem::path>& directories);
    bool Load(std::string* error = nullptr);
    bool close();

    template<class Function>
    Function function(const char* name)
    {
        return reinterpret_cast<Function>(this->symbol(name));
    }

    ModuleFramework::LibraryStatus status(std::string& error) const;
    const std::filesystem::path& path() const noexcept;
    const std::string& error() const noexcept;
    const std::optional<ModuleFramework::Version>& version() const noexcept;

private:
    bool open();
    bool isNotMapped(std::string& error) const;
    void* symbol(const char* name);

    ModuleFramework::Detail::NativeLibrary& native;
    std::string id;
    std::filesystem::path discoveredPath;
    std::optional<ModuleFramework::Version> discoveredVersion;
    void* handle = nullptr;
    std::string lastError;
};
}
