#include "LinuxNativeLibrary.hpp"

#include <dlfcn.h>
#include <link.h>

namespace
{
void recordError(std::string& error)
{
    const char* message = ::dlerror();
    error = message ? message : "Dynamic loader operation failed.";
}

int matchFilename(struct dl_phdr_info* info, std::size_t, void* context) noexcept
{
    if (!info || !info->dlpi_name)
        return 2;

    const auto& filename = *static_cast<const std::string_view*>(context);
    const std::string_view path(info->dlpi_name);
    if (path.empty())
        return 0;

    const auto separator = path.find_last_of('/');
    const auto name = separator == std::string_view::npos ? path : path.substr(separator + 1);
    return name == filename ? 1 : 0;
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

bool ModuleFramework::Detail::LinuxNativeLibrary::isNotMapped(
    std::string_view filename, std::string& error) const
{
    if (filename.empty() || filename == "." || filename == ".."
        || filename.find('/') != std::string_view::npos || filename.find('\0') != std::string_view::npos)
    {
        error = "Invalid library filename.";
        return false;
    }

    const int result = ::dl_iterate_phdr(::matchFilename, &filename);
    if (result != 0 && result != 1)
    {
        error = "Could not determine whether the library is mapped.";
        return false;
    }

    error.clear();
    return result == 0;
}
