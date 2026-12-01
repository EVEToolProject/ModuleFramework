#pragma once

#include <cstdint>

namespace ModuleFramework
{
struct Version
{
    std::uint32_t major;
    std::uint32_t minor;
};

constexpr bool isCompatible(ModuleFramework::Version offered, ModuleFramework::Version required) noexcept
{
    return offered.major == required.major && offered.minor >= required.minor;
}

struct Metadata
{
    const char* id;
    ModuleFramework::Version version;
};

class Module
{
public:
    virtual ~Module() = default;
    virtual void* findExport(const char* interfaceId) noexcept = 0;
};
}

extern "C"
{
const ModuleFramework::Metadata* module_framework_metadata_v1() noexcept;
ModuleFramework::Module* module_framework_create_v1() noexcept;
void module_framework_destroy_v1(ModuleFramework::Module* module) noexcept;
}
