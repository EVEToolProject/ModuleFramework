#include <ModuleFramework/Export.hpp>

ModuleFramework::Detail::ExportBase::ExportBase(
    std::shared_ptr<ModuleFramework::Detail::IExportEntry> reference) noexcept
    : reference(std::move(reference))
{
}

void ModuleFramework::Detail::ExportBase::reset() noexcept
{
    this->reference.reset();
}

bool ModuleFramework::Detail::ExportBase::split(void (*cleanup)(void*) noexcept, void* context)
{
    if (!cleanup || !this->reference)
        return false;

    const auto source = this->reference->getGroup();
    const auto module = source->getModule();
    const auto guard = ModuleFramework::Detail::acquireModuleAccess(module);
    if (!guard)
        return false;

    const auto destination = ModuleFramework::Detail::createExportGroup(module, cleanup, context);
    return destination && destination->adopt(this->reference);
}

bool ModuleFramework::Detail::ExportBase::changeGroup(
    const ModuleFramework::Detail::ExportBase& destination)
{
    if (!this->reference || !destination.reference)
        return false;

    const auto sourceGroup = this->reference->getGroup();
    const auto destinationGroup = destination.reference->getGroup();
    const auto module = sourceGroup->getModule();
    if (module != destinationGroup->getModule())
        return false;

    const auto guard = ModuleFramework::Detail::acquireModuleAccess(module);
    return guard && destinationGroup->adopt(this->reference);
}

bool ModuleFramework::Detail::ExportBase::mergeGroup(
    const ModuleFramework::Detail::ExportBase& source)
{
    if (!this->reference || !source.reference)
        return false;

    const auto destinationGroup = this->reference->getGroup();
    const auto sourceGroup = source.reference->getGroup();
    const auto module = destinationGroup->getModule();
    if (module != sourceGroup->getModule())
        return false;

    const auto guard = ModuleFramework::Detail::acquireModuleAccess(module);
    return guard && destinationGroup->mergeFrom(*sourceGroup);
}
