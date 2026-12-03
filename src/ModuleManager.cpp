#include <ModuleFramework/ModuleManager.hpp>

#include "DynamicLibrary.hpp"
#include "LinuxNativeLibrary.hpp"

#include <algorithm>
#include <fstream>
#include <map>

namespace ModuleFramework::Detail
{
class RegisteredModule : public std::enable_shared_from_this<ModuleFramework::Detail::RegisteredModule>
{
public:
    RegisteredModule(std::shared_ptr<ModuleFramework::Detail::NativeLibrary> native, std::uint32_t id)
        : native(std::move(native)), library(*this->native, id)
    {
    }

    ~RegisteredModule()
    {
        this->destroyInstance();
    }

    void discover(const std::vector<std::filesystem::path>& directories)
    {
        if (!this->changing)
            this->library.discover(directories);
    }

    ModuleFramework::ModuleInfo info(std::uint32_t id) const
    {
        std::string error;
        const auto status = this->library.status(error);
        return {id, this->library.version(), this->library.path(), status, std::move(error)};
    }

    bool isLoaded() const noexcept
    {
        return this->instance != nullptr;
    }

    void blockOperations() noexcept
    {
        this->changing = true;
    }

    ModuleFramework::Result load(const std::vector<std::filesystem::path>& directories,
                                 std::optional<ModuleFramework::Version> required);
    ModuleFramework::Result unload();
    std::shared_ptr<ModuleFramework::Detail::ExportEntry> acquireExport(
        ModuleFramework::Version required, const char* interfaceId,
        void (*cleanup)(void*) noexcept, void* context);

    bool visit(void* object, void* context, void (*visitor)(void*, void*) noexcept) noexcept
    {
        if (this->changing)
            return false;

        const ModuleFramework::Detail::RegisteredModule::ActiveCall call(*this);
        visitor(context, object);
        return true;
    }

private:
    class ActiveCall
    {
    public:
        explicit ActiveCall(ModuleFramework::Detail::RegisteredModule& module) noexcept
            : module(module)
        {
            ++this->module.activeCalls;
        }

        ~ActiveCall()
        {
            --this->module.activeCalls;
        }

        ActiveCall(const ModuleFramework::Detail::RegisteredModule::ActiveCall&) = delete;
        ModuleFramework::Detail::RegisteredModule::ActiveCall& operator=(
            const ModuleFramework::Detail::RegisteredModule::ActiveCall&) = delete;

    private:
        ModuleFramework::Detail::RegisteredModule& module;
    };

    void destroyInstance() noexcept
    {
        if (auto* object = std::exchange(this->instance, nullptr))
            this->destroy(object);
    }

    std::shared_ptr<ModuleFramework::Detail::NativeLibrary> native;
    ModuleFramework::Detail::DynamicLibrary library;
    decltype(&::module_framework_destroy_v1) destroy = nullptr;
    ModuleFramework::Module* instance = nullptr;
    std::vector<std::weak_ptr<ModuleFramework::Detail::ExportEntry>> exports;
    std::size_t activeCalls = 0;
    bool changing = false;
};

struct ExportEntry
{
    std::shared_ptr<ModuleFramework::Detail::RegisteredModule> module;
    void* object;
    void (*cleanup)(void*) noexcept;
    void* context;
};
}

bool ModuleFramework::Detail::visitExport(const std::shared_ptr<ModuleFramework::Detail::ExportEntry>& reference,
                                          void* context, void (*visitor)(void*, void*) noexcept) noexcept
{
    const auto entry = reference;
    return entry && entry->module->visit(entry->object, context, visitor);
}

ModuleFramework::Result ModuleFramework::Detail::RegisteredModule::load(
    const std::vector<std::filesystem::path>& directories, std::optional<ModuleFramework::Version> required)
{
    if (this->changing || this->instance)
        return {false, "The module is already loaded or busy."};
    this->changing = true;
    if (!this->library.discover(directories))
    {
        this->changing = false;
        return {false, this->library.error()};
    }
    if (required && !ModuleFramework::isCompatible(*this->library.version(), *required))
    {
        this->changing = false;
        return {false, "The module version is incompatible."};
    }
    std::string error;
    if (!this->library.Load(&error))
    {
        this->changing = false;
        return {false, std::move(error)};
    }

    const auto fail = [this](std::string message) {
        if (!this->library.close())
            message += " Close failed: " + this->library.error();
        else
        {
            std::string error;
            const auto status = this->library.status(error);
            if (!error.empty())
                message += " Mapping check failed: " + error;
            else if (!ModuleFramework::hasStatus(status, ModuleFramework::LibraryStatus::NotMapped))
                message += " The library is still mapped by the dynamic loader.";
        }
        this->destroy = nullptr;
        this->changing = false;
        return ModuleFramework::Result{false, std::move(message)};
    };

    const auto create = this->library.function<decltype(&::module_framework_create_v1)>(
        "module_framework_create_v1");
    this->destroy = this->library.function<decltype(&::module_framework_destroy_v1)>(
        "module_framework_destroy_v1");
    if (create && this->destroy)
        this->instance = create();
    if (!this->instance)
        return fail("The module could not be created.");

    this->changing = false;
    return {true, "Loaded."};
}

ModuleFramework::Result ModuleFramework::Detail::RegisteredModule::unload()
{
    if (this->changing || this->activeCalls != 0)
        return {false, "The module has an active operation."};

    this->changing = true;
    for (const auto& reference : this->exports)
    {
        if (const auto entry = reference.lock())
            entry->cleanup(entry->context);
    }
    std::erase_if(this->exports, [](const auto& reference) { return reference.expired(); });
    if (!this->exports.empty())
    {
        this->changing = false;
        return {false, "Consumers still hold exported objects."};
    }

    this->destroyInstance();
    this->destroy = nullptr;
    if (!this->library.close())
    {
        this->changing = false;
        return {false, this->library.error()};
    }

    this->changing = false;
    std::string error;
    const auto status = this->library.status(error);
    if (!error.empty())
        return {false, std::move(error)};
    if (!ModuleFramework::hasStatus(status, ModuleFramework::LibraryStatus::NotMapped))
        return {false, "The library is still mapped by the dynamic loader."};
    return {true, "Unloaded."};
}

std::shared_ptr<ModuleFramework::Detail::ExportEntry> ModuleFramework::Detail::RegisteredModule::acquireExport(
    ModuleFramework::Version required, const char* interfaceId,
    void (*cleanup)(void*) noexcept, void* context)
{
    if (!cleanup || this->changing || !this->instance || !this->library.version()
        || !ModuleFramework::isCompatible(*this->library.version(), required))
        return {};

    const auto owner = this->weak_from_this().lock();
    if (!owner)
        return {};

    const ModuleFramework::Detail::RegisteredModule::ActiveCall call(*this);
    auto* object = this->instance->findExport(interfaceId);
    if (!object)
        return {};

    auto entry = std::make_shared<ModuleFramework::Detail::ExportEntry>(owner, object, cleanup, context);
    std::erase_if(this->exports, [](const auto& reference) { return reference.expired(); });
    this->exports.push_back(entry);
    return entry;
}

struct ModuleFramework::ModuleManager::State
{
    std::shared_ptr<ModuleFramework::Detail::NativeLibrary> native = std::make_shared<ModuleFramework::Detail::LinuxNativeLibrary>();
    std::vector<std::filesystem::path> directories;
    std::map<std::uint32_t, std::shared_ptr<ModuleFramework::Detail::RegisteredModule>, std::less<>> modules;
    bool destroying = false;
};

ModuleFramework::ModuleManager& ModuleFramework::ModuleManager::instance()
{
    static ModuleFramework::ModuleManager manager;
    return manager;
}

ModuleFramework::ModuleManager::ModuleManager()
    : state(std::make_unique<ModuleFramework::ModuleManager::State>())
{
}

ModuleFramework::ModuleManager::~ModuleManager()
{
    this->shutdown();
}

bool ModuleFramework::ModuleManager::registerModules(std::initializer_list<std::uint32_t> ids)
{
    if (this->state->destroying || std::ranges::find(ids, 0u) != ids.end())
        return false;

    for (const auto id : ids)
    {
        if (this->state->modules.contains(id))
            continue;

        auto module = std::make_shared<ModuleFramework::Detail::RegisteredModule>(this->state->native, id);
        module->discover(this->state->directories);
        this->state->modules.emplace(id, std::move(module));
    }
    return true;
}

void ModuleFramework::ModuleManager::addSearchPath(const std::filesystem::path& path)
{
    if (this->state->destroying || path.empty())
        return;

    std::error_code error;
    const auto absolute = std::filesystem::absolute(path, error).lexically_normal();
    if (error || std::ranges::find(this->state->directories, absolute) != this->state->directories.end())
        return;

    this->state->directories.push_back(absolute);
    for (const auto& [id, module] : this->state->modules)
    {
        module->discover(this->state->directories);
    }
}

void ModuleFramework::ModuleManager::addSearchPathsFromConfig(const std::filesystem::path& configFile)
{
    std::ifstream config(configFile);
    std::string line;
    while (std::getline(config, line))
    {
        const auto start = line.find_first_not_of(" \t\r");
        if (start == std::string::npos || line[start] == '#')
            continue;
        const auto end = line.find_last_not_of(" \t\r");
        this->addSearchPath(configFile.parent_path() / line.substr(start, end - start + 1));
    }
}

const std::vector<std::filesystem::path>& ModuleFramework::ModuleManager::searchPaths() const noexcept
{
    return this->state->directories;
}

void ModuleFramework::ModuleManager::shutdown()
{
    if (this->state->destroying)
        return;

    this->state->destroying = true;
    for (const auto& [id, module] : this->state->modules)
        this->unload(id);
    for (const auto& [id, module] : this->state->modules)
        module->blockOperations();
}

std::vector<ModuleFramework::ModuleInfo> ModuleFramework::ModuleManager::modules() const
{
    std::vector<ModuleFramework::ModuleInfo> modules;
    modules.reserve(this->state->modules.size());
    for (const auto& [id, module] : this->state->modules)
    {
        modules.push_back(module->info(id));
    }
    return modules;
}

bool ModuleFramework::ModuleManager::isLoaded(std::uint32_t id) const noexcept
{
    const auto found = this->state->modules.find(id);
    return found != this->state->modules.end() && found->second->isLoaded();
}

ModuleFramework::Result ModuleFramework::ModuleManager::load(
    std::uint32_t id, std::optional<ModuleFramework::Version> required)
{
    if (this->state->destroying)
        return {false, "The module manager is shutting down."};

    const auto found = this->state->modules.find(id);
    if (found == this->state->modules.end())
        return {false, "Module not registered."};

    return found->second->load(this->state->directories, required);
}

ModuleFramework::Result ModuleFramework::ModuleManager::unload(std::uint32_t id)
{
    const auto found = this->state->modules.find(id);
    if (found == this->state->modules.end())
        return {false, "Module not registered."};

    return found->second->unload();
}

ModuleFramework::Result ModuleFramework::ModuleManager::reload(
    std::uint32_t id, std::optional<ModuleFramework::Version> required)
{
    auto result = this->unload(id);
    return result.ok ? this->load(id, required) : result;
}

std::shared_ptr<ModuleFramework::Detail::ExportEntry> ModuleFramework::ModuleManager::acquireExport(
    std::uint32_t id, ModuleFramework::Version required, const char* interfaceId,
    void (*cleanup)(void*) noexcept, void* context)
{
    const auto found = this->state->modules.find(id);
    if (this->state->destroying || found == this->state->modules.end())
        return {};

    return found->second->acquireExport(required, interfaceId, cleanup, context);
}
