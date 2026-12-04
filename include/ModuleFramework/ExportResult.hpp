#pragma once

#include <ModuleFramework/Export.hpp>
#include <ModuleFramework/ExportTraits.hpp>

#include <memory>
#include <new>
#include <type_traits>
#include <utility>
#include <vector>

namespace ModuleFramework
{
template<class Interface>
ModuleFramework::Export<Interface> makeExport(
    const std::shared_ptr<ModuleFramework::ExportGroup>& group, Interface* object)
{
    if (!group || !object)
        return {};

    auto entry = group->addEntry(std::unique_ptr<ModuleFramework::IExportEntry>(
        new (std::nothrow) ModuleFramework::ExportEntry<Interface>(group, object)));
    return ModuleFramework::Export<Interface>(
        std::static_pointer_cast<ModuleFramework::ExportEntry<Interface>>(std::move(entry)));
}

template<class Interface>
std::vector<ModuleFramework::Export<Interface>> wrapExportVector(
    const std::shared_ptr<ModuleFramework::ExportGroup>& group,
    const std::vector<Interface*>& objects)
{
    std::vector<ModuleFramework::Export<Interface>> exports;
    exports.reserve(objects.size());
    for (auto* object : objects)
        exports.push_back(ModuleFramework::makeExport(group, object));
    return exports;
}

template<class T>
auto wrapExportResult(const std::shared_ptr<ModuleFramework::ExportGroup>& group, T&& result)
{
    if constexpr (std::is_pointer_v<std::remove_cvref_t<T>>
                  && ModuleFramework::IsExportedInterface<std::remove_pointer_t<std::remove_cvref_t<T>>>::value)
        return ModuleFramework::makeExport(group, result);
    else if constexpr (std::is_lvalue_reference_v<T>
                       && ModuleFramework::IsExportedInterface<std::remove_reference_t<T>>::value)
        return ModuleFramework::makeExport(group, std::addressof(result));
    else if constexpr (ModuleFramework::IsExportPointerVector<std::remove_cvref_t<T>>::value)
        return ModuleFramework::wrapExportVector(group, result);
    else if constexpr (!std::is_lvalue_reference_v<T> && ModuleFramework::IsExportValue<std::remove_cvref_t<T>>::value)
        return std::remove_cvref_t<T>(std::forward<T>(result));
    else
        static_assert(!std::is_same_v<T, T>, "Unsupported module return type");
}
}
