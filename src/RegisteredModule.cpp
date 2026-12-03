#include "RegisteredModule.hpp"

#include <algorithm>

namespace ModuleFramework::Detail
{
struct ExportEntry
{
    std::shared_ptr<ModuleFramework::Detail::RegisteredModule> module;
    void* object;
    void (*cleanup)(void*) noexcept;
    void* context;
};
}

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
    if (!this->changing)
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
    this->changing = true;
}

bool ModuleFramework::Detail::RegisteredModule::visit(void* object, void* context, void (*visitor)(void*, void*) noexcept) noexcept
{
    if (this->changing)
        return false;

    const ModuleFramework::Detail::RegisteredModule::ActiveCall call(*this);
    visitor(context, object);
    return true;
}

void ModuleFramework::Detail::RegisteredModule::destroyInstance() noexcept
{
    if (auto* object = std::exchange(this->instance, nullptr))
        this->destroy(object);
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

