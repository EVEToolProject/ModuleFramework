#include <ModuleFramework/Export/ExportGroup.hpp>

ModuleFramework::ExportGroup::ExportGroup(
    std::shared_ptr<ModuleFramework::RegisteredModule> module,
    void (*cleanup)(void*) noexcept, void* context) noexcept
    : module(std::move(module)), cleanup(cleanup), context(context)
{
}

const std::shared_ptr<ModuleFramework::RegisteredModule>& ModuleFramework::ExportGroup::getModule() const noexcept
{
    return this->module;
}

void ModuleFramework::ExportGroup::Cleanup() noexcept
{
    this->cleanup(this->context);
}
