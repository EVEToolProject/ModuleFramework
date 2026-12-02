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

int matchMapping(struct dl_phdr_info* info, std::size_t, void* context) noexcept
{
    const auto& mapping = *static_cast<const ModuleFramework::Detail::Mapping*>(context);
    return info->dlpi_addr == mapping.address && mapping.name == info->dlpi_name;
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

std::optional<ModuleFramework::Detail::Mapping> ModuleFramework::Detail::LinuxNativeLibrary::mapping(
    void* handle, std::string& error)
{
    struct link_map* mapping = nullptr;
    ::dlerror();
    if (::dlinfo(handle, RTLD_DI_LINKMAP, &mapping) != 0)
    {
        ::recordError(error);
        return std::nullopt;
    }
    error.clear();
    return ModuleFramework::Detail::Mapping{mapping->l_addr, mapping->l_name};
}

bool ModuleFramework::Detail::LinuxNativeLibrary::isMapped(
    const ModuleFramework::Detail::Mapping& mapping) const noexcept
{
    return ::dl_iterate_phdr(::matchMapping, const_cast<ModuleFramework::Detail::Mapping*>(&mapping)) != 0;
}
