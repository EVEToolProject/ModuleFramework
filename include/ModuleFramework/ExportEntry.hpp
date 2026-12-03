#pragma once

#include <ModuleFramework/ExportGroup.hpp>

#include <concepts>
#include <functional>
#include <new>
#include <string>
#include <type_traits>
#include <utility>

namespace ModuleFramework
{
template<class Interface>
class Export;

template<class Interface>
class ExportAccess;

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
template<class Interface>
class ExportEntry final : public ModuleFramework::Detail::IExportEntry
{
public:
    ExportEntry(std::shared_ptr<ModuleFramework::Detail::ExportGroup> group, Interface* object) noexcept
        : ModuleFramework::Detail::IExportEntry(std::move(group)), object(object)
    {
    }

    Interface* getObject() const noexcept
    {
        return this->object;
    }

private:
    Interface* object;
};

class ExportBase
{
public:
    ExportBase(const ModuleFramework::Detail::ExportBase&) = delete;
    ModuleFramework::Detail::ExportBase& operator=(const ModuleFramework::Detail::ExportBase&) = delete;

    void reset() noexcept;
    bool split(void (*cleanup)(void*) noexcept, void* context);
    bool changeGroup(const ModuleFramework::Detail::ExportBase& destination);
    bool mergeGroup(const ModuleFramework::Detail::ExportBase& source);

protected:
    ExportBase() noexcept = default;
    explicit ExportBase(std::shared_ptr<ModuleFramework::Detail::IExportEntry> reference) noexcept;
    ~ExportBase() = default;
    ExportBase(ModuleFramework::Detail::ExportBase&&) noexcept = default;
    ModuleFramework::Detail::ExportBase& operator=(ModuleFramework::Detail::ExportBase&&) noexcept = default;

    std::shared_ptr<ModuleFramework::Detail::IExportEntry> reference;
};

template<class T>
struct IsExportPointerVector : std::false_type
{
};

template<class T>
struct IsExportPointerVector<std::vector<T*>> : ModuleFramework::IsExportedInterface<T>
{
};
}

namespace ModuleFramework
{
template<class Interface>
class Export : public ModuleFramework::Detail::ExportBase
{
public:
    Export() noexcept = default;
    explicit Export(std::shared_ptr<ModuleFramework::Detail::ExportEntry<Interface>> entry) noexcept
        : ModuleFramework::Detail::ExportBase(std::move(entry))
    {
    }

    Export(const ModuleFramework::Export<Interface>&) = delete;
    ModuleFramework::Export<Interface>& operator=(const ModuleFramework::Export<Interface>&) = delete;
    Export(ModuleFramework::Export<Interface>&&) noexcept = default;
    ModuleFramework::Export<Interface>& operator=(ModuleFramework::Export<Interface>&&) noexcept = default;

    [[nodiscard]] ModuleFramework::ExportAccess<Interface> acquire() const noexcept;

    // Transfer this handle to a new independently cleaned group.
    [[nodiscard]] ModuleFramework::Export<Interface> extract(void (*cleanup)(void*) noexcept, void* context)
    {
        if (!this->split(cleanup, context))
            return {};
        return std::move(*this);
    }
};
}

namespace ModuleFramework::Detail
{
template<class Interface>
ModuleFramework::Export<Interface> makeExport(
    const std::shared_ptr<ModuleFramework::Detail::ExportGroup>& group, Interface* object)
{
    if (!group || !object)
        return {};

    auto entry = group->addEntry(std::unique_ptr<ModuleFramework::Detail::IExportEntry>(
        new (std::nothrow) ModuleFramework::Detail::ExportEntry<Interface>(group, object)));
    return ModuleFramework::Export<Interface>(
        std::static_pointer_cast<ModuleFramework::Detail::ExportEntry<Interface>>(std::move(entry)));
}

template<class Interface>
std::vector<ModuleFramework::Export<Interface>> wrapExportVector(
    const std::shared_ptr<ModuleFramework::Detail::ExportGroup>& group,
    const std::vector<Interface*>& objects)
{
    std::vector<ModuleFramework::Export<Interface>> exports;
    exports.reserve(objects.size());
    for (auto* object : objects)
        exports.push_back(ModuleFramework::Detail::makeExport(group, object));
    return exports;
}

template<class T>
auto wrapExportResult(const std::shared_ptr<ModuleFramework::Detail::ExportGroup>& group, T&& result)
{
    if constexpr (std::is_pointer_v<std::remove_cvref_t<T>>
                  && ModuleFramework::IsExportedInterface<std::remove_pointer_t<std::remove_cvref_t<T>>>::value)
        return ModuleFramework::Detail::makeExport(group, result);
    else if constexpr (std::is_lvalue_reference_v<T>
                       && ModuleFramework::IsExportedInterface<std::remove_reference_t<T>>::value)
        return ModuleFramework::Detail::makeExport(group, std::addressof(result));
    else if constexpr (ModuleFramework::Detail::IsExportPointerVector<std::remove_cvref_t<T>>::value)
        return ModuleFramework::Detail::wrapExportVector(group, result);
    else if constexpr (!std::is_lvalue_reference_v<T> && ModuleFramework::IsExportValue<std::remove_cvref_t<T>>::value)
        return std::remove_cvref_t<T>(std::forward<T>(result));
    else
        static_assert(!std::is_same_v<T, T>, "Unsupported module return type");
}
}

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
