#pragma once

#include <ModuleFramework/ModuleAccessLock.hpp>

#include <atomic>
#include <memory>
#include <utility>

namespace ModuleFramework::Detail
{
class RegisteredModule;

ModuleFramework::Detail::ActiveCall acquireModuleAccess(
    const std::shared_ptr<ModuleFramework::Detail::RegisteredModule>& module) noexcept;

class IExportCleanup
{
public:
    virtual ~IExportCleanup() = default;
    virtual bool Cleanup() noexcept = 0;
};
}

namespace ModuleFramework
{
template<class Interface>
class ExportAccess
{
public:
    ExportAccess() noexcept = default;

    ExportAccess(std::shared_ptr<ModuleFramework::Detail::RegisteredModule> module,
                 ModuleFramework::Detail::ActiveCall call, Interface* object) noexcept
        : module(std::move(module)), call(std::move(call)), object(this->call ? object : nullptr)
    {
    }

    ExportAccess(const ModuleFramework::ExportAccess<Interface>&) = delete;
    ModuleFramework::ExportAccess<Interface>& operator=(const ModuleFramework::ExportAccess<Interface>&) = delete;

    ExportAccess(ModuleFramework::ExportAccess<Interface>&& other) noexcept
        : module(std::move(other.module)), call(std::move(other.call)), object(std::exchange(other.object, nullptr))
    {
    }

    ModuleFramework::ExportAccess<Interface>& operator=(ModuleFramework::ExportAccess<Interface>&& other) noexcept
    {
        if (this != &other)
        {
            this->call = std::move(other.call);
            this->module = std::move(other.module);
            this->object = std::exchange(other.object, nullptr);
        }
        return *this;
    }

    explicit operator bool() const noexcept
    {
        return this->object != nullptr;
    }

    Interface* operator->() const noexcept
    {
        return this->object;
    }

    Interface& operator*() const noexcept
    {
        return *this->object;
    }

private:
    // Keep the module alive until after the access guard has been released.
    std::shared_ptr<ModuleFramework::Detail::RegisteredModule> module;
    ModuleFramework::Detail::ActiveCall call;
    Interface* object = nullptr;
};
}

namespace ModuleFramework::Detail
{
template<class Interface>
class ExportEntry final : public ModuleFramework::Detail::IExportCleanup
{
public:
    ExportEntry(std::shared_ptr<ModuleFramework::Detail::RegisteredModule> module,
                Interface* object, void (*cleanup)(void*) noexcept, void* context) noexcept
        : module(std::move(module)), object(object), cleanup(cleanup), context(context)
    {
    }

    bool Cleanup() noexcept override
    {
        if (this->object.load())
            this->cleanup(this->context);
        return this->object.load() == nullptr;
    }

    void release() noexcept
    {
        this->object.store(nullptr);
    }

    ModuleFramework::ExportAccess<Interface> acquire() const noexcept
    {
        auto call = ModuleFramework::Detail::acquireModuleAccess(this->module);
        if (!call)
            return {};

        auto* object = this->object.load();
        if (!object)
            return {};

        return ModuleFramework::ExportAccess<Interface>(this->module, std::move(call), object);
    }

private:
    std::shared_ptr<ModuleFramework::Detail::RegisteredModule> module;
    std::atomic<Interface*> object;
    void (*cleanup)(void*) noexcept;
    void* context;
};
}
