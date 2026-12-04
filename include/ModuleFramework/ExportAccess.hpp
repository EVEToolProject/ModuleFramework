#pragma once

#include <ModuleFramework/ExportResult.hpp>

#include <functional>
#include <memory>
#include <type_traits>
#include <utility>

namespace ModuleFramework
{
template<class Interface>
class ExportAccess
{
public:
    ExportAccess() noexcept = default;

    ExportAccess(std::shared_ptr<ModuleFramework::Detail::ExportEntry<Interface>> entry,
                 ModuleFramework::Detail::ActiveCall call) noexcept
        : entry(std::move(entry)), guard(std::move(call))
    {
    }

    ExportAccess(const ModuleFramework::ExportAccess<Interface>&) = delete;
    ModuleFramework::ExportAccess<Interface>& operator=(const ModuleFramework::ExportAccess<Interface>&) = delete;

    ExportAccess(ModuleFramework::ExportAccess<Interface>&& other) noexcept = default;

    ModuleFramework::ExportAccess<Interface>& operator=(ModuleFramework::ExportAccess<Interface>&& other) noexcept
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
            std::invoke(Method, this->entry->getObject(), std::forward<Args>(args)...);
        else
        {
            decltype(auto) result = std::invoke(Method, this->entry->getObject(), std::forward<Args>(args)...);
            return ModuleFramework::Detail::wrapExportResult(this->entry->getGroup(),
                std::forward<decltype(result)>(result));
        }
    }

    // Compatibility for existing borrowed APIs (e.g. GTK widgets). Returned references
    // are not registered automatically; use call() for module-owned interface results.
    Interface* operator->() const noexcept
    {
        return this->entry->getObject();
    }

    Interface& operator*() const noexcept
    {
        return *this->entry->getObject();
    }

private:
    // The entry owns the group and module until after the shared guard is released.
    std::shared_ptr<ModuleFramework::Detail::ExportEntry<Interface>> entry;
    ModuleFramework::Detail::ActiveCall guard;
};

template<class Interface>
ModuleFramework::ExportAccess<Interface> ModuleFramework::Export<Interface>::acquire() const noexcept
{
    if (!this->reference)
        return {};

    auto entry = std::static_pointer_cast<ModuleFramework::Detail::ExportEntry<Interface>>(this->reference);
    auto guard = ModuleFramework::Detail::acquireModuleAccess(entry->getGroup()->getModule());
    if (!guard)
        return {};

    return ModuleFramework::ExportAccess<Interface>(std::move(entry), std::move(guard));
}
}
