#include <ModuleFramework/ExportEntry.hpp>

#include <algorithm>

ModuleFramework::Detail::IExportEntry::IExportEntry(
    std::shared_ptr<ModuleFramework::Detail::ExportGroup> group) noexcept
    : group(std::move(group))
{
}

ModuleFramework::Detail::IExportEntry::~IExportEntry() = default;

std::shared_ptr<ModuleFramework::Detail::ExportGroup> ModuleFramework::Detail::IExportEntry::getGroup() const noexcept
{
    return this->group;
}

void ModuleFramework::Detail::IExportEntry::setGroup(
    std::shared_ptr<ModuleFramework::Detail::ExportGroup> group) noexcept
{
    this->group = std::move(group);
}

ModuleFramework::Detail::ExportGroup::ExportGroup(
    std::shared_ptr<ModuleFramework::Detail::RegisteredModule> module,
    void (*cleanup)(void*) noexcept, void* context) noexcept
    : module(std::move(module)), cleanup(cleanup), context(context)
{
}

std::shared_ptr<ModuleFramework::Detail::RegisteredModule> ModuleFramework::Detail::ExportGroup::getModule() const noexcept
{
    return this->module;
}

void ModuleFramework::Detail::ExportGroup::prune() noexcept
{
    std::erase_if(this->exports, [this](const auto& reference) {
        const auto entry = reference.lock();
        return !entry || entry->getGroup().get() != this;
    });
}

bool ModuleFramework::Detail::ExportGroup::Cleanup() noexcept
{
    this->prune();
    if (!this->exports.empty())
        this->cleanup(this->context);
    this->prune();
    return this->exports.empty();
}

std::shared_ptr<ModuleFramework::Detail::IExportEntry> ModuleFramework::Detail::ExportGroup::addEntry(
    std::unique_ptr<ModuleFramework::Detail::IExportEntry> entry)
{
    if (!entry || entry->getGroup().get() != this)
        return {};

    this->prune();
    // Keep the shared/weak control block implementation in the non-unloadable Core.
    std::shared_ptr<ModuleFramework::Detail::IExportEntry> reference(std::move(entry));
    this->exports.push_back(reference);
    return reference;
}

bool ModuleFramework::Detail::ExportGroup::adopt(
    const std::shared_ptr<ModuleFramework::Detail::IExportEntry>& entry)
{
    const auto destination = this->weak_from_this().lock();
    if (!destination || !entry)
        return false;

    const auto source = entry->getGroup();
    if (!source || source->module != this->module)
        return false;
    if (source.get() == this)
        return true;

    this->prune();
    this->exports.push_back(entry);
    entry->setGroup(destination);
    source->prune();
    return true;
}

bool ModuleFramework::Detail::ExportGroup::mergeFrom(ModuleFramework::Detail::ExportGroup& source)
{
    const auto destination = this->weak_from_this().lock();
    if (!destination || source.module != this->module)
        return false;
    if (&source == this)
        return true;

    this->prune();
    source.prune();
    this->exports.reserve(this->exports.size() + source.exports.size());
    for (const auto& reference : source.exports)
    {
        if (const auto entry = reference.lock())
        {
            this->exports.push_back(entry);
            entry->setGroup(destination);
        }
    }
    source.exports.clear();
    return true;
}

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
