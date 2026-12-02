#pragma once

#include "NativeLibrary.hpp"
#include <ModuleFramework/LibraryStatus.hpp>

#include <vector>

namespace ModuleFramework::Detail
{
class DynamicLibrary
{
public:
    DynamicLibrary(ModuleFramework::Detail::NativeLibrary& native, std::string id);
    ~DynamicLibrary();

    DynamicLibrary(const ModuleFramework::Detail::DynamicLibrary&) = delete;
    ModuleFramework::Detail::DynamicLibrary& operator=(const ModuleFramework::Detail::DynamicLibrary&) = delete;

    bool discover(const std::vector<std::filesystem::path>& directories);
    bool open();
    bool close();

    template<class Function>
    Function function(const char* name)
    {
        return reinterpret_cast<Function>(this->symbol(name));
    }

    ModuleFramework::LibraryStatus status() const noexcept;
    const std::filesystem::path& path() const noexcept;
    const std::string& error() const noexcept;

private:
    void* symbol(const char* name);

    ModuleFramework::Detail::NativeLibrary& native;
    std::string id;
    std::filesystem::path discoveredPath;
    void* handle = nullptr;
    std::optional<ModuleFramework::Detail::Mapping> lastMapping;
    std::string lastError;
};
}
