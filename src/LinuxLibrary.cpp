#include "Library.hpp"

#include <dlfcn.h>
#include <link.h>

namespace
{
struct Mapping
{
    std::uintptr_t address;
    const std::string& name;
};

int matchMapping(struct dl_phdr_info* info, std::size_t, void* context) noexcept
{
    const auto& mapping = *static_cast<const ::Mapping*>(context);
    return info->dlpi_addr == mapping.address && info->dlpi_name == mapping.name;
}
}

ModuleFramework::Detail::Library::~Library()
{
    if (this->handle)
        ::dlclose(this->handle);
}

bool ModuleFramework::Detail::Library::open(const std::filesystem::path& path)
{
    this->handle = ::dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!this->handle)
    {
        this->lastError = ::dlerror();
        return false;
    }

    struct link_map* mapping = nullptr;
    if (::dlinfo(this->handle, RTLD_DI_LINKMAP, &mapping) != 0)
    {
        this->lastError = ::dlerror();
        return false;
    }
    this->address = mapping->l_addr;
    this->name = mapping->l_name;
    return true;
}

void* ModuleFramework::Detail::Library::symbol(const char* name) const noexcept
{
    return ::dlsym(this->handle, name);
}

bool ModuleFramework::Detail::Library::close()
{
    if (this->handle)
    {
        if (::dlclose(this->handle) != 0)
        {
            this->lastError = ::dlerror();
            return false;
        }
        this->handle = nullptr;
    }

    ::Mapping mapping{this->address, this->name};
    if (::dl_iterate_phdr(::matchMapping, &mapping) != 0)
    {
        this->lastError = "The library is still mapped by the dynamic loader.";
        return false;
    }
    return true;
}

const std::string& ModuleFramework::Detail::Library::error() const noexcept
{
    return this->lastError;
}
