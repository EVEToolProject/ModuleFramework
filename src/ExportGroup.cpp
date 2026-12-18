#include "RegisteredModule.hpp"

ModuleFramework::ExportGroup::~ExportGroup()
{
    if (const auto active = this->registration.lock())
        active->invalidate();
}

ModuleFramework::ExportGroup::Registration::Registration(
    std::shared_ptr<ModuleFramework::RegisteredModule> module,
    ModuleFramework::ExportGroup& owner) noexcept
    : module(std::move(module)), owner(&owner)
{
}

std::shared_ptr<ModuleFramework::ExportGroup::Registration>
ModuleFramework::ExportGroup::Registration::current(ModuleFramework::ExportGroup& owner) noexcept
{
    return owner.registration.lock();
}

void ModuleFramework::ExportGroup::Registration::bind(
    const std::shared_ptr<ModuleFramework::ExportGroup::Registration>& self) noexcept
{
    this->owner->registration = self;
}

const std::shared_ptr<ModuleFramework::RegisteredModule>&
ModuleFramework::ExportGroup::Registration::getModule() const noexcept
{
    return this->module;
}

void ModuleFramework::ExportGroup::Registration::runCleanup() noexcept
{
    if (this->owner && this->first)
        this->owner->cleanup();
}

void ModuleFramework::ExportGroup::Registration::invalidate() noexcept
{
    if (this->owner)
    {
        this->owner->registration.reset();
        this->owner = nullptr;
    }
    while (this->first)
        this->first->invalidate();
}

void ModuleFramework::ExportGroup::Registration::attach(ModuleFramework::ExportLink& entry) noexcept
{
    entry.insert(this->first);
}

void ModuleFramework::ExportLink::insert(ModuleFramework::ExportLink*& head) noexcept
{
    this->previous = &head;
    this->next = head;
    if (this->next)
        this->next->previous = &this->next;
    head = this;
}

void ModuleFramework::ExportLink::detach() noexcept
{
    if (!this->previous)
        return;
    *this->previous = this->next;
    if (this->next)
        this->next->previous = this->previous;
    this->previous = nullptr;
    this->next = nullptr;
}

ModuleFramework::ExportLink::ExportLink(
    std::shared_ptr<ModuleFramework::ExportGroup::Registration> group) noexcept
    : group(std::move(group))
{
    this->group->attach(*this);
}

ModuleFramework::ExportLink::~ExportLink()
{
    this->detach();
}

void ModuleFramework::ExportLink::rebind(
    std::shared_ptr<ModuleFramework::ExportGroup::Registration> destination) noexcept
{
    this->detach();
    this->group = std::move(destination);
    this->group->attach(*this);
}

const std::shared_ptr<ModuleFramework::RegisteredModule>& ModuleFramework::ExportLink::getModule() const noexcept
{
    return this->group->getModule();
}

bool ModuleFramework::ExportLink::sameModule(
    const std::shared_ptr<ModuleFramework::ExportGroup::Registration>& other) const noexcept
{
    return this->group && other && this->getModule() == other->getModule();
}
