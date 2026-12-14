#pragma once

#include <ModuleFramework/Export/ExportGroup.hpp>

#include <memory>
#include <ModuleFramework/Export/ExportTraits.hpp>
#include <list>
#include <exception>
#include <functional>
#include <type_traits>
#include <utility>

namespace ModuleFramework
{
template<class Interface>
class Export
{
public:
    class Access;

    Export() noexcept = default;
    Export(std::shared_ptr<ModuleFramework::ExportGroup> group, Interface* object) noexcept
        : object(group ? object : nullptr), group(object ? std::move(group) : nullptr)
    {
    }

    ~Export() { this->reset(); }

    Export(const ModuleFramework::Export<Interface>&) = delete;
    ModuleFramework::Export<Interface>& operator=(const ModuleFramework::Export<Interface>&) = delete;
    Export(ModuleFramework::Export<Interface>&&) = delete;
    ModuleFramework::Export<Interface>& operator=(ModuleFramework::Export<Interface>&&) = delete;

    [[nodiscard]] typename ModuleFramework::Export<Interface>::Access acquire() noexcept;

    void reset() noexcept;

    // Initialize an empty consumer-owned slot. Requires active module access.
    bool initialize(std::shared_ptr<ModuleFramework::ExportGroup> group, Interface* object) noexcept
    {
        if (this->group || !group || !object)
            return false;
        this->object = object;
        this->group = std::move(group);
        return true;
    }

    [[nodiscard]] ModuleFramework::Export<Interface> createExport() const
    {
        if (!this->group)
            return {};
        const auto guard = ModuleFramework::acquireModuleAccess(this->group->getModule());
        if (!guard)
            return {};
        return ModuleFramework::Export<Interface>(this->group, this->object);
    }

    [[nodiscard]] ModuleFramework::Export<Interface> createExport(
        void (*cleanup)(void*) noexcept, void* context) const
    {
        if (!this->group || !cleanup)
            return {};
        const auto guard = ModuleFramework::acquireModuleAccess(this->group->getModule());
        if (!guard)
            return {};
        return ModuleFramework::Export<Interface>(
            ModuleFramework::createExportGroup(this->group->getModule(), cleanup, context), this->object);
    }

    // Create an additional export in an existing empty slot (e.g. a list node).
    bool createExportInto(ModuleFramework::Export<Interface>& destination) const
    {
        if (!this->group)
            return false;
        const auto guard = ModuleFramework::acquireModuleAccess(this->group->getModule());
        return guard && destination.initialize(this->group, this->object);
    }

    bool createExportInto(ModuleFramework::Export<Interface>& destination,
                          void (*cleanup)(void*) noexcept, void* context) const
    {
        if (!this->group || !cleanup)
            return false;
        const auto guard = ModuleFramework::acquireModuleAccess(this->group->getModule());
        return guard && destination.initialize(
            ModuleFramework::createExportGroup(this->group->getModule(), cleanup, context), this->object);
    }

    bool split(void (*cleanup)(void*) noexcept, void* context)
    {
        if (!this->group || this->accesses || !cleanup)
            return false;
        const auto guard = ModuleFramework::acquireModuleAccess(this->group->getModule());
        if (!guard)
            return false;
        auto destination = ModuleFramework::createExportGroup(this->group->getModule(), cleanup, context);
        if (!destination)
            return false;
        this->group = std::move(destination);
        return true;
    }

    template<class Other>
    bool changeGroup(const ModuleFramework::Export<Other>& destination)
    {
        return destination.moveToThisGroup(*this);
    }

    // Cross-interface dispatch without exposing the destination group's ownership.
    template<class Other>
    bool moveToThisGroup(ModuleFramework::Export<Other>& source) const
    {
        return source.changeGroupTo(this->group);
    }

    bool changeGroupTo(const std::shared_ptr<ModuleFramework::ExportGroup>& destination)
    {
        if (!this->group || this->accesses || !destination
            || this->group->getModule() != destination->getModule())
            return false;
        const auto guard = ModuleFramework::acquireModuleAccess(this->group->getModule());
        if (!guard)
            return false;
        this->group = destination;
        return true;
    }

private:
    Interface* object = nullptr;
    std::shared_ptr<ModuleFramework::ExportGroup> group;
    typename ModuleFramework::Export<Interface>::Access* accesses = nullptr;
};
}

namespace ModuleFramework
{
template<class Interface>
ModuleFramework::Export<Interface> makeExport(
    const std::shared_ptr<ModuleFramework::ExportGroup>& group, Interface* object)
{
    if (!group || !object)
        return {};

    return ModuleFramework::Export<Interface>(group, object);
}

template<class Interface>
std::list<ModuleFramework::Export<Interface>> wrapExportVector(
    const std::shared_ptr<ModuleFramework::ExportGroup>& group,
    const std::vector<Interface*>& objects)
{
    std::list<ModuleFramework::Export<Interface>> exports;
    for (auto* object : objects)
        exports.emplace_back(group, object);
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

namespace ModuleFramework
{
class InvalidExportAccess final : public std::exception
{
public:
    const char* what() const noexcept override { return "Invalid export access"; }
};

template<class Interface>
class ModuleFramework::Export<Interface>::Access
{
public:
    Access() noexcept = default;
    explicit Access(ModuleFramework::Export<Interface>& owner) noexcept
    {
        if (!owner.group)
            return;
        this->guard = ModuleFramework::acquireModuleAccess(owner.group->getModule());
        if (!this->guard)
            return;
        this->owner = &owner;
        this->next = owner.accesses;
        if (this->next)
            this->next->previous = this;
        owner.accesses = this;
    }

    ~Access() { this->revoke(); }

    Access(const typename ModuleFramework::Export<Interface>::Access&) = delete;
    typename ModuleFramework::Export<Interface>::Access& operator=(const typename ModuleFramework::Export<Interface>::Access&) = delete;
    Access(typename ModuleFramework::Export<Interface>::Access&&) = delete;
    typename ModuleFramework::Export<Interface>::Access& operator=(typename ModuleFramework::Export<Interface>::Access&&) = delete;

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
            return ModuleFramework::wrapExportResult(this->owner->group,
                std::forward<decltype(result)>(result));
        }
    }

private:
    ModuleFramework::Export<Interface>* owner = nullptr;
    ModuleFramework::ActiveCall guard;
    typename ModuleFramework::Export<Interface>::Access* previous = nullptr;
    typename ModuleFramework::Export<Interface>::Access* next = nullptr;
};

template<class Interface>
typename ModuleFramework::Export<Interface>::Access ModuleFramework::Export<Interface>::acquire() noexcept
{
    return typename ModuleFramework::Export<Interface>::Access(*this);
}

template<class Interface>
void ModuleFramework::Export<Interface>::reset() noexcept
{
    while (this->accesses)
        this->accesses->revoke();
    this->object = nullptr;
    this->group.reset();
}
}
