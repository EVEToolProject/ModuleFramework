#pragma once

#include <functional>
#include <memory>
#include <type_traits>
#include <utility>

namespace ModuleFramework::Detail
{
class RegisteredModule;

class IExportCleanup
{
public:
    virtual ~IExportCleanup() = default;
    virtual bool Cleanup() noexcept = 0;
};

bool visitExport(const std::shared_ptr<ModuleFramework::Detail::RegisteredModule>& module,
                 void* context, void (*visitor)(void*) noexcept) noexcept;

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
        if (this->object)
            this->cleanup(this->context);
        return this->object == nullptr;
    }

    void release() noexcept
    {
        this->object = nullptr;
    }

    template<class Visitor>
    bool visit(Visitor&& visitor) const noexcept
    {
        static_assert(std::is_nothrow_invocable_v<Visitor, Interface&>);
        auto* object = this->object;
        if (!object)
            return false;

        auto invoke = [&visitor, object]() noexcept {
            std::invoke(std::forward<Visitor>(visitor), *object);
        };
        return ModuleFramework::Detail::visitExport(this->module, &invoke, [](void* context) noexcept {
            (*static_cast<decltype(invoke)*>(context))();
        });
    }

private:
    std::shared_ptr<ModuleFramework::Detail::RegisteredModule> module;
    Interface* object;
    void (*cleanup)(void*) noexcept;
    void* context;
};
}
