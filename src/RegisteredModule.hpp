#pragma once

#include "Library/DynamicLibrary.hpp"
#include <mutex>
#include <ModuleFramework/ModuleManager.hpp>

namespace ModuleFramework
{
// One registration per live consumer/module pair. The registry and consumer
// hold weak references so the last export automatically retires the group.
class ExportGroup::Registration final
{
public:
    Registration(std::shared_ptr<ModuleFramework::RegisteredModule> module,
                 ModuleFramework::ExportGroup& owner) noexcept;
    static std::shared_ptr<ModuleFramework::ExportGroup::Registration> current(
        ModuleFramework::ExportGroup& owner) noexcept;
    void bind(const std::shared_ptr<ModuleFramework::ExportGroup::Registration>& self) noexcept;
    void runCleanup() noexcept;
    void invalidate() noexcept;
    const std::shared_ptr<ModuleFramework::RegisteredModule>& getModule() const noexcept;
    void attach(ModuleFramework::ExportLink& entry) noexcept;

private:
    std::shared_ptr<ModuleFramework::RegisteredModule> module;
    ModuleFramework::ExportGroup* owner;
    ModuleFramework::ExportLink* first = nullptr;
};

class RegisteredModule : public std::enable_shared_from_this<ModuleFramework::RegisteredModule>
{
public:
    RegisteredModule(std::shared_ptr<ModuleFramework::NativeLibrary> native, std::uint32_t id);
    ~RegisteredModule();
    void discover(const std::vector<std::filesystem::path>& directories);
    ModuleFramework::ModuleInfo info(std::uint32_t id) const;
    bool isLoaded() const noexcept;
    void blockOperations() noexcept;
    ModuleFramework::Result load(const std::vector<std::filesystem::path>& directories,
                                 std::optional<ModuleFramework::Version> required);
    ModuleFramework::Result unload();
    ModuleFramework::RawExport acquireExport(
        ModuleFramework::Version required, const char* interfaceId,
        ModuleFramework::ExportGroup& consumer);
    ModuleFramework::ActiveCall acquireAccess() noexcept;
    std::shared_ptr<ModuleFramework::ExportGroup::Registration> createGroup(
        ModuleFramework::ExportGroup& consumer);

private:
    void destroyInstance() noexcept;
    std::shared_ptr<ModuleFramework::NativeLibrary> native;
    ModuleFramework::DynamicLibrary library;
    decltype(&::module_framework_destroy_v1) destroy = nullptr;
    ModuleFramework::Module* instance = nullptr;
    std::mutex registryMutex;
    std::vector<std::weak_ptr<ModuleFramework::ExportGroup::Registration>> exportGroups;
    ModuleFramework::ModuleAccessLock accessLock;
};

}
