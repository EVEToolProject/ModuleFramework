#pragma once

#include <ModuleFramework/Module.hpp>
#include <ModuleFramework/LibraryStatus.hpp>
#include <ModuleFramework/Export/Export.hpp>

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
        auto acquired = this->acquireExport(id, required, Interface::id, cleanup, context);
        return ModuleFramework::Export<Interface>(std::move(acquired.group),
            static_cast<Interface*>(acquired.object));
    }

    template<class Interface>
    bool acquireInto(ModuleFramework::Export<Interface>& destination, std::uint32_t id,
                     ModuleFramework::Version required, void (*cleanup)(void*) noexcept, void* context)
    {
        auto acquired = this->acquireExport(id, required, Interface::id, cleanup, context);
        return destination.initialize(std::move(acquired.group), static_cast<Interface*>(acquired.object));
    }

private:
    ModuleManager();
    ~ModuleManager();

    ModuleFramework::AcquiredExport acquireExport(
        std::uint32_t id, ModuleFramework::Version required, const char* interfaceId,
        void (*cleanup)(void*) noexcept, void* context);

    struct State;
    std::unique_ptr<ModuleFramework::ModuleManager::State> state;
};
}
