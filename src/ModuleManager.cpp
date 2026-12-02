#include <ModuleFramework/ModuleManager.hpp>

#include "DynamicLibrary.hpp"
#include "LinuxNativeLibrary.hpp"

#include <algorithm>
#include <fstream>
#include <map>
#include <cctype>

namespace ModuleFramework::Detail
{
struct RegisteredModule
{
    RegisteredModule(std::shared_ptr<ModuleFramework::Detail::NativeLibrary> native, std::string id)
        : native(std::move(native)), library(*this->native, std::move(id))
    {
    }

    ~RegisteredModule()
    {
        this->destroyInstance();
    }

    void destroyInstance() noexcept
    {
        if (auto* object = std::exchange(this->instance, nullptr))
            this->destroy(object);
    }

    std::shared_ptr<ModuleFramework::Detail::NativeLibrary> native;
    ModuleFramework::Detail::DynamicLibrary library;
    std::optional<ModuleFramework::Version> version;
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

namespace
{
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

    ActiveCall(const ::ActiveCall&) = delete;
    ::ActiveCall& operator=(const ::ActiveCall&) = delete;

private:
    ModuleFramework::Detail::RegisteredModule& module;
};

const ModuleFramework::Metadata* readMetadata(ModuleFramework::Detail::DynamicLibrary& library)
{
    const auto metadata = library.function<decltype(&::module_framework_metadata_v1)>(
        "module_framework_metadata_v1");
    const auto* info = metadata ? metadata() : nullptr;
    return info && info->id && *info->id ? info : nullptr;
}

bool validId(std::string_view id) noexcept
{
    return !id.empty() && id != "." && id != ".." && std::ranges::all_of(id, [](unsigned char character) {
        return (character >= 'a' && character <= 'z') || (character >= 'A' && character <= 'Z')
            || (character >= '0' && character <= '9') || character == '_' || character == '-' || character == '.';
    });
}
}

bool ModuleFramework::Detail::visitExport(const std::shared_ptr<ModuleFramework::Detail::ExportEntry>& reference,
                                          void* context, void (*visitor)(void*, void*) noexcept) noexcept
{
    const auto entry = reference;
    if (!entry || entry->module->changing)
        return false;

    const ::ActiveCall call(*entry->module);
    visitor(context, entry->object);
    return true;
}

struct ModuleFramework::ModuleManager::State
{
    std::shared_ptr<ModuleFramework::Detail::NativeLibrary> native = std::make_shared<ModuleFramework::Detail::LinuxNativeLibrary>();
    std::vector<std::filesystem::path> directories;
    std::map<std::string, std::shared_ptr<ModuleFramework::Detail::RegisteredModule>, std::less<>> modules;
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

bool ModuleFramework::ModuleManager::registerModules(std::initializer_list<std::string_view> ids)
{
    if (this->state->destroying || !std::ranges::all_of(ids, ::validId))
        return false;

    for (const auto id : ids)
    {
        if (this->state->modules.contains(id))
            continue;

        auto module = std::make_shared<ModuleFramework::Detail::RegisteredModule>(this->state->native, std::string(id));
        module->library.discover(this->state->directories);
        this->state->modules.emplace(std::string(id), std::move(module));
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
        if (!module->changing)
            module->library.discover(this->state->directories);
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
        module->changing = true;
}

std::vector<ModuleFramework::ModuleInfo> ModuleFramework::ModuleManager::modules() const
{
    std::vector<ModuleFramework::ModuleInfo> modules;
    modules.reserve(this->state->modules.size());
    for (const auto& [id, module] : this->state->modules)
    {
        std::string error;
        const auto status = module->library.status(error);
        modules.push_back({id, module->version, module->library.path(), status, std::move(error)});
    }
    return modules;
}

bool ModuleFramework::ModuleManager::isLoaded(std::string_view id) const noexcept
{
    const auto found = this->state->modules.find(id);
    return found != this->state->modules.end() && found->second->instance;
}

ModuleFramework::Result ModuleFramework::ModuleManager::load(
    std::string_view id, std::optional<ModuleFramework::Version> required)
{
    if (this->state->destroying)
        return {false, "The module manager is shutting down."};

    const auto found = this->state->modules.find(id);
    if (found == this->state->modules.end())
        return {false, "Module not registered."};

    auto& module = *found->second;
    if (module.changing || module.instance)
        return {false, "The module is already loaded or busy."};
    std::string error;
    const auto status = module.library.status(error);
    if (!error.empty())
        return {false, std::move(error)};
    if (ModuleFramework::hasStatus(status, ModuleFramework::LibraryStatus::Opened))
        return {false, "The previous library handle is still open; retry Unload."};
    if (ModuleFramework::hasStatus(status, ModuleFramework::LibraryStatus::Found)
        && !ModuleFramework::hasStatus(status, ModuleFramework::LibraryStatus::NotMapped))
        return {false, "The previous library is still mapped by the dynamic loader."};

    module.changing = true;
    module.version.reset();
    if (!module.library.discover(this->state->directories) || !module.library.open())
    {
        module.changing = false;
        return {false, module.library.error()};
    }

    const auto fail = [&module](std::string message) {
        if (!module.library.close())
            message += " Close failed: " + module.library.error();
        else
        {
            std::string error;
            const auto status = module.library.status(error);
            if (!error.empty())
                message += " Mapping check failed: " + error;
            else if (ModuleFramework::hasStatus(status, ModuleFramework::LibraryStatus::Found)
                && !ModuleFramework::hasStatus(status, ModuleFramework::LibraryStatus::NotMapped))
                message += " The library is still mapped by the dynamic loader.";
        }
        module.destroy = nullptr;
        module.changing = false;
        return ModuleFramework::Result{false, std::move(message)};
    };

    const auto* metadata = ::readMetadata(module.library);
    if (!metadata || found->first != metadata->id)
        return fail("The binary's module identity does not match registration.");

    module.version = metadata->version;
    if (required && !ModuleFramework::isCompatible(*module.version, *required))
        return fail("The module version is incompatible.");

    const auto create = module.library.function<decltype(&::module_framework_create_v1)>(
        "module_framework_create_v1");
    module.destroy = module.library.function<decltype(&::module_framework_destroy_v1)>(
        "module_framework_destroy_v1");
    if (create && module.destroy)
        module.instance = create();
    if (!module.instance)
        return fail("The module could not be created.");

    module.changing = false;
    return {true, "Loaded."};
}

ModuleFramework::Result ModuleFramework::ModuleManager::unload(std::string_view id)
{
    const auto found = this->state->modules.find(id);
    if (found == this->state->modules.end())
        return {false, "Module not registered."};

    auto& module = *found->second;
    if (module.changing || module.activeCalls != 0)
        return {false, "The module has an active operation."};

    module.changing = true;
    for (const auto& reference : module.exports)
    {
        if (const auto entry = reference.lock())
            entry->cleanup(entry->context);
    }
    std::erase_if(module.exports, [](const auto& reference) { return reference.expired(); });
    if (!module.exports.empty())
    {
        module.changing = false;
        return {false, "Consumers still hold exported objects."};
    }

    module.destroyInstance();
    module.destroy = nullptr;
    if (!module.library.close())
    {
        module.changing = false;
        return {false, module.library.error()};
    }

    module.changing = false;
    std::string error;
    const auto status = module.library.status(error);
    if (!error.empty())
        return {false, std::move(error)};
    if (ModuleFramework::hasStatus(status, ModuleFramework::LibraryStatus::Found)
        && !ModuleFramework::hasStatus(status, ModuleFramework::LibraryStatus::NotMapped))
        return {false, "The library is still mapped by the dynamic loader."};
    return {true, "Unloaded."};
}

ModuleFramework::Result ModuleFramework::ModuleManager::reload(
    std::string_view id, std::optional<ModuleFramework::Version> required)
{
    auto result = this->unload(id);
    return result.ok ? this->load(id, required) : result;
}

std::shared_ptr<ModuleFramework::Detail::ExportEntry> ModuleFramework::ModuleManager::acquireExport(
    std::string_view id, ModuleFramework::Version required, const char* interfaceId,
    void (*cleanup)(void*) noexcept, void* context)
{
    const auto found = this->state->modules.find(id);
    if (this->state->destroying || !cleanup || found == this->state->modules.end())
        return {};

    const auto& module = found->second;
    if (module->changing || !module->instance || !module->version
        || !ModuleFramework::isCompatible(*module->version, required))
        return {};

    const ::ActiveCall call(*module);
    auto* object = module->instance->findExport(interfaceId);
    if (!object)
        return {};

    auto entry = std::make_shared<ModuleFramework::Detail::ExportEntry>(module, object, cleanup, context);
    std::erase_if(module->exports, [](const auto& reference) { return reference.expired(); });
    module->exports.push_back(entry);
    return entry;
}
