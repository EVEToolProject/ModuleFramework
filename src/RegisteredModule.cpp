#include "RegisteredModule.hpp"

#include <algorithm>

ModuleFramework::Detail::RegisteredModule::RegisteredModule(std::shared_ptr<ModuleFramework::Detail::NativeLibrary> native, std::uint32_t id)
    : native(std::move(native)), library(*this->native, id)
{
}

ModuleFramework::Detail::RegisteredModule::~RegisteredModule()
{
    this->destroyInstance();
}

void ModuleFramework::Detail::RegisteredModule::discover(const std::vector<std::filesystem::path>& directories)
{
    const ModuleFramework::Detail::ExclusiveAccess access(this->accessLock);
    if (access)
        this->library.discover(directories);
}

ModuleFramework::ModuleInfo ModuleFramework::Detail::RegisteredModule::info(std::uint32_t id) const
{
    std::string error;
    const auto status = this->library.status(error);
    return {id, this->library.version(), this->library.path(), status, std::move(error)};
}

bool ModuleFramework::Detail::RegisteredModule::isLoaded() const noexcept
{
    return this->instance != nullptr;
}

void ModuleFramework::Detail::RegisteredModule::blockOperations() noexcept
{
    this->accessLock.block();
}

ModuleFramework::Detail::ActiveCall ModuleFramework::Detail::RegisteredModule::acquireAccess() noexcept
{
    return ModuleFramework::Detail::ActiveCall(this->accessLock);
}

void ModuleFramework::Detail::RegisteredModule::destroyInstance() noexcept
{
    if (auto* object = std::exchange(this->instance, nullptr))
        this->destroy(object);
}

ModuleFramework::Detail::ActiveCall ModuleFramework::Detail::acquireModuleAccess(
    const std::shared_ptr<ModuleFramework::Detail::RegisteredModule>& module) noexcept
{
    return module ? module->acquireAccess() : ModuleFramework::Detail::ActiveCall{};
}

ModuleFramework::Result ModuleFramework::Detail::RegisteredModule::load(
    const std::vector<std::filesystem::path>& directories, std::optional<ModuleFramework::Version> required)
{
    const ModuleFramework::Detail::ExclusiveAccess access(this->accessLock);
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

ModuleFramework::Result ModuleFramework::Detail::RegisteredModule::unload()
{
    const ModuleFramework::Detail::ExclusiveAccess access(this->accessLock);
    if (!access)
        return {false, "The module has an active operation."};
    bool cleaned = true;
    for (const auto& reference : this->exportGroups)
    {
        if (const auto entry = reference.lock())
        {
            if (!entry->Cleanup())
                cleaned = false;
        }
    }
    std::erase_if(this->exportGroups, [](const auto& reference) { return reference.expired(); });
    if (!cleaned || !this->exportGroups.empty())
    {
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

std::shared_ptr<ModuleFramework::Detail::IExportEntry> ModuleFramework::Detail::RegisteredModule::acquireExport(
    ModuleFramework::Version required, const char* interfaceId,
    void (*cleanup)(void*) noexcept, void* context,
    std::unique_ptr<ModuleFramework::Detail::IExportEntry> (*factory)(
        std::shared_ptr<ModuleFramework::Detail::ExportGroup>, void*) noexcept)
{
    const ModuleFramework::Detail::ActiveCall call(this->accessLock);
    if (!call || !factory || !cleanup || !this->instance || !this->library.version()
        || !ModuleFramework::isCompatible(*this->library.version(), required))
        return {};

    const auto owner = this->weak_from_this().lock();
    if (!owner)
        return {};

    auto* object = this->instance->findExport(interfaceId);
    if (!object)
        return {};

    const auto group = this->createGroup(cleanup, context);
    return group ? group->addEntry(factory(group, object)) : nullptr;
}

std::shared_ptr<ModuleFramework::Detail::ExportGroup> ModuleFramework::Detail::RegisteredModule::createGroup(
    void (*cleanup)(void*) noexcept, void* context)
{
    const auto owner = this->weak_from_this().lock();
    if (!owner || !cleanup)
        return {};

    auto group = std::make_shared<ModuleFramework::Detail::ExportGroup>(owner, cleanup, context);
    std::erase_if(this->exportGroups, [](const auto& reference) { return reference.expired(); });
    this->exportGroups.push_back(group);
    return group;
}

std::shared_ptr<ModuleFramework::Detail::ExportGroup> ModuleFramework::Detail::createExportGroup(
    const std::shared_ptr<ModuleFramework::Detail::RegisteredModule>& module,
    void (*cleanup)(void*) noexcept, void* context)
{
    return module ? module->createGroup(cleanup, context) : nullptr;
}
