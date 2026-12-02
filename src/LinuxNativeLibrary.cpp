#include "LinuxNativeLibrary.hpp"

#include <dlfcn.h>
#include <link.h>

#include <algorithm>
#include <bit>
#include <cstring>
#include <fstream>
#include <limits>
#include <optional>
#include <cstdint>
#include <span>
#include <vector>

namespace
{
void recordError(std::string& error)
{
    const char* message = ::dlerror();
    error = message ? message : "Dynamic loader operation failed.";
}

constexpr char owner[] = "EVETool.ModuleFramework";
constexpr std::uint32_t noteType = 1;

bool contains(std::uint64_t base, std::uint64_t size, std::uint64_t start, std::uint64_t length) noexcept
{
    return start >= base && start - base <= size && length <= size - (start - base);
}

bool readable(const ElfW(Phdr)& note, std::span<const ElfW(Phdr)> headers) noexcept
{
    for (const auto& header : headers)
    {
        if (header.p_type == PT_LOAD && (header.p_flags & PF_R)
            && ::contains(header.p_vaddr, header.p_filesz, note.p_vaddr, note.p_filesz)
            && ::contains(header.p_offset, header.p_filesz, note.p_offset, note.p_filesz)
            && note.p_vaddr - header.p_vaddr == note.p_offset - header.p_offset)
            return true;
    }
    return false;
}

bool advance(std::size_t& offset, std::size_t length, std::size_t size) noexcept
{
    if (offset > size || length > size - offset)
        return false;
    offset += length;
    return true;
}

bool alignOffset(std::size_t& offset, std::size_t alignment, std::size_t size) noexcept
{
    return ::advance(offset, (alignment - offset % alignment) % alignment, size);
}

// Returns false on malformed notes or duplicate framework notes.
bool scanNotes(std::span<const char> bytes, std::size_t alignment,
               std::optional<std::span<const std::byte>>& payload) noexcept
{
    if (alignment <= 4)
        alignment = 4;
    if (alignment != 4 && alignment != 8)
        return false;

    std::size_t offset = 0;
    while (offset < bytes.size())
    {
        if (bytes.size() - offset < sizeof(ElfW(Nhdr)))
            return std::ranges::all_of(bytes.subspan(offset), [](char c) { return c == 0; });

        ElfW(Nhdr) header{};
        std::memcpy(&header, bytes.data() + offset, sizeof(header));
        offset += sizeof(header);
        const auto nameOffset = offset;
        if (!::advance(offset, header.n_namesz, bytes.size()) || !::alignOffset(offset, alignment, bytes.size()))
            return false;
        const auto descriptorOffset = offset;
        if (!::advance(offset, header.n_descsz, bytes.size()) || !::alignOffset(offset, alignment, bytes.size()))
            return false;

        if (header.n_type != ::noteType || header.n_namesz != sizeof(::owner)
            || std::memcmp(bytes.data() + nameOffset, ::owner, sizeof(::owner)) != 0)
            continue;

        if (payload)
            return false;
        payload = std::as_bytes(bytes.subspan(descriptorOffset, header.n_descsz));
    }
    return true;
}

bool scanLoaded(std::uintptr_t base, std::span<const ElfW(Phdr)> headers,
                std::optional<std::span<const std::byte>>& payload) noexcept
{
    for (const auto& note : headers)
    {
        if (note.p_type != PT_NOTE || note.p_filesz == 0 || !::readable(note, headers))
            continue;
        if (note.p_vaddr > std::numeric_limits<std::uintptr_t>::max() - base)
            return false;
        const auto address = base + note.p_vaddr;
        if (note.p_filesz > std::numeric_limits<std::uintptr_t>::max() - address)
            return false;
        if (!::scanNotes(std::span<const char>(reinterpret_cast<const char*>(address), note.p_filesz),
                         note.p_align, payload))
            return false;
    }
    return true;
}

struct LoadedSearch
{
    const ModuleFramework::Detail::MetadataPredicate& predicate;
    void* address = nullptr;
};

int findLibrary(struct dl_phdr_info* info, std::size_t, void* context) noexcept
{
    if (!info || !info->dlpi_phdr)
        return 2;
    auto& search = *static_cast<::LoadedSearch*>(context);
    std::optional<std::span<const std::byte>> payload;
    if (!::scanLoaded(info->dlpi_addr, std::span<const ElfW(Phdr)>(info->dlpi_phdr, info->dlpi_phnum), payload))
        return 2;
    try
    {
        if (payload && search.predicate(*payload))
        {
            // dlpi_addr is a load bias, not a dlopen handle. Zero is possible
            // for the non-PIE main executable, which is not a shared library.
            if (!info->dlpi_addr)
                return 2;
            search.address = reinterpret_cast<void*>(info->dlpi_addr);
            return 1;
        }
    }
    catch (...)
    {
        return 2;
    }
    return 0;
}

bool readBytes(std::ifstream& file, std::uint64_t size, std::uint64_t offset, char* data, std::size_t length)
{
    if (!::contains(0, size, offset, length) || offset > std::numeric_limits<std::streamoff>::max()
        || length > static_cast<std::size_t>(std::numeric_limits<std::streamsize>::max()))
        return false;
    file.seekg(static_cast<std::streamoff>(offset));
    return static_cast<bool>(file.read(data, static_cast<std::streamsize>(length)));
}

}

void* ModuleFramework::Detail::LinuxNativeLibrary::open(const std::filesystem::path& path, std::string& error)
{
    ::dlerror();
    auto* handle = ::dlopen(path.c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!handle)
        ::recordError(error);
    else
        error.clear();
    return handle;
}

bool ModuleFramework::Detail::LinuxNativeLibrary::close(void* handle, std::string& error)
{
    ::dlerror();
    if (::dlclose(handle) != 0)
    {
        ::recordError(error);
        return false;
    }
    error.clear();
    return true;
}

void* ModuleFramework::Detail::LinuxNativeLibrary::symbol(void* handle, const char* name, std::string& error)
{
    ::dlerror();
    auto* result = ::dlsym(handle, name);
    if (const char* message = ::dlerror())
    {
        error = message;
        return nullptr;
    }
    error.clear();
    return result;
}

void* ModuleFramework::Detail::LinuxNativeLibrary::findLoadedLibrary(
    const ModuleFramework::Detail::MetadataPredicate& predicate, std::string& error) const
{
    ::LoadedSearch search{predicate};
    const int result = ::dl_iterate_phdr(::findLibrary, &search);
    if (result != 0 && result != 1)
    {
        error = "Could not inspect loaded ELF notes or evaluate the predicate.";
        return nullptr;
    }
    error.clear();
    return search.address;
}

bool ModuleFramework::Detail::LinuxNativeLibrary::scanMetadata(
    const std::filesystem::path& path, const ModuleFramework::Detail::MetadataCallback& callback,
    std::string& error) const
{
    std::ifstream file(path, std::ios::binary | std::ios::ate);
    const auto end = file.tellg();
    if (!file || end < 0)
    {
        error = "Could not open module ELF file.";
        return false;
    }
    const auto size = static_cast<std::uint64_t>(end);
    ElfW(Ehdr) header{};
    if (!::readBytes(file, size, 0, reinterpret_cast<char*>(&header), sizeof(header))
        || std::memcmp(header.e_ident, ELFMAG, SELFMAG) != 0
        || header.e_ident[EI_CLASS] != (sizeof(void*) == 8 ? ELFCLASS64 : ELFCLASS32)
        || header.e_ident[EI_DATA] != (std::endian::native == std::endian::little ? ELFDATA2LSB : ELFDATA2MSB)
        || header.e_ident[EI_VERSION] != EV_CURRENT || header.e_version != EV_CURRENT
        || header.e_type != ET_DYN || header.e_ehsize != sizeof(header)
        || header.e_phentsize != sizeof(ElfW(Phdr)) || header.e_phnum == 0 || header.e_phnum == PN_XNUM)
    {
        error = "Invalid or unsupported module ELF header.";
        return false;
    }

    std::vector<ElfW(Phdr)> headers(header.e_phnum);
    if (!::readBytes(file, size, header.e_phoff, reinterpret_cast<char*>(headers.data()),
                     headers.size() * sizeof(ElfW(Phdr))))
    {
        error = "Could not read module ELF program headers.";
        return false;
    }

    std::optional<std::vector<std::byte>> metadata;
    for (const auto& note : headers)
    {
        if (note.p_type != PT_NOTE || note.p_filesz == 0 || !::readable(note, headers))
            continue;
        // Bound allocation for an untrusted file; ordinary note segments are tiny.
        if (note.p_filesz > 16 * 1024 * 1024 || !::contains(0, size, note.p_offset, note.p_filesz))
        {
            error = "Invalid or oversized module ELF note segment.";
            return false;
        }
        std::vector<char> bytes(note.p_filesz);
        std::optional<std::span<const std::byte>> payload;
        if (!::readBytes(file, size, note.p_offset, bytes.data(), bytes.size())
            || !::scanNotes(bytes, note.p_align, payload) || (metadata && payload))
        {
            error = "Invalid or duplicate module ELF identity note.";
            return false;
        }
        if (payload)
            metadata.emplace(payload->begin(), payload->end());
    }
    if (metadata)
        callback(*metadata);
    error.clear();
    return true;
}

bool ModuleFramework::Detail::LinuxNativeLibrary::scanMetadata(
    void* handle, const ModuleFramework::Detail::MetadataCallback& callback, std::string& error) const
{
    // Verify the actual object returned by dlopen, not a different object with the same ID.
    struct link_map* mapping = nullptr;
    ::dlerror();
    if (::dlinfo(handle, RTLD_DI_LINKMAP, &mapping) != 0 || !mapping)
    {
        ::recordError(error);
        return false;
    }
    const ElfW(Phdr)* headers = nullptr;
    const int count = ::dlinfo(handle, RTLD_DI_PHDR, &headers);
    if (count <= 0 || !headers)
    {
        ::recordError(error);
        return false;
    }
    std::optional<std::span<const std::byte>> payload;
    if (!::scanLoaded(mapping->l_addr, std::span<const ElfW(Phdr)>(headers, static_cast<std::size_t>(count)), payload))
    {
        error = "Invalid loaded module ELF identity note.";
        return false;
    }
    if (payload)
        callback(*payload);
    error.clear();
    return true;
}
