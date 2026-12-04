#include <ModuleFramework/Export.hpp>

ModuleFramework::ExportBase::ExportBase(
    std::shared_ptr<ModuleFramework::IExportEntry> reference) noexcept
    : reference(std::move(reference))
{
}

void ModuleFramework::ExportBase::reset() noexcept
{
    this->reference.reset();
}

bool ModuleFramework::ExportBase::split(void (*cleanup)(void*) noexcept, void* context)
{
    if (!cleanup || !this->reference)
        return false;

    const auto source = this->reference->getGroup();
    const auto module = source->getModule();
    const auto guard = ModuleFramework::acquireModuleAccess(module);
    if (!guard)
        return false;

    const auto destination = ModuleFramework::createExportGroup(module, cleanup, context);
    return destination && destination->adopt(this->reference);
}

bool ModuleFramework::ExportBase::changeGroup(
    const ModuleFramework::ExportBase& destination)
{
    if (!this->reference || !destination.reference)
        return false;

    const auto sourceGroup = this->reference->getGroup();
    const auto destinationGroup = destination.reference->getGroup();
    const auto module = sourceGroup->getModule();
    if (module != destinationGroup->getModule())
        return false;

    const auto guard = ModuleFramework::acquireModuleAccess(module);
    return guard && destinationGroup->adopt(this->reference);
}

bool ModuleFramework::ExportBase::mergeGroup(
    const ModuleFramework::ExportBase& source)
{
    if (!this->reference || !source.reference)
        return false;

    const auto destinationGroup = this->reference->getGroup();
    const auto sourceGroup = source.reference->getGroup();
    const auto module = destinationGroup->getModule();
    if (module != sourceGroup->getModule())
        return false;

    const auto guard = ModuleFramework::acquireModuleAccess(module);
    return guard && destinationGroup->mergeFrom(*sourceGroup);
}
