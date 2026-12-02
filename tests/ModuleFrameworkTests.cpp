#include <ModuleFramework/ModuleManager.hpp>

#include "DynamicLibrary.hpp"
#include "LinuxNativeLibrary.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <dlfcn.h>
#include <iostream>

namespace
{
bool check(bool condition, const char* message)
{
    if (!condition)
        std::cerr << message << '\n';
    return condition;
}

std::array<std::byte, 19> testPayload()
{
    std::array<std::byte, 19> payload{};
    const std::uint32_t version[] = {1, 0};
    std::memcpy(payload.data(), version, sizeof(version));
    std::memcpy(payload.data() + sizeof(version), "TestModule", sizeof("TestModule"));
    return payload;
}

bool matchesTestPayload(std::span<const std::byte> payload)
{
    return std::ranges::equal(payload, ::testPayload());
}

class MockNativeLibrary final : public ModuleFramework::Detail::NativeLibrary
{
public:
    void* open(const std::filesystem::path&, std::string& error) override
    {
        ++this->openCalls;
        if (this->failOpen)
        {
            error = "open failed";
            return nullptr;
        }
        error.clear();
        return &this->token;
    }

    bool close(void*, std::string& error) override
    {
        ++this->closeCalls;
        if (this->failClose)
        {
            error = "close failed";
            return false;
        }
        error.clear();
        return true;
    }

    void* symbol(void*, const char*, std::string& error) override
    {
        ++this->symbolCalls;
        error = "symbol failed";
        return nullptr;
    }

    void* findLoadedLibrary(const ModuleFramework::Detail::MetadataPredicate& predicate,
                            std::string& error) const override
    {
        if (this->failStatus)
        {
            error = "mapping check failed";
            return nullptr;
        }
        error.clear();
        const auto payload = ::testPayload();
        return this->mapped && predicate(payload) ? &this->token : nullptr;
    }

    bool scanMetadata(const std::filesystem::path&, const ModuleFramework::Detail::MetadataCallback& callback,
                      std::string& error) const override
    {
        const auto payload = ::testPayload();
        callback(payload);
        error.clear();
        return true;
    }

    bool scanMetadata(void*, const ModuleFramework::Detail::MetadataCallback& callback,
                      std::string& error) const override
    {
        const auto payload = ::testPayload();
        callback(payload);
        error.clear();
        return true;
    }

    int openCalls = 0;
    int closeCalls = 0;
    int symbolCalls = 0;
    bool failOpen = false;
    bool failClose = false;
    bool mapped = false;
    bool failStatus = false;

private:
    mutable int token = 0;
};

bool testMock(const std::filesystem::path& directory)
{
    ::MockNativeLibrary native;
    ModuleFramework::Detail::DynamicLibrary library(native, "TestModule");
    const auto found = ModuleFramework::LibraryStatus::Found;
    const auto unmapped = found | ModuleFramework::LibraryStatus::NotMapped;
    const auto opened = found | ModuleFramework::LibraryStatus::Opened;
    std::string error;

    if (!::check(library.status(error) == ModuleFramework::LibraryStatus::NotMapped, "initial status")
        || !::check(!library.function<void (*)()>("missing") && native.symbolCalls == 0, "closed symbol lookup")
        || !::check(library.discover({directory}) && library.status(error) == unmapped, "discovery"))
        return false;

    native.mapped = true;
    if (!::check(library.status(error) == found, "mapping before first open")
        || !::check(!library.Load(&error) && !error.empty() && native.openCalls == 0, "reject external mapping")
        || !::check(library.close() && native.closeCalls == 0 && library.error().empty(), "no owned handle to close"))
        return false;
    native.mapped = false;
    native.failStatus = true;
    if (!::check(library.status(error) == found && error == "mapping check failed" && library.error().empty(), "status error is separate")
        || !::check(!library.Load(&error) && native.openCalls == 0 && error == "mapping check failed" && library.error() == error, "failed status blocks open")
)
        return false;
    native.failStatus = false;

    native.failOpen = true;
    if (!::check(!library.Load() && library.status(error) == unmapped && library.error() == "open failed", "failed open"))
        return false;
    native.failOpen = false;
    if (!::check(library.Load(&error) && library.status(error) == opened && library.error().empty(), "successful open")
        || !::check(!library.Load() && library.status(error) == opened && native.openCalls == 2, "repeat open")
        || !::check(!library.function<void (*)()>("missing") && library.error() == "symbol failed", "symbol error"))
        return false;

    native.failStatus = true;
    native.failClose = true;
    if (!::check(!library.close() && library.status(error) == opened && library.error() == "close failed", "close failure"))
        return false;
    native.failClose = false;
    if (!::check(library.close() && library.error().empty(), "close ignores status error")
        || !::check(library.status(error) == found && error == "mapping check failed", "status after close"))
        return false;
    native.failStatus = false;
    if (!::check(library.Load(), "reopen after status recovery"))
        return false;
    native.mapped = true;
    if (!::check(library.close() && library.status(error) == found
        && library.error().empty(), "successful close with retained mapping")
        || !::check(!library.Load() && native.openCalls == 3, "reject mapped reopen"))
        return false;

    native.mapped = false;
    return ::check(library.status(error) == unmapped && library.Load() && library.close(), "reopen after unmapping");
}

bool testIdentity(const std::filesystem::path& directory)
{
    ModuleFramework::Detail::LinuxNativeLibrary native;
    std::string error;
    if (!::check(!native.findLoadedLibrary(::matchesTestPayload, error) && error.empty(), "initially unmapped"))
        return false;

    const auto target = directory / "libTestModule.so";
    bool matched = false;
    const bool scanned = native.scanMetadata(target, [&matched](std::span<const std::byte> payload) {
        matched = ::matchesTestPayload(payload);
        return false;
    }, error);
    if (!::check(scanned && matched && error.empty(), "raw metadata before dlopen"))
        return false;

    std::error_code filesystemError;
    const auto temporary = directory / "identity-test";
    if (!std::filesystem::create_directory(temporary, filesystemError))
        return ::check(false, "create isolated test directory");

    const auto renamed = temporary / "renamed.bin";
    std::ofstream(temporary / "aaa-unrelated.txt") << "not an ELF file";
    const bool copied = std::filesystem::copy_file(target, renamed, filesystemError);
    auto* external = copied ? ::dlopen(renamed.c_str(), RTLD_NOW | RTLD_LOCAL) : nullptr;
    ModuleFramework::Detail::DynamicLibrary library(native, "TestModule");
    bool loadedPayloadMatches = false;
    const bool loadedScan = external && native.scanMetadata(external, [&loadedPayloadMatches](std::span<const std::byte> payload) {
        loadedPayloadMatches = ::matchesTestPayload(payload);
        return false;
    }, error);
    const bool blocked = ::check(external != nullptr, "load renamed copy")
        && ::check(loadedScan && loadedPayloadMatches && error.empty(), "raw metadata from handle")
        && ::check(library.status(error) == ModuleFramework::LibraryStatus::None && error.empty(), "mapped before discovery")
        && ::check(library.discover({temporary}) && library.path().filename() == "renamed.bin", "discover renamed library while mapped")
        && ::check(!library.Load(&error) && !error.empty(), "same ID with different filename blocks Load");
    const bool released = !external || ::dlclose(external) == 0;

    std::filesystem::remove(renamed, filesystemError);
    std::filesystem::create_symlink(std::filesystem::canonical(target, filesystemError),
                                    temporary / "libTestModule.so", filesystemError);
    bool result = blocked && released && !filesystemError
        && ::check(library.discover({temporary}), "discover through symlink")
        && ::check(library.Load(&error) && error.empty(), "load through symlink")
        && ::check(native.findLoadedLibrary(::matchesTestPayload, error) && error.empty(), "identity in RAM");
    result = ::check(library.close(), "close symlink target") && result;
    result = ::check(!native.findLoadedLibrary(::matchesTestPayload, error) && error.empty(), "identity unmapped") && result;

    std::filesystem::remove(temporary / "libTestModule.so", filesystemError);
    std::filesystem::create_symlink(std::filesystem::canonical(target, filesystemError),
                                    temporary / "libWrongId.so", filesystemError);
    ModuleFramework::Detail::DynamicLibrary wrong(native, "WrongId");
    result = ::check(!wrong.discover({temporary}) && !wrong.error().empty(), "reject wrong identity") && result;
    std::filesystem::remove_all(temporary, filesystemError);
    return result && ::check(!filesystemError, "remove test directory");
}

bool testManager(const std::filesystem::path& directory)
{
    auto& manager = ModuleFramework::ModuleManager::instance();
    if (!::check(manager.registerModules({"MissingModule", "TestModule"}), "register")
        || !::check(manager.registerModules({"TestModule"}), "duplicate register")
        || !::check(manager.modules().size() == 2, "persistent registrations")
        || !::check(!manager.load("TestModule").ok, "missing search path"))
        return false;

    // Load using a non-canonical spelling before the manager has discovered the module.
    auto* firstExternal = ::dlopen((directory / "." / "libTestModule.so").c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!::check(firstExternal != nullptr, "external handle before discovery"))
        return false;
    manager.addSearchPath(directory);
    manager.addSearchPath(directory);

    const auto beforeLoad = manager.modules();
    const auto firstRecord = std::ranges::find(beforeLoad, "TestModule", &ModuleFramework::ModuleInfo::id);
    const bool detected = ::check(firstRecord != beforeLoad.end()
        && firstRecord->status == ModuleFramework::LibraryStatus::Found && firstRecord->statusError.empty(),
        "mapping detected before first manager load")
        && ::check(!manager.load("TestModule").ok, "reject first load while mapped");
    const bool firstReleased = ::check(::dlclose(firstExternal) == 0, "release first external handle");
    if (!detected || !firstReleased)
        return false;
    if (!::check(manager.searchPaths().size() == 1, "deduplicate paths")
        || !::check(!manager.load("MissingModule").ok, "missing module")
        || !::check(firstRecord->version && firstRecord->version->major == 1, "version available before load")
        || !::check(!manager.load("TestModule", ModuleFramework::Version{2, 0}).ok, "incompatible version")
        || !::check(manager.load("TestModule", ModuleFramework::Version{1, 0}).ok, "load")
        || !::check(manager.modules().size() == 3, "module registered its dependency"))
        return false;

    auto* external = ::dlopen((directory / "libTestModule.so").c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!::check(external != nullptr, "external handle"))
        return false;

    const auto unload = manager.unload("TestModule");
    const auto records = manager.modules();
    const auto record = std::ranges::find(records, "TestModule", &ModuleFramework::ModuleInfo::id);
    const bool retained = ::check(!unload.ok && !manager.isLoaded("TestModule"), "unload with external handle")
        && ::check(record != records.end()
            && record->status == ModuleFramework::LibraryStatus::Found && record->statusError.empty(),
            "retained mapping status")
        && ::check(!manager.load("TestModule").ok, "reject load while mapped");
    const bool released = ::check(::dlclose(external) == 0, "release external handle");
    if (!retained || !released)
        return false;

    return ::check(manager.load("TestModule").ok, "reopen after external release")
        && ::check(manager.reload("TestModule").ok, "hot reload")
        && ::check(manager.unload("TestModule").ok, "unload")
        && ::check(manager.modules().size() == 3, "registrations survive unload");
}
}

int main(int argc, char** argv)
{
    if (argc != 2)
        return 1;
    const std::filesystem::path directory(argv[1]);
    const bool result = ::testMock(directory) && ::testIdentity(directory) && ::testManager(directory);
    ModuleFramework::ModuleManager::instance().shutdown();
    return result ? 0 : 1;
}
