#pragma once

#include "NativeLibrary.hpp"

namespace ModuleFramework::Detail
{
class LinuxNativeLibrary final : public ModuleFramework::Detail::NativeLibrary
{
public:
    void* open(const std::filesystem::path& path, std::string& error) override;
    bool close(void* handle, std::string& error) override;
    void* symbol(void* handle, const char* name, std::string& error) override;
    bool scanMetadata(const std::filesystem::path& path,
        const ModuleFramework::Detail::MetadataCallback& callback, std::string& error) const override;
    bool scanMetadata(void* handle,
        const ModuleFramework::Detail::MetadataCallback& callback, std::string& error) const override;
    void* findLoadedLibrary(
        const ModuleFramework::Detail::MetadataPredicate& predicate, std::string& error) const override;
};
}
