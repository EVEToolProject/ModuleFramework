#include <ModuleFramework/ExportGroup.hpp>

#include <algorithm>
#include <utility>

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
