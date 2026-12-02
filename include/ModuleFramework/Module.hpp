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
    std::uint32_t id;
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
ModuleFramework::Module* module_framework_create_v1() noexcept;
void module_framework_destroy_v1(ModuleFramework::Module* module) noexcept;
}

#if defined(__linux__) && defined(__ELF__)
#define MODULE_FRAMEWORK_IDENTITY(id, major, minor) \
    static_assert((id) > 0 && (id) <= UINT32_MAX); \
    static_assert((major) >= 0 && (major) <= UINT32_MAX && (minor) >= 0 && (minor) <= UINT32_MAX); \
    asm(".pushsection .note.moduleframework,\"aR\",@note\n" \
        ".balign 4\n" \
        ".long 2f-1f, 4f-3f, 1\n" \
        "1: .asciz \"EVETool.ModuleFramework\"\n" \
        "2: .balign 4\n" \
        "3: .long " #id ", " #major ", " #minor "\n" \
        "4: .balign 4\n" \
        ".popsection\n")
#endif
