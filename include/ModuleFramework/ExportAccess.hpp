#pragma once

#include <ModuleFramework/ExportResult.hpp>

#include <functional>
#include <memory>
#include <type_traits>
#include <utility>

namespace ModuleFramework
{
template<class Interface>
class ModuleFramework::ExportEntry<Interface>::Access
{
public:
    Access() noexcept = default;

    Access(std::shared_ptr<ModuleFramework::ExportEntry<Interface>> entry,
                 ModuleFramework::ActiveCall call) noexcept
        : entry(std::move(entry)), guard(std::move(call))
    {
    }

    Access(const ModuleFramework::ExportEntry<Interface>::Access&) = delete;
    typename ModuleFramework::ExportEntry<Interface>::Access& operator=(const ModuleFramework::ExportEntry<Interface>::Access&) = delete;

    Access(ModuleFramework::ExportEntry<Interface>::Access&& other) noexcept = default;

    typename ModuleFramework::ExportEntry<Interface>::Access& operator=(ModuleFramework::ExportEntry<Interface>::Access&& other) noexcept
    {
        if (this != &other)
        {
            this->guard = std::move(other.guard);
            this->entry = std::move(other.entry);
        }
        return *this;
    }

    explicit operator bool() const noexcept
    {
        return this->entry && this->guard;
    }

    template<auto Method, class... Args>
    auto call(Args&&... args) const
    {
        static_assert(std::is_member_function_pointer_v<decltype(Method)>);
        static_assert(std::is_nothrow_invocable_v<decltype(Method), Interface*, Args...>);
        if constexpr (std::is_void_v<std::invoke_result_t<decltype(Method), Interface*, Args...>>)
            std::invoke(Method, this->entry->object, std::forward<Args>(args)...);
        else
        {
            decltype(auto) result = std::invoke(Method, this->entry->object, std::forward<Args>(args)...);
            return ModuleFramework::wrapExportResult(this->entry->getGroup(),
                std::forward<decltype(result)>(result));
        }
    }

    // Compatibility for existing borrowed APIs (e.g. GTK widgets). Returned references
    // are not registered automatically; use call() for module-owned interface results.
    Interface* operator->() const noexcept
    {
        return this->entry->object;
    }

    Interface& operator*() const noexcept
    {
        return *this->entry->object;
    }

private:
    // The entry owns the group and module until after the shared guard is released.
    std::shared_ptr<ModuleFramework::ExportEntry<Interface>> entry;
    ModuleFramework::ActiveCall guard;
};

template<class Interface>
typename ModuleFramework::ExportEntry<Interface>::Access ModuleFramework::Export<Interface>::acquire() const noexcept
{
    if (!this->reference)
        return {};

    auto entry = std::static_pointer_cast<ModuleFramework::ExportEntry<Interface>>(this->reference);
    auto guard = ModuleFramework::acquireModuleAccess(entry->getGroup()->getModule());
    if (!guard)
        return {};

    return typename ModuleFramework::ExportEntry<Interface>::Access(std::move(entry), std::move(guard));
}
}
