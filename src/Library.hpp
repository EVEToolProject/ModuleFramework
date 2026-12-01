#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace ModuleFramework::Detail
{
class Library
{
public:
    Library() = default;
    ~Library();

    Library(const ModuleFramework::Detail::Library&) = delete;
    ModuleFramework::Detail::Library& operator=(const ModuleFramework::Detail::Library&) = delete;

    bool open(const std::filesystem::path& path);
    template<class Function>
    Function function(const char* name) const noexcept
    {
        return reinterpret_cast<Function>(this->symbol(name));
    }

    bool close();
    const std::string& error() const noexcept;

private:
    void* symbol(const char* name) const noexcept;

    void* handle = nullptr;
    std::uintptr_t address = 0;
    std::string name;
    std::string lastError;
};
}
