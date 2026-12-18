#pragma once

#include <ModuleFramework/ModuleAccessLock.hpp>

#include <memory>

namespace ModuleFramework
{
class RegisteredModule;
class ExportLink;

ModuleFramework::ActiveCall acquireModuleAccess(
    const std::shared_ptr<ModuleFramework::RegisteredModule>& module) noexcept;

class ExportGroup
{
public:
    class Registration;
    ExportGroup(const ModuleFramework::ExportGroup&) = delete;
    ModuleFramework::ExportGroup& operator=(const ModuleFramework::ExportGroup&) = delete;

protected:
    ExportGroup() = default;
    virtual ~ExportGroup();

private:
    virtual void cleanup() noexcept = 0;
    std::weak_ptr<ModuleFramework::ExportGroup::Registration> registration;
};

// Intrusive links are embedded in the nonmovable exports.
class ExportLink
{
public:
    ExportLink(const ModuleFramework::ExportLink&) = delete;
    ModuleFramework::ExportLink& operator=(const ModuleFramework::ExportLink&) = delete;

    void insert(ModuleFramework::ExportLink*& head) noexcept;
    void detach() noexcept;
    virtual void invalidate() noexcept = 0;

protected:
    explicit ExportLink(std::shared_ptr<ModuleFramework::ExportGroup::Registration> group) noexcept;
    ~ExportLink();
    void rebind(std::shared_ptr<ModuleFramework::ExportGroup::Registration> destination) noexcept;
    const std::shared_ptr<ModuleFramework::RegisteredModule>& getModule() const noexcept;
    bool sameModule(const std::shared_ptr<ModuleFramework::ExportGroup::Registration>& other) const noexcept;

    std::shared_ptr<ModuleFramework::ExportGroup::Registration> group;

private:
    ModuleFramework::ExportLink** previous = nullptr;
    ModuleFramework::ExportLink* next = nullptr;
};

std::shared_ptr<ModuleFramework::ExportGroup::Registration> createExportGroup(
    const std::shared_ptr<ModuleFramework::RegisteredModule>& module,
    ModuleFramework::ExportGroup& owner);

struct RawExport
{
    std::shared_ptr<ModuleFramework::ExportGroup::Registration> group;
    void* object = nullptr;
    ModuleFramework::ActiveCall guard;
};
}
