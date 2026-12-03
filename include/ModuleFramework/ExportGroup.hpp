#pragma once

#include <ModuleFramework/ModuleAccessLock.hpp>

#include <memory>
#include <vector>

namespace ModuleFramework::Detail
{
class RegisteredModule;
class ExportGroup;

ModuleFramework::Detail::ActiveCall acquireModuleAccess(
    const std::shared_ptr<ModuleFramework::Detail::RegisteredModule>& module) noexcept;

std::shared_ptr<ModuleFramework::Detail::ExportGroup> createExportGroup(
    const std::shared_ptr<ModuleFramework::Detail::RegisteredModule>& module,
    void (*cleanup)(void*) noexcept, void* context);

class IExportCleanup
{
public:
    virtual ~IExportCleanup() = default;
    virtual bool Cleanup() noexcept = 0;
};

class IExportEntry
{
public:
    explicit IExportEntry(std::shared_ptr<ModuleFramework::Detail::ExportGroup> group) noexcept;
    virtual ~IExportEntry();

    IExportEntry(const ModuleFramework::Detail::IExportEntry&) = delete;
    ModuleFramework::Detail::IExportEntry& operator=(const ModuleFramework::Detail::IExportEntry&) = delete;

    std::shared_ptr<ModuleFramework::Detail::ExportGroup> getGroup() const noexcept;
    void setGroup(std::shared_ptr<ModuleFramework::Detail::ExportGroup> group) noexcept;

private:
    std::shared_ptr<ModuleFramework::Detail::ExportGroup> group;
};

class ExportGroup final : public ModuleFramework::Detail::IExportCleanup,
                          public std::enable_shared_from_this<ModuleFramework::Detail::ExportGroup>
{
public:
    ExportGroup(std::shared_ptr<ModuleFramework::Detail::RegisteredModule> module,
                void (*cleanup)(void*) noexcept, void* context) noexcept;

    ExportGroup(const ModuleFramework::Detail::ExportGroup&) = delete;
    ModuleFramework::Detail::ExportGroup& operator=(const ModuleFramework::Detail::ExportGroup&) = delete;

    bool Cleanup() noexcept override;
    std::shared_ptr<ModuleFramework::Detail::RegisteredModule> getModule() const noexcept;
    std::shared_ptr<ModuleFramework::Detail::IExportEntry> addEntry(
        std::unique_ptr<ModuleFramework::Detail::IExportEntry> entry);
    bool adopt(const std::shared_ptr<ModuleFramework::Detail::IExportEntry>& entry);
    bool mergeFrom(ModuleFramework::Detail::ExportGroup& source);

private:
    void prune() noexcept;

    std::shared_ptr<ModuleFramework::Detail::RegisteredModule> module;
    void (*cleanup)(void*) noexcept;
    void* context;
    std::vector<std::weak_ptr<ModuleFramework::Detail::IExportEntry>> exports;
};
}
