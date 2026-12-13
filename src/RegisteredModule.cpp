#include "RegisteredModule.hpp"

#include <algorithm>

ModuleFramework::RegisteredModule::RegisteredModule(std::shared_ptr<ModuleFramework::NativeLibrary> native, std::uint32_t id)
    : native(std::move(native)), library(*this->native, id)
{
}

ModuleFramework::RegisteredModule::~RegisteredModule()
{
    this->destroyInstance();
}

void ModuleFramework::RegisteredModule::discover(const std::vector<std::filesystem::path>& directories)
{
    const ModuleFramework::ExclusiveAccess access(this->accessLock);
    if (access)
        this->library.discover(directories);
}

ModuleFramework::ModuleInfo ModuleFramework::RegisteredModule::info(std::uint32_t id) const
{
    std::string error;
    const auto status = this->library.status(error);
    return {id, this->library.version(), this->library.path(), status, std::move(error)};
}

bool ModuleFramework::RegisteredModule::isLoaded() const noexcept
{
    return this->instance != nullptr;
}

void ModuleFramework::RegisteredModule::blockOperations() noexcept
{
    this->accessLock.block();
}

ModuleFramework::ActiveCall ModuleFramework::RegisteredModule::acquireAccess() noexcept
{
    return ModuleFramework::ActiveCall(this->accessLock);
}

void ModuleFramework::RegisteredModule::destroyInstance() noexcept
{
    if (auto* object = std::exchange(this->instance, nullptr))
        this->destroy(object);
}

ModuleFramework::ActiveCall ModuleFramework::acquireModuleAccess(
    const std::shared_ptr<ModuleFramework::RegisteredModule>& module) noexcept
{
    return module ? module->acquireAccess() : ModuleFramework::ActiveCall{};
}

ModuleFramework::Result ModuleFramework::RegisteredModule::load(
    const std::vector<std::filesystem::path>& directories, std::optional<ModuleFramework::Version> required)
{
    const ModuleFramework::ExclusiveAccess access(this->accessLock);
    if (!access || this->instance)
        return {false, "The module is already loaded or busy."};
    if (!this->library.discover(directories))
    {
        return {false, this->library.error()};
    }
    if (required && !ModuleFramework::isCompatible(*this->library.version(), *required))
    {
        return {false, "The module version is incompatible."};
    }
    std::string error;
    if (!this->library.Load(&error))
    {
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

    return {true, "Loaded."};
}

ModuleFramework::Result ModuleFramework::RegisteredModule::unload()
{
    const ModuleFramework::ExclusiveAccess access(this->accessLock);
    if (!access)
        return {false, "The module has an active operation."};
    // Exclusive module access prevents new groups. Never hold the registry mutex
    // while invoking consumer code, and release every temporary group before checking.
    std::vector<std::weak_ptr<ModuleFramework::ExportGroup>> groups;
    {
        const std::lock_guard lock(this->registryMutex);
        groups = this->exportGroups;
    }
    for (const auto& reference : groups)
        if (const auto group = reference.lock())
            group->Cleanup();
    {
        const std::lock_guard lock(this->registryMutex);
        std::erase_if(this->exportGroups, [](const auto& reference) { return reference.expired(); });
        if (!this->exportGroups.empty())
            return {false, "Consumers still hold exported objects."};
    }

    this->destroyInstance();
    this->destroy = nullptr;
    if (!this->library.close())
    {
        return {false, this->library.error()};
    }

    std::string error;
    const auto status = this->library.status(error);
    if (!error.empty())
        return {false, std::move(error)};
    if (!ModuleFramework::hasStatus(status, ModuleFramework::LibraryStatus::NotMapped))
        return {false, "The library is still mapped by the dynamic loader."};
    return {true, "Unloaded."};
}

ModuleFramework::AcquiredExport ModuleFramework::RegisteredModule::acquireExport(
    ModuleFramework::Version required, const char* interfaceId,
    void (*cleanup)(void*) noexcept, void* context)
{
    ModuleFramework::ActiveCall call(this->accessLock);
    if (!call || !cleanup || !this->instance || !this->library.version()
        || !ModuleFramework::isCompatible(*this->library.version(), required))
        return {};

    const auto owner = this->weak_from_this().lock();
    if (!owner)
        return {};

    auto* object = this->instance->findExport(interfaceId);
    if (!object)
        return {};

    auto group = this->createGroup(cleanup, context);
    if (!group)
        return {};
    return {std::move(group), object, std::move(call)};
}

std::shared_ptr<ModuleFramework::ExportGroup> ModuleFramework::RegisteredModule::createGroup(
    void (*cleanup)(void*) noexcept, void* context)
{
    const auto owner = this->weak_from_this().lock();
    if (!owner || !cleanup)
        return {};

    auto group = std::make_shared<ModuleFramework::ExportGroup>(owner, cleanup, context);
    const std::lock_guard lock(this->registryMutex);
    std::erase_if(this->exportGroups, [](const auto& reference) { return reference.expired(); });
    this->exportGroups.push_back(group);
    return group;
}

std::shared_ptr<ModuleFramework::ExportGroup> ModuleFramework::createExportGroup(
    const std::shared_ptr<ModuleFramework::RegisteredModule>& module,
    void (*cleanup)(void*) noexcept, void* context)
{
    return module ? module->createGroup(cleanup, context) : nullptr;
}
