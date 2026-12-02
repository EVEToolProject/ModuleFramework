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
    if (this->handle)
    {
        this->lastError = "The library is already open.";
        return false;
    }

    this->discoveredPath.clear();
    this->discoveredVersion.reset();
    const auto filename = this->native.filename(this->id);
    for (const auto& directory : directories)
    {
        std::error_code error;
        const auto candidate = std::filesystem::canonical(directory / filename, error);
        if (!error && std::filesystem::is_regular_file(candidate, error) && !error)
        {
            const auto metadata = this->native.readMetadata(candidate, this->lastError);
            if (!metadata)
                return false;
            if (metadata->id != this->id)
            {
                this->lastError = "The binary's module identity does not match registration.";
                return false;
            }
            this->discoveredPath = candidate;
            this->discoveredVersion = metadata->version;
            this->lastError.clear();
            return true;
        }
    }

    this->discoveredPath.clear();
    this->lastError = "The library was not found.";
    return false;
}

bool ModuleFramework::Detail::DynamicLibrary::Load(std::string* error)
{
    bool success = false;
    if (this->native.isNotMapped(this->id, this->lastError))
        success = this->open();
    else if (this->lastError.empty())
        this->lastError = "The module is already mapped.";

    if (error)
        *error = this->lastError;
    return success;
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
    auto* handle = this->native.open(this->discoveredPath, this->lastError);
    if (!handle)
        return false;

    this->handle = handle;
    const auto metadata = this->native.readMetadata(handle, this->lastError);
    if (!metadata || metadata->id != this->id || !this->discoveredVersion
        || metadata->version.major != this->discoveredVersion->major
        || metadata->version.minor != this->discoveredVersion->minor)
    {
        if (this->lastError.empty())
            this->lastError = "The loaded module metadata differs from discovery.";
        std::string closeError;
        if (this->native.close(this->handle, closeError))
            this->handle = nullptr;
        else
            this->lastError += " Close failed: " + closeError;
        return false;
    }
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
    const auto status = this->discoveredPath.empty()
        ? ModuleFramework::LibraryStatus::None : ModuleFramework::LibraryStatus::Found;
    if (this->handle)
        return status | ModuleFramework::LibraryStatus::Opened;

    if (this->native.isNotMapped(this->id, error))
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

const std::optional<ModuleFramework::Version>& ModuleFramework::Detail::DynamicLibrary::version() const noexcept
{
    return this->discoveredVersion;
}
