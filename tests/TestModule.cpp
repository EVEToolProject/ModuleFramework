#include <ModuleFramework/Module.hpp>
#include <ModuleFramework/ModuleManager.hpp>

#include "TestInterfaces.hpp"

#include <cstring>
#include <new>

MODULE_FRAMEWORK_IDENTITY(0xffff0001, 1, 0);

namespace
{

class TestModule final : public ModuleFramework::Module, public ::ITestExport, public ::ISecondTestExport
{
public:
    void* findExport(const char* interfaceId) noexcept override
    {
        if (std::strcmp(interfaceId, ::ITestExport::id) == 0)
            return static_cast<::ITestExport*>(this);
        if (std::strcmp(interfaceId, ::ISecondTestExport::id) == 0)
            return static_cast<::ISecondTestExport*>(this);
        return nullptr;
    }

    int value() const noexcept override
    {
        return 42;
    }

    int otherValue() const noexcept override
    {
        return 17;
    }

    ::ISecondTestExport* child() noexcept override
    {
        return this;
    }

    ::ISecondTestExport& childReference() noexcept override
    {
        return *this;
    }

    const std::vector<::ISecondTestExport*>& children() noexcept override
    {
        return this->childObjects;
    }

private:
    std::vector<::ISecondTestExport*> childObjects{this, nullptr, this};
};
}

extern "C" ModuleFramework::Module* module_framework_create_v1() noexcept
{
    if (!ModuleFramework::ModuleManager::instance().registerModules({0xffff0003}))
        return nullptr;
    return new (std::nothrow) ::TestModule;
}

extern "C" void module_framework_destroy_v1(ModuleFramework::Module* module) noexcept
{
    delete module;
}
