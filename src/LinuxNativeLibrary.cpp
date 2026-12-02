#include "LinuxNativeLibrary.hpp"

#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <link.h>

namespace
{
void recordError(std::string& error)
{
    const char* message = ::dlerror();
    error = message ? message : "Dynamic loader operation failed.";
}

int matchMapping(struct dl_phdr_info* info, std::size_t, void* context) noexcept
{
    const auto& path = *static_cast<const std::filesystem::path*>(context);
    const char* name = info->dlpi_name;
    if (!name || !*name)
        return 0;

    if (std::strcmp(name, path.c_str()) == 0)
        return 1;

    // The loader can retain the spelling used by another dlopen caller.
    // Exact matching above also works after the file is removed or replaced.
    char* resolved = ::realpath(name, nullptr);
    const bool matches = resolved && std::strcmp(resolved, path.c_str()) == 0;
    std::free(resolved);
    return matches ? 1 : 0;
}
}

std::filesystem::path ModuleFramework::Detail::LinuxNativeLibrary::filename(std::string_view id) const
{
    return "lib" + std::string(id) + ".so";
}

void* ModuleFramework::Detail::LinuxNativeLibrary::open(const std::filesystem::path& path, std::string& error)
{
    ::dlerror();
    auto* handle = ::dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!handle)
        ::recordError(error);
    else
        error.clear();
    return handle;
}

bool ModuleFramework::Detail::LinuxNativeLibrary::close(void* handle, std::string& error)
{
    ::dlerror();
    if (::dlclose(handle) != 0)
    {
        ::recordError(error);
        return false;
    }
    error.clear();
    return true;
}

void* ModuleFramework::Detail::LinuxNativeLibrary::symbol(void* handle, const char* name, std::string& error)
{
    ::dlerror();
    auto* result = ::dlsym(handle, name);
    if (const char* message = ::dlerror())
    {
        error = message;
        return nullptr;
    }
    error.clear();
    return result;
}

bool ModuleFramework::Detail::LinuxNativeLibrary::isMapped(
    const std::filesystem::path& path) const noexcept
{
    if (path.empty())
        return false;

    return ::dl_iterate_phdr(::matchMapping, const_cast<std::filesystem::path*>(&path)) != 0;
}
