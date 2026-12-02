#include "DynamicLibrary.hpp"

#include <utility>

ModuleFramework::Detail::DynamicLibrary::DynamicLibrary(
    ModuleFramework::Detail::NativeLibrary& native, std::string id)
    : native(native), id(std::move(id))
{
}

ModuleFramework::Detail::DynamicLibrary::~DynamicLibrary()
{
    if (this->handle)
        this->native.close(this->handle, this->lastError);
}

bool ModuleFramework::Detail::DynamicLibrary::discover(const std::vector<std::filesystem::path>& directories)
{
    if (!this->discoveredPath.empty())
    {
        const auto status = this->status(this->lastError);
        if (!ModuleFramework::hasStatus(status, ModuleFramework::LibraryStatus::NotMapped))
        {
            if (this->lastError.empty())
                this->lastError = "The library is still mapped.";
            return false;
        }
    }

    const auto filename = this->native.filename(this->id);
    for (const auto& directory : directories)
    {
        std::error_code error;
        const auto candidate = std::filesystem::canonical(directory / filename, error);
        if (!error && std::filesystem::is_regular_file(candidate, error) && !error)
        {
            this->discoveredPath = candidate;
            this->lastError.clear();
            return true;
        }
    }

    this->discoveredPath.clear();
    this->lastError = "The library was not found.";
    return false;
}

bool ModuleFramework::Detail::DynamicLibrary::open()
{
    if (this->handle)
    {
        this->lastError = "The library is already open.";
        return false;
    }
    if (this->discoveredPath.empty())
    {
        this->lastError = "The library was not found.";
        return false;
    }
    const auto status = this->status(this->lastError);
    if (!ModuleFramework::hasStatus(status, ModuleFramework::LibraryStatus::NotMapped))
    {
        if (this->lastError.empty())
            this->lastError = "The library is still mapped.";
        return false;
    }

    auto* handle = this->native.open(this->discoveredPath, this->lastError);
    if (!handle)
        return false;

    this->handle = handle;
    this->lastError.clear();
    return true;
}

bool ModuleFramework::Detail::DynamicLibrary::close()
{
    if (this->handle)
    {
        if (!this->native.close(this->handle, this->lastError))
            return false;

        this->handle = nullptr;
    }
    this->lastError.clear();
    return true;
}

void* ModuleFramework::Detail::DynamicLibrary::symbol(const char* name)
{
    if (!this->handle)
    {
        this->lastError = "The library is not open.";
        return nullptr;
    }
    if (!name)
    {
        this->lastError = "The symbol name is null.";
        return nullptr;
    }
    return this->native.symbol(this->handle, name, this->lastError);
}

ModuleFramework::LibraryStatus ModuleFramework::Detail::DynamicLibrary::status(std::string& error) const
{
    error.clear();
    if (this->discoveredPath.empty())
        return ModuleFramework::LibraryStatus::None;

    const auto status = ModuleFramework::LibraryStatus::Found;
    if (this->handle)
        return status | ModuleFramework::LibraryStatus::Opened;

    if (this->native.isNotMapped(this->discoveredPath.filename().string(), error))
        return status | ModuleFramework::LibraryStatus::NotMapped;
    return status;
}

const std::filesystem::path& ModuleFramework::Detail::DynamicLibrary::path() const noexcept
{
    return this->discoveredPath;
}

const std::string& ModuleFramework::Detail::DynamicLibrary::error() const noexcept
{
    return this->lastError;
}
