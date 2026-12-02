#include <ModuleFramework/Module.hpp>
#include <ModuleFramework/ModuleManager.hpp>

#include <new>

namespace
{
constexpr ModuleFramework::Metadata metadata{"TestModule", {1, 0}};

class TestModule final : public ModuleFramework::Module
{
public:
    void* findExport(const char*) noexcept override
    {
        return nullptr;
    }
};
}

extern "C" const ModuleFramework::Metadata* module_framework_metadata_v1() noexcept
{
    return &::metadata;
}

extern "C" ModuleFramework::Module* module_framework_create_v1() noexcept
{
    if (!ModuleFramework::ModuleManager::instance().registerModules({"TestDependency"}))
        return nullptr;
    return new (std::nothrow) ::TestModule;
}

extern "C" void module_framework_destroy_v1(ModuleFramework::Module* module) noexcept
{
    delete module;
}
