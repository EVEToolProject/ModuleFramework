#pragma once

#include "Library/DynamicLibrary.hpp"
#include <mutex>
#include <ModuleFramework/ModuleManager.hpp>

namespace ModuleFramework
{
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
    ModuleFramework::AcquiredExport acquireExport(
        ModuleFramework::Version required, const char* interfaceId,
        void (*cleanup)(void*) noexcept, void* context);
    ModuleFramework::ActiveCall acquireAccess() noexcept;
    std::shared_ptr<ModuleFramework::ExportGroup> createGroup(
        void (*cleanup)(void*) noexcept, void* context);

private:
    void destroyInstance() noexcept;
    std::shared_ptr<ModuleFramework::NativeLibrary> native;
    ModuleFramework::DynamicLibrary library;
    decltype(&::module_framework_destroy_v1) destroy = nullptr;
    ModuleFramework::Module* instance = nullptr;
    std::mutex registryMutex;
    std::vector<std::weak_ptr<ModuleFramework::ExportGroup>> exportGroups;
    ModuleFramework::ModuleAccessLock accessLock;
};

}
