#pragma once

#include <ModuleFramework/ModuleAccessLock.hpp>

#include <memory>
#include <vector>

namespace ModuleFramework
{
class RegisteredModule;
class ExportGroup;

ModuleFramework::ActiveCall acquireModuleAccess(
    const std::shared_ptr<ModuleFramework::RegisteredModule>& module) noexcept;

std::shared_ptr<ModuleFramework::ExportGroup> createExportGroup(
    const std::shared_ptr<ModuleFramework::RegisteredModule>& module,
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
    explicit IExportEntry(std::shared_ptr<ModuleFramework::ExportGroup> group) noexcept;
    virtual ~IExportEntry();

    IExportEntry(const ModuleFramework::IExportEntry&) = delete;
    ModuleFramework::IExportEntry& operator=(const ModuleFramework::IExportEntry&) = delete;

    std::shared_ptr<ModuleFramework::ExportGroup> getGroup() const noexcept;
    void setGroup(std::shared_ptr<ModuleFramework::ExportGroup> group) noexcept;

private:
    std::shared_ptr<ModuleFramework::ExportGroup> group;
};

class ExportGroup final : public ModuleFramework::IExportCleanup,
                          public std::enable_shared_from_this<ModuleFramework::ExportGroup>
{
public:
    ExportGroup(std::shared_ptr<ModuleFramework::RegisteredModule> module,
                void (*cleanup)(void*) noexcept, void* context) noexcept;

    ExportGroup(const ModuleFramework::ExportGroup&) = delete;
    ModuleFramework::ExportGroup& operator=(const ModuleFramework::ExportGroup&) = delete;

    bool Cleanup() noexcept override;
    std::shared_ptr<ModuleFramework::RegisteredModule> getModule() const noexcept;
    std::shared_ptr<ModuleFramework::IExportEntry> addEntry(
        std::unique_ptr<ModuleFramework::IExportEntry> entry);
    bool adopt(const std::shared_ptr<ModuleFramework::IExportEntry>& entry);
    bool mergeFrom(ModuleFramework::ExportGroup& source);

private:
    void prune() noexcept;

    std::shared_ptr<ModuleFramework::RegisteredModule> module;
    void (*cleanup)(void*) noexcept;
    void* context;
    std::vector<std::weak_ptr<ModuleFramework::IExportEntry>> exports;
};
}
