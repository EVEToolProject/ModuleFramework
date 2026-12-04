#pragma once

#include <ModuleFramework/ExportEntry.hpp>

#include <memory>
#include <utility>

namespace ModuleFramework
{
class ExportBase
{
public:
    ExportBase(const ModuleFramework::ExportBase&) = delete;
    ModuleFramework::ExportBase& operator=(const ModuleFramework::ExportBase&) = delete;

    void reset() noexcept;
    bool split(void (*cleanup)(void*) noexcept, void* context);
    bool changeGroup(const ModuleFramework::ExportBase& destination);
    bool mergeGroup(const ModuleFramework::ExportBase& source);

protected:
    ExportBase() noexcept = default;
    explicit ExportBase(std::shared_ptr<ModuleFramework::IExportEntry> reference) noexcept;
    ~ExportBase() = default;
    ExportBase(ModuleFramework::ExportBase&&) noexcept = default;
    ModuleFramework::ExportBase& operator=(ModuleFramework::ExportBase&&) noexcept = default;

    std::shared_ptr<ModuleFramework::IExportEntry> reference;
};

template<class Interface>
class Export : public ModuleFramework::ExportBase
{
public:
    Export() noexcept = default;
    explicit Export(std::shared_ptr<ModuleFramework::ExportEntry<Interface>> entry) noexcept
        : ModuleFramework::ExportBase(std::move(entry))
    {
    }

    Export(const ModuleFramework::Export<Interface>&) = delete;
    ModuleFramework::Export<Interface>& operator=(const ModuleFramework::Export<Interface>&) = delete;
    Export(ModuleFramework::Export<Interface>&&) noexcept = default;
    ModuleFramework::Export<Interface>& operator=(ModuleFramework::Export<Interface>&&) noexcept = default;

    [[nodiscard]] typename ModuleFramework::ExportEntry<Interface>::Access acquire() const noexcept;

    // Transfer this handle to a new independently cleaned group.
    [[nodiscard]] ModuleFramework::Export<Interface> extract(void (*cleanup)(void*) noexcept, void* context)
    {
        if (!this->split(cleanup, context))
            return {};
        return std::move(*this);
    }
};
}
