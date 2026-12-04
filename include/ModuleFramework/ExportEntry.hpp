#pragma once

#include <ModuleFramework/ExportGroup.hpp>

#include <memory>
#include <utility>

namespace ModuleFramework
{
template<class Interface>
class ExportEntry final : public ModuleFramework::IExportEntry
{
public:
    class Access;

    ExportEntry(std::shared_ptr<ModuleFramework::ExportGroup> group, Interface* object) noexcept
        : ModuleFramework::IExportEntry(std::move(group)), object(object)
    {
    }

private:
    Interface* object;
};
}
