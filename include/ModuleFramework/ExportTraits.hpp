#pragma once

#include <concepts>
#include <string>
#include <type_traits>
#include <vector>

namespace ModuleFramework
{
// Specialize only for module-owned interfaces with a lifetime covered by their module.
template<class Interface>
struct IsExportedInterface : std::bool_constant<
    std::is_class_v<std::remove_cv_t<Interface>>
    && requires { { std::remove_cv_t<Interface>::id } -> std::convertible_to<const char*>; }>
{
};

// Specialize only for independent values that do not retain module-owned state or code.
template<class Value>
struct IsExportValue : std::bool_constant<
    std::is_arithmetic_v<Value> || std::is_enum_v<Value> || std::is_same_v<Value, std::string>>
{
};
}

namespace ModuleFramework::Detail
{
template<class T>
struct IsExportPointerVector : std::false_type
{
};

template<class T>
struct IsExportPointerVector<std::vector<T*>> : ModuleFramework::IsExportedInterface<T>
{
};
}
