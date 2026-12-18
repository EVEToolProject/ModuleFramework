#pragma once

#include <ModuleFramework/Module.hpp>
#include <ModuleFramework/LibraryStatus.hpp>
#include <ModuleFramework/Export/ExportGroup.hpp>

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
    template<class Interface>
    class Export;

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
    [[nodiscard]] std::unique_ptr<ModuleFramework::ModuleManager::Export<Interface>> acquire(
        std::uint32_t id, ModuleFramework::Version required, ModuleFramework::ExportGroup& consumer)
    {
        auto acquired = this->acquireExport(id, required, Interface::id, consumer);
        return ModuleFramework::ModuleManager::makeExport(
            std::move(acquired.group), static_cast<Interface*>(acquired.object));
    }

private:
    template<class Interface>
    struct AcquiredExport
    {
        explicit AcquiredExport(std::shared_ptr<ModuleFramework::ExportGroup::Registration> group, Interface* object) noexcept
            : group(std::move(group)), object(object)
        {
        }

        std::shared_ptr<ModuleFramework::ExportGroup::Registration> group;
        Interface* object;
    };

    template<class Interface>
    static std::unique_ptr<ModuleFramework::ModuleManager::Export<Interface>> makeExport(
        std::shared_ptr<ModuleFramework::ExportGroup::Registration> group, Interface* object)
    {
        if (!group || !object)
            return nullptr;
        return std::unique_ptr<ModuleFramework::ModuleManager::Export<Interface>>(
            new (std::nothrow) ModuleFramework::ModuleManager::Export<Interface>(
                ModuleFramework::ModuleManager::AcquiredExport<Interface>(std::move(group), object)));
    }

    template<class T>
    static auto wrapExportResult(const std::shared_ptr<ModuleFramework::ExportGroup::Registration>& group, T&& result);

    ModuleManager();
    ~ModuleManager();

    ModuleFramework::RawExport acquireExport(
        std::uint32_t id, ModuleFramework::Version required, const char* interfaceId,
        ModuleFramework::ExportGroup& consumer);

    struct State;
    std::unique_ptr<ModuleFramework::ModuleManager::State> state;
};

template<class Interface>
using Export = ModuleFramework::ModuleManager::Export<Interface>;
}

#include <ModuleFramework/Export/Export.hpp>
