#pragma once

#include <ModuleFramework/ModuleManager.hpp>

#include <memory>
#include <ModuleFramework/Export/ExportTraits.hpp>
#include <vector>
#include <exception>
#include <functional>
#include <type_traits>
#include <utility>

namespace ModuleFramework
{
template<class Interface>
class ModuleFramework::ModuleManager::Export final : private ModuleFramework::ExportLink
{
public:
    class Access;

    explicit Export(ModuleFramework::ModuleManager::AcquiredExport<Interface> acquired) noexcept
        : ModuleFramework::ExportLink(std::move(acquired.group)), object(acquired.object)
    {
    }

    ~Export();

    explicit operator bool() const noexcept { return this->object != nullptr; }

    Export(const ModuleFramework::ModuleManager::Export<Interface>&) = delete;
    ModuleFramework::ModuleManager::Export<Interface>& operator=(const ModuleFramework::ModuleManager::Export<Interface>&) = delete;
    Export(ModuleFramework::ModuleManager::Export<Interface>&&) = delete;
    ModuleFramework::ModuleManager::Export<Interface>& operator=(ModuleFramework::ModuleManager::Export<Interface>&&) = delete;

    [[nodiscard]] typename ModuleFramework::ModuleManager::Export<Interface>::Access acquire();

    [[nodiscard]] std::unique_ptr<ModuleFramework::ModuleManager::Export<Interface>> createExport() const
    {
        const auto guard = this->acquireGuard();
        if (!guard)
            return nullptr;
        return ModuleFramework::ModuleManager::makeExport(this->group, this->object);
    }

    [[nodiscard]] std::unique_ptr<ModuleFramework::ModuleManager::Export<Interface>> createExport(
        ModuleFramework::ExportGroup& consumer) const
    {
        const auto guard = this->acquireGuard();
        if (!guard)
            return nullptr;
        return ModuleFramework::ModuleManager::makeExport(
            ModuleFramework::createExportGroup(this->getModule(), consumer), this->object);
    }

    bool split(ModuleFramework::ExportGroup& consumer)
    {
        if (this->accesses)
            return false;
        const auto guard = this->acquireGuard();
        if (!guard)
            return false;
        auto destination = ModuleFramework::createExportGroup(this->getModule(), consumer);
        if (!destination)
            return false;
        this->rebind(std::move(destination));
        return true;
    }

    template<class Other>
    bool changeGroup(const ModuleFramework::ModuleManager::Export<Other>& destination)
    {
        return destination.moveToThisGroup(*this);
    }

    // Cross-interface dispatch without exposing the destination group's ownership.
    template<class Other>
    bool moveToThisGroup(ModuleFramework::ModuleManager::Export<Other>& source) const
    {
        return source.changeGroupTo(this->group);
    }

    bool changeGroupTo(const std::shared_ptr<ModuleFramework::ExportGroup::Registration>& destination)
    {
        if (this->accesses || !this->sameModule(destination))
            return false;
        const auto guard = this->acquireGuard();
        if (!guard)
            return false;
        this->rebind(destination);
        return true;
    }

private:
    void invalidate() noexcept override;
    ModuleFramework::ActiveCall acquireGuard() const;

    Interface* object;
    typename ModuleFramework::ModuleManager::Export<Interface>::Access* accesses = nullptr;
};
}

namespace ModuleFramework
{
template<class T>
auto ModuleFramework::ModuleManager::wrapExportResult(const std::shared_ptr<ModuleFramework::ExportGroup::Registration>& group, T&& result)
{
    if constexpr (std::is_pointer_v<std::remove_cvref_t<T>>
                  && ModuleFramework::IsExportedInterface<std::remove_pointer_t<std::remove_cvref_t<T>>>::value)
        return ModuleFramework::ModuleManager::makeExport(group, result);
    else if constexpr (std::is_lvalue_reference_v<T>
                       && ModuleFramework::IsExportedInterface<std::remove_reference_t<T>>::value)
        return ModuleFramework::ModuleManager::makeExport(group, std::addressof(result));
    else if constexpr (ModuleFramework::IsExportPointerVector<std::remove_cvref_t<T>>::value)
    {
        std::vector<decltype(ModuleFramework::ModuleManager::makeExport(group, result.front()))> exports;
        exports.reserve(result.size());
        for (auto* object : result)
            exports.push_back(ModuleFramework::ModuleManager::makeExport(group, object));
        return exports;
    }
    else if constexpr (!std::is_lvalue_reference_v<T> && ModuleFramework::IsExportValue<std::remove_cvref_t<T>>::value)
        return std::remove_cvref_t<T>(std::forward<T>(result));
    else
        static_assert(!std::is_same_v<T, T>, "Unsupported module return type");
}
}

namespace ModuleFramework
{
class InvalidExportAccess final : public std::exception
{
public:
    const char* what() const noexcept override { return "Invalid export access"; }
};

template<class Interface>
class ModuleFramework::ModuleManager::Export<Interface>::Access
{
public:
    Access() noexcept = default;
    explicit Access(ModuleFramework::ModuleManager::Export<Interface>& owner)
    {
        this->guard = owner.acquireGuard();
        if (!this->guard)
            return;
        this->owner = &owner;
        this->next = owner.accesses;
        if (this->next)
            this->next->previous = this;
        owner.accesses = this;
    }

    ~Access() { this->revoke(); }

    Access(const typename ModuleFramework::ModuleManager::Export<Interface>::Access&) = delete;
    typename ModuleFramework::ModuleManager::Export<Interface>::Access& operator=(const typename ModuleFramework::ModuleManager::Export<Interface>::Access&) = delete;
    Access(typename ModuleFramework::ModuleManager::Export<Interface>::Access&&) = delete;
    typename ModuleFramework::ModuleManager::Export<Interface>::Access& operator=(typename ModuleFramework::ModuleManager::Export<Interface>::Access&&) = delete;

    explicit operator bool() const noexcept { return this->owner != nullptr; }

    void revoke() noexcept
    {
        if (!this->owner)
            return;
        if (this->previous)
            this->previous->next = this->next;
        else
            this->owner->accesses = this->next;
        if (this->next)
            this->next->previous = this->previous;
        this->owner = nullptr;
        this->previous = nullptr;
        this->next = nullptr;
        this->guard = {};
    }

    template<auto Method, class... Args>
    auto call(Args&&... args) const
    {
        static_assert(std::is_member_function_pointer_v<decltype(Method)>);
        static_assert(std::is_nothrow_invocable_v<decltype(Method), Interface*, Args...>);
        if (!this->owner)
            throw ModuleFramework::InvalidExportAccess{};
        if constexpr (std::is_void_v<std::invoke_result_t<decltype(Method), Interface*, Args...>>)
            std::invoke(Method, this->owner->object, std::forward<Args>(args)...);
        else
        {
            decltype(auto) result = std::invoke(Method, this->owner->object, std::forward<Args>(args)...);
            return ModuleFramework::ModuleManager::wrapExportResult(this->owner->group,
                std::forward<decltype(result)>(result));
        }
    }

private:
    ModuleFramework::ModuleManager::Export<Interface>* owner = nullptr;
    ModuleFramework::ActiveCall guard;
    typename ModuleFramework::ModuleManager::Export<Interface>::Access* previous = nullptr;
    typename ModuleFramework::ModuleManager::Export<Interface>::Access* next = nullptr;
};

template<class Interface>
typename ModuleFramework::ModuleManager::Export<Interface>::Access ModuleFramework::ModuleManager::Export<Interface>::acquire()
{
    return typename ModuleFramework::ModuleManager::Export<Interface>::Access(*this);
}

template<class Interface>
ModuleFramework::ModuleManager::Export<Interface>::~Export()
{
    this->invalidate();
}

template<class Interface>
void ModuleFramework::ModuleManager::Export<Interface>::invalidate() noexcept
{
    while (this->accesses)
        this->accesses->revoke();
    this->detach();
    this->object = nullptr;
    this->group.reset();
}

template<class Interface>
ModuleFramework::ActiveCall ModuleFramework::ModuleManager::Export<Interface>::acquireGuard() const
{
    if (!this->group)
        throw ModuleFramework::InvalidExportAccess{};
    return ModuleFramework::acquireModuleAccess(this->getModule());
}
}
