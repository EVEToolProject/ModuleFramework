#pragma once

#include "DynamicLibrary.hpp"
#include <ModuleFramework/ModuleManager.hpp>

namespace ModuleFramework::Detail
{
class RegisteredModule : public std::enable_shared_from_this<ModuleFramework::Detail::RegisteredModule>
{
public:
    RegisteredModule(std::shared_ptr<ModuleFramework::Detail::NativeLibrary> native, std::uint32_t id);
    ~RegisteredModule();
    void discover(const std::vector<std::filesystem::path>& directories);
    ModuleFramework::ModuleInfo info(std::uint32_t id) const;
    bool isLoaded() const noexcept;
    void blockOperations() noexcept;
    ModuleFramework::Result load(const std::vector<std::filesystem::path>& directories,
                                 std::optional<ModuleFramework::Version> required);
    ModuleFramework::Result unload();
    std::shared_ptr<ModuleFramework::Detail::IExportEntry> acquireExport(
        ModuleFramework::Version required, const char* interfaceId,
        void (*cleanup)(void*) noexcept, void* context,
        std::unique_ptr<ModuleFramework::Detail::IExportEntry> (*factory)(
            std::shared_ptr<ModuleFramework::Detail::ExportGroup>, void*) noexcept);
    ModuleFramework::Detail::ActiveCall acquireAccess() noexcept;
    std::shared_ptr<ModuleFramework::Detail::ExportGroup> createGroup(
        void (*cleanup)(void*) noexcept, void* context);

private:
    void destroyInstance() noexcept;
    std::shared_ptr<ModuleFramework::Detail::NativeLibrary> native;
    ModuleFramework::Detail::DynamicLibrary library;
    decltype(&::module_framework_destroy_v1) destroy = nullptr;
    ModuleFramework::Module* instance = nullptr;
    std::vector<std::weak_ptr<ModuleFramework::Detail::IExportCleanup>> exportGroups;
    ModuleFramework::Detail::ModuleAccessLock accessLock;
};

}
