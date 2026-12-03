#include <ModuleFramework/ModuleManager.hpp>

#include "RegisteredModule.hpp"
#include "LinuxNativeLibrary.hpp"

#include <algorithm>
#include <fstream>
#include <map>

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

std::shared_ptr<ModuleFramework::Detail::IExportCleanup> ModuleFramework::ModuleManager::acquireExport(
    std::uint32_t id, ModuleFramework::Version required, const char* interfaceId,
    void (*cleanup)(void*) noexcept, void* context,
    std::unique_ptr<ModuleFramework::Detail::IExportCleanup> (*factory)(
        std::shared_ptr<ModuleFramework::Detail::RegisteredModule>, void*,
        void (*)(void*) noexcept, void*) noexcept)
{
    const auto found = this->state->modules.find(id);
    if (this->state->destroying || found == this->state->modules.end())
        return {};

    return found->second->acquireExport(required, interfaceId, cleanup, context, factory);
}
