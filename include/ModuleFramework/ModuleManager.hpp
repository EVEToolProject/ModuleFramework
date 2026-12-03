#pragma once

#include <ModuleFramework/Module.hpp>
#include <ModuleFramework/LibraryStatus.hpp>
#include <ModuleFramework/ExportEntry.hpp>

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

template<class Interface>
class Export
{
public:
    Export() = default;
    explicit Export(std::shared_ptr<ModuleFramework::Detail::ExportEntry<Interface>> entry) noexcept
        : reference(std::move(entry))
    {
    }

    Export(const ModuleFramework::Export<Interface>&) = delete;
    ModuleFramework::Export<Interface>& operator=(const ModuleFramework::Export<Interface>&) = delete;
    Export(ModuleFramework::Export<Interface>&&) noexcept = default;
    ModuleFramework::Export<Interface>& operator=(ModuleFramework::Export<Interface>&& other) noexcept
    {
        if (this != &other)
        {
            this->reset();
            this->reference = std::move(other.reference);
        }
        return *this;
    }

    ~Export()
    {
        this->reset();
    }

    void reset() noexcept
    {
        if (this->reference)
            this->reference->release();
        this->reference.reset();
    }

    [[nodiscard]] ModuleFramework::ExportAccess<Interface> acquire() const noexcept
    {
        const auto entry = this->reference;
        return entry ? entry->acquire() : ModuleFramework::ExportAccess<Interface>{};
    }

private:
    std::shared_ptr<ModuleFramework::Detail::ExportEntry<Interface>> reference;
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
            [](std::shared_ptr<ModuleFramework::Detail::RegisteredModule> module, void* object,
               void (*cleanup)(void*) noexcept, void* context) noexcept
                -> std::unique_ptr<ModuleFramework::Detail::IExportCleanup> {
                return std::unique_ptr<ModuleFramework::Detail::IExportCleanup>(
                    new (std::nothrow) ModuleFramework::Detail::ExportEntry<Interface>(
                        std::move(module), static_cast<Interface*>(object), cleanup, context));
            });
        return ModuleFramework::Export<Interface>(
            std::static_pointer_cast<ModuleFramework::Detail::ExportEntry<Interface>>(std::move(entry)));
    }

private:
    ModuleManager();
    ~ModuleManager();

    std::shared_ptr<ModuleFramework::Detail::IExportCleanup> acquireExport(
        std::uint32_t id, ModuleFramework::Version required, const char* interfaceId,
        void (*cleanup)(void*) noexcept, void* context,
        std::unique_ptr<ModuleFramework::Detail::IExportCleanup> (*factory)(
            std::shared_ptr<ModuleFramework::Detail::RegisteredModule>, void*,
            void (*)(void*) noexcept, void*) noexcept);

    struct State;
    std::unique_ptr<ModuleFramework::ModuleManager::State> state;
};
}
