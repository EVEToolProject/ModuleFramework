#include <ModuleFramework/ModuleManager.hpp>

#include "Library.hpp"

#include <algorithm>
#include <fstream>
#include <map>
#include <set>

namespace ModuleFramework::Detail
{
struct LoadedModule
{
    ~LoadedModule()
    {
        this->destroyInstance();
    }

    void destroyInstance() noexcept
    {
        if (auto* object = std::exchange(this->instance, nullptr))
            this->destroy(object);
    }

    ModuleFramework::Detail::Library library;
    decltype(&::module_framework_destroy_v1) destroy = nullptr;
    ModuleFramework::Module* instance = nullptr;
    std::vector<std::weak_ptr<ModuleFramework::Detail::ExportEntry>> exports;
    std::size_t activeCalls = 0;
    bool changing = true;
};

struct ExportEntry
{
    std::shared_ptr<ModuleFramework::Detail::LoadedModule> module;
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
    explicit ActiveCall(ModuleFramework::Detail::LoadedModule& module) noexcept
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
    ModuleFramework::Detail::LoadedModule& module;
};

const ModuleFramework::Metadata* readMetadata(const ModuleFramework::Detail::Library& library) noexcept
{
    const auto metadata = library.function<decltype(&::module_framework_metadata_v1)>(
        "module_framework_metadata_v1");
    const auto* info = metadata ? metadata() : nullptr;
    return info && info->id && *info->id ? info : nullptr;
}

std::vector<std::filesystem::path> searchDirectories(const std::filesystem::path& defaultDirectory,
                                                     const std::filesystem::path& configFile)
{
    std::vector<std::filesystem::path> directories{defaultDirectory};
    if (configFile.empty())
        return directories;

    std::ifstream config(configFile);
    std::string line;
    while (std::getline(config, line))
    {
        const auto start = line.find_first_not_of(" \t\r");
        if (start == std::string::npos || line[start] == '#')
            continue;
        const auto end = line.find_last_not_of(" \t\r");
        directories.push_back(configFile.parent_path() / line.substr(start, end - start + 1));
    }
    return directories;
}

std::vector<ModuleFramework::ModuleInfo> discover(const std::filesystem::path& defaultDirectory,
                                                  const std::filesystem::path& configFile)
{
    std::vector<ModuleFramework::ModuleInfo> modules;
    std::set<std::filesystem::path> seen;
    for (const auto& directory : ::searchDirectories(defaultDirectory, configFile))
    {
        std::vector<std::filesystem::path> candidates;
        std::error_code error;
        for (std::filesystem::directory_iterator item(directory, error), end;
             !error && item != end; item.increment(error))
        {
            if (item->path().extension() == ".so")
                candidates.push_back(item->path());
        }
        std::ranges::sort(candidates);
        for (const auto& candidate : candidates)
        {
            const auto canonical = std::filesystem::canonical(candidate, error);
            if (error || !std::filesystem::is_regular_file(canonical, error) || !seen.insert(canonical).second)
                continue;
            auto path = std::filesystem::absolute(candidate, error);
            if (error)
                continue;

            ModuleFramework::Detail::Library library;
            if (!library.open(path))
                continue;
            const auto* info = ::readMetadata(library);
            if (!info)
                continue;
            ModuleFramework::ModuleInfo module{info->id, info->version, std::move(path)};
            if (library.close() && std::ranges::find(modules, module.id, &ModuleFramework::ModuleInfo::id) == modules.end())
                modules.push_back(std::move(module));
        }
    }
    return modules;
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
    std::vector<ModuleFramework::ModuleInfo> modules;
    std::map<std::string, std::shared_ptr<ModuleFramework::Detail::LoadedModule>, std::less<>> loaded;
    bool destroying = false;
};

ModuleFramework::ModuleManager::ModuleManager(const std::filesystem::path& defaultDirectory,
                                               const std::filesystem::path& configFile)
    : state(std::make_unique<ModuleFramework::ModuleManager::State>())
{
    this->state->modules = ::discover(defaultDirectory, configFile);
}

ModuleFramework::ModuleManager::~ModuleManager()
{
    this->state->destroying = true;
    for (const auto& info : this->state->modules)
        this->unload(info.id);
    for (const auto& [id, module] : this->state->loaded)
        module->changing = true;
}

const std::vector<ModuleFramework::ModuleInfo>& ModuleFramework::ModuleManager::modules() const noexcept
{
    return this->state->modules;
}

bool ModuleFramework::ModuleManager::isLoaded(std::string_view id) const noexcept
{
    const auto found = this->state->loaded.find(id);
    return found != this->state->loaded.end() && found->second->instance;
}

ModuleFramework::Result ModuleFramework::ModuleManager::load(
    std::string_view id, std::optional<ModuleFramework::Version> required)
{
    if (this->state->destroying)
        return {false, "The module manager is shutting down."};

    const auto info = std::ranges::find(this->state->modules, id, &ModuleFramework::ModuleInfo::id);
    if (info == this->state->modules.end())
        return {false, "Module not found."};

    const auto existing = this->state->loaded.find(id);
    if (existing != this->state->loaded.end())
    {
        if (existing->second->instance || existing->second->changing)
            return {false, "The module is already loaded or busy."};
        const auto result = this->unload(id);
        if (!result.ok)
            return result;
    }

    auto module = std::make_shared<ModuleFramework::Detail::LoadedModule>();
    auto& loaded = this->state->loaded;
    const auto position = loaded.emplace(info->id, module).first;
    if (!module->library.open(info->path))
    {
        loaded.erase(position);
        return {false, module->library.error()};
    }

    const auto* metadata = ::readMetadata(module->library);
    if (!metadata || info->id != metadata->id)
    {
        loaded.erase(position);
        return {false, "The binary's module identity does not match discovery."};
    }

    info->version = metadata->version;
    if (required && !ModuleFramework::isCompatible(info->version, *required))
    {
        loaded.erase(position);
        return {false, "The module version is incompatible."};
    }

    const auto create = module->library.function<decltype(&::module_framework_create_v1)>(
        "module_framework_create_v1");
    module->destroy = module->library.function<decltype(&::module_framework_destroy_v1)>(
        "module_framework_destroy_v1");
    if (create && module->destroy)
        module->instance = create();
    if (!module->instance)
    {
        loaded.erase(position);
        return {false, "The module could not be created."};
    }

    module->changing = false;
    return {true, "Loaded."};
}

ModuleFramework::Result ModuleFramework::ModuleManager::unload(std::string_view id)
{
    const auto found = this->state->loaded.find(id);
    if (found == this->state->loaded.end())
        return {true, "Unloaded."};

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
    if (!module.library.close())
    {
        module.changing = false;
        return {false, module.library.error()};
    }
    this->state->loaded.erase(found);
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
    const auto found = this->state->loaded.find(id);
    if (this->state->destroying || !cleanup || found == this->state->loaded.end())
        return {};

    const auto& module = found->second;
    if (module->changing || !module->instance)
        return {};

    const auto info = std::ranges::find(this->state->modules, id, &ModuleFramework::ModuleInfo::id);
    if (!ModuleFramework::isCompatible(info->version, required))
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
