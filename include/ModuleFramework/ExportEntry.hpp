#pragma once

#include <ModuleFramework/ExportGroup.hpp>

#include <memory>
#include <utility>

namespace ModuleFramework::Detail
{
template<class Interface>
class ExportEntry final : public ModuleFramework::Detail::IExportEntry
{
public:
    ExportEntry(std::shared_ptr<ModuleFramework::Detail::ExportGroup> group, Interface* object) noexcept
        : ModuleFramework::Detail::IExportEntry(std::move(group)), object(object)
    {
    }

    Interface* getObject() const noexcept
    {
        return this->object;
    }

private:
    Interface* object;
};
}
