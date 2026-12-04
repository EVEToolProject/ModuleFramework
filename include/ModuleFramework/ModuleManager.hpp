#pragma once

#include <ModuleFramework/Module.hpp>
#include <ModuleFramework/LibraryStatus.hpp>
#include <ModuleFramework/ExportAccess.hpp>

#include <new>

#include <initializer_list>

#include <filesystem>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <string_view>
#include <type_traits>
#include <utility>
#include <vector>

namespace ModuleFramework
{
struct ModuleInfo
{
    std::uint32_t id;
    std::optional<ModuleFramework::Version> version;
    std::filesystem::path path;
    ModuleFramework::LibraryStatus status;
    std::string statusError;
};

struct Result
{
    bool ok;
    std::string message;
};

class ModuleManager
{
public:
    static ModuleFramework::ModuleManager& instance();

    bool registerModules(std::initializer_list<std::uint32_t> ids);
    void addSearchPath(const std::filesystem::path& path);
    void addSearchPathsFromConfig(const std::filesystem::path& configFile);
    const std::vector<std::filesystem::path>& searchPaths() const noexcept;
    void shutdown();

    ModuleManager(const ModuleFramework::ModuleManager&) = delete;
    ModuleFramework::ModuleManager& operator=(const ModuleFramework::ModuleManager&) = delete;

    std::vector<ModuleFramework::ModuleInfo> modules() const;
    bool isLoaded(std::uint32_t id) const noexcept;
    ModuleFramework::Result load(std::uint32_t id, std::optional<ModuleFramework::Version> required = {});
    ModuleFramework::Result unload(std::uint32_t id);
    ModuleFramework::Result reload(std::uint32_t id, std::optional<ModuleFramework::Version> required = {});

    template<class Interface>
    ModuleFramework::Export<Interface> acquire(std::uint32_t id, ModuleFramework::Version required,
                                              void (*cleanup)(void*) noexcept, void* context)
    {
        auto entry = this->acquireExport(id, required, Interface::id, cleanup, context,
            [](std::shared_ptr<ModuleFramework::ExportGroup> group, void* object) noexcept
                -> std::unique_ptr<ModuleFramework::IExportEntry> {
                return std::unique_ptr<ModuleFramework::IExportEntry>(
                    new (std::nothrow) ModuleFramework::ExportEntry<Interface>(
                        std::move(group), static_cast<Interface*>(object)));
            });
        return ModuleFramework::Export<Interface>(
            std::static_pointer_cast<ModuleFramework::ExportEntry<Interface>>(std::move(entry)));
    }

private:
    ModuleManager();
    ~ModuleManager();

    std::shared_ptr<ModuleFramework::IExportEntry> acquireExport(
        std::uint32_t id, ModuleFramework::Version required, const char* interfaceId,
        void (*cleanup)(void*) noexcept, void* context,
        std::unique_ptr<ModuleFramework::IExportEntry> (*factory)(
            std::shared_ptr<ModuleFramework::ExportGroup>, void*) noexcept);

    struct State;
    std::unique_ptr<ModuleFramework::ModuleManager::State> state;
};
}
