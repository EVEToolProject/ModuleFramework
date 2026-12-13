#pragma once

#include <ModuleFramework/ModuleAccessLock.hpp>

#include <memory>

namespace ModuleFramework
{
class RegisteredModule;
class ExportGroup;

ModuleFramework::ActiveCall acquireModuleAccess(
    const std::shared_ptr<ModuleFramework::RegisteredModule>& module) noexcept;

// Requires active module access. Core owns the group control block and registry.
std::shared_ptr<ModuleFramework::ExportGroup> createExportGroup(
    const std::shared_ptr<ModuleFramework::RegisteredModule>& module,
    void (*cleanup)(void*) noexcept, void* context);

struct AcquiredExport
{
    std::shared_ptr<ModuleFramework::ExportGroup> group;
    void* object = nullptr;
    ModuleFramework::ActiveCall guard;
};

class ExportGroup final
{
public:
    ExportGroup(std::shared_ptr<ModuleFramework::RegisteredModule> module,
                void (*cleanup)(void*) noexcept, void* context) noexcept;

    ExportGroup(const ModuleFramework::ExportGroup&) = delete;
    ModuleFramework::ExportGroup& operator=(const ModuleFramework::ExportGroup&) = delete;

    void Cleanup() noexcept;
    const std::shared_ptr<ModuleFramework::RegisteredModule>& getModule() const noexcept;

private:
    std::shared_ptr<ModuleFramework::RegisteredModule> module;
    void (*cleanup)(void*) noexcept;
    void* context;
};
}
