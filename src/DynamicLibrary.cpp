#include "DynamicLibrary.hpp"

#include <algorithm>
#include <cstring>
#include <string_view>
#include <utility>

namespace
{
struct IdentityView
{
    std::string_view id;
    ModuleFramework::Version version;
};

std::optional<::IdentityView> parseMetadata(std::span<const std::byte> payload) noexcept
{
    constexpr auto versionSize = 2 * sizeof(std::uint32_t);
    if (payload.size() <= versionSize + 1)
        return std::nullopt;
    ::IdentityView identity{};
    std::memcpy(&identity.version.major, payload.data(), sizeof(std::uint32_t));
    std::memcpy(&identity.version.minor, payload.data() + sizeof(std::uint32_t), sizeof(std::uint32_t));
    const std::string_view id(reinterpret_cast<const char*>(payload.data() + versionSize),
                              payload.size() - versionSize);
    if (id.back() != '\0')
        return std::nullopt;
    identity.id = id.substr(0, id.size() - 1);
    if (identity.id == "." || identity.id == ".." || !std::ranges::all_of(identity.id, [](unsigned char c) {
        return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z')
            || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
    }))
        return std::nullopt;
    return identity;
}
}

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
    for (const auto& directory : directories)
    {
        std::error_code error;
        std::vector<std::filesystem::path> candidates;
        std::filesystem::directory_iterator iterator(directory, error);
        const std::filesystem::directory_iterator end;
        for (; !error && iterator != end; iterator.increment(error))
        {
            std::error_code fileError;
            if (iterator->is_regular_file(fileError) && !fileError)
                candidates.push_back(iterator->path());
        }
        // Preserve directory priority and make duplicate-ID selection deterministic.
        std::ranges::sort(candidates);
        for (const auto& candidate : candidates)
        {
            std::error_code fileError;
            const auto path = std::filesystem::canonical(candidate, fileError);
            if (fileError)
                continue;
            std::optional<ModuleFramework::Version> version;
            std::string scanError;
            const bool scanned = this->native.scanMetadata(path, [this, &version](std::span<const std::byte> payload) {
                const auto metadata = ::parseMetadata(payload);
                if (metadata && metadata->id == this->id)
                {
                    version = metadata->version;
                    return false;
                }
                return true;
            }, scanError);
            if (scanned && version)
            {
                this->discoveredPath = path;
                this->discoveredVersion = version;
                this->lastError.clear();
                return true;
            }
        }
    }

    this->discoveredPath.clear();
    this->lastError = "The library was not found.";
    return false;
}

bool ModuleFramework::Detail::DynamicLibrary::isNotMapped(std::string& error) const
{
    bool invalidMetadata = false;
    const auto* address = this->native.findLoadedLibrary([this, &invalidMetadata](std::span<const std::byte> payload) {
        const auto metadata = ::parseMetadata(payload);
        if (!metadata)
        {
            invalidMetadata = true;
            return false;
        }
        return metadata->id == this->id;
    }, error);
    if (invalidMetadata && error.empty())
        error = "Invalid loaded module metadata.";
    return !address && error.empty();
}

bool ModuleFramework::Detail::DynamicLibrary::Load(std::string* error)
{
    bool success = false;
    if (this->isNotMapped(this->lastError))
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
    bool matches = false;
    const bool scanned = this->native.scanMetadata(handle, [this, &matches](std::span<const std::byte> payload) {
        const auto metadata = ::parseMetadata(payload);
        matches = metadata && metadata->id == this->id && this->discoveredVersion
            && metadata->version.major == this->discoveredVersion->major
            && metadata->version.minor == this->discoveredVersion->minor;
        return false;
    }, this->lastError);
    if (!scanned || !matches)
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

    if (this->isNotMapped(error))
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
