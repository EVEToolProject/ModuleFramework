#pragma once

#include <cstdint>

namespace ModuleFramework
{
enum class LibraryStatus : std::uint8_t
{
    None = 0,
    Found = 1 << 0,
    Opened = 1 << 1,
    NotMapped = 1 << 2
};

constexpr ModuleFramework::LibraryStatus operator|(ModuleFramework::LibraryStatus left,
                                                    ModuleFramework::LibraryStatus right) noexcept
{
    return static_cast<ModuleFramework::LibraryStatus>(
        static_cast<std::uint8_t>(left) | static_cast<std::uint8_t>(right));
}

constexpr ModuleFramework::LibraryStatus operator&(ModuleFramework::LibraryStatus left,
                                                    ModuleFramework::LibraryStatus right) noexcept
{
    return static_cast<ModuleFramework::LibraryStatus>(
        static_cast<std::uint8_t>(left) & static_cast<std::uint8_t>(right));
}

constexpr bool hasStatus(ModuleFramework::LibraryStatus status, ModuleFramework::LibraryStatus flag) noexcept
{
    return (status & flag) == flag;
}
}
