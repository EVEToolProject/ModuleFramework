#pragma once

#include <ModuleFramework/ExportEntry.hpp>

#include <memory>
#include <utility>

namespace ModuleFramework::Detail
{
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
}

namespace ModuleFramework
{
template<class Interface>
class ExportAccess;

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
