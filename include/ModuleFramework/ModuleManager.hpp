#pragma once

#include <ModuleFramework/Module.hpp>
#include <ModuleFramework/LibraryStatus.hpp>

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
    std::string id;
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

namespace Detail
{
struct ExportEntry;

bool visitExport(const std::shared_ptr<ModuleFramework::Detail::ExportEntry>& reference,
                 void* context, void (*visitor)(void*, void*) noexcept) noexcept;
}

template<class Interface>
class Export
{
public:
    Export() = default;
    explicit Export(std::shared_ptr<ModuleFramework::Detail::ExportEntry> entry) noexcept
        : reference(std::move(entry))
    {
    }

    Export(const ModuleFramework::Export<Interface>&) = delete;
    ModuleFramework::Export<Interface>& operator=(const ModuleFramework::Export<Interface>&) = delete;
    Export(ModuleFramework::Export<Interface>&&) noexcept = default;
    ModuleFramework::Export<Interface>& operator=(ModuleFramework::Export<Interface>&&) noexcept = default;

    void reset() noexcept
    {
        this->reference.reset();
    }

    template<class Visitor>
    bool visit(Visitor&& visitor) const noexcept
    {
        static_assert(std::is_nothrow_invocable_v<Visitor, Interface&>);
        auto invoke = [&visitor](void* object) noexcept {
            std::invoke(std::forward<Visitor>(visitor), *static_cast<Interface*>(object));
        };
        return ModuleFramework::Detail::visitExport(this->reference, &invoke, [](void* context, void* object) noexcept {
            (*static_cast<decltype(invoke)*>(context))(object);
        });
    }

private:
    std::shared_ptr<ModuleFramework::Detail::ExportEntry> reference;
};

class ModuleManager
{
public:
    static ModuleFramework::ModuleManager& instance();

    bool registerModules(std::initializer_list<std::string_view> ids);
    void addSearchPath(const std::filesystem::path& path);
    void addSearchPathsFromConfig(const std::filesystem::path& configFile);
    const std::vector<std::filesystem::path>& searchPaths() const noexcept;
    void shutdown();

    ModuleManager(const ModuleFramework::ModuleManager&) = delete;
    ModuleFramework::ModuleManager& operator=(const ModuleFramework::ModuleManager&) = delete;

    std::vector<ModuleFramework::ModuleInfo> modules() const;
    bool isLoaded(std::string_view id) const noexcept;
    ModuleFramework::Result load(std::string_view id, std::optional<ModuleFramework::Version> required = {});
    ModuleFramework::Result unload(std::string_view id);
    ModuleFramework::Result reload(std::string_view id, std::optional<ModuleFramework::Version> required = {});

    template<class Interface>
    ModuleFramework::Export<Interface> acquire(std::string_view id, ModuleFramework::Version required,
                                              void (*cleanup)(void*) noexcept, void* context)
    {
        return ModuleFramework::Export<Interface>(this->acquireExport(id, required, Interface::id, cleanup, context));
    }

private:
    ModuleManager();
    ~ModuleManager();

    std::shared_ptr<ModuleFramework::Detail::ExportEntry> acquireExport(
        std::string_view id, ModuleFramework::Version required, const char* interfaceId,
        void (*cleanup)(void*) noexcept, void* context);

    struct State;
    std::unique_ptr<ModuleFramework::ModuleManager::State> state;
};
}
