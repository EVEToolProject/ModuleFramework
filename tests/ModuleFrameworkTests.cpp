#include <ModuleFramework/ModuleManager.hpp>

#include "Library/DynamicLibrary.hpp"
#include "TestInterfaces.hpp"
#include "Library/LinuxNativeLibrary.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <functional>
#include <dlfcn.h>
#include <iostream>
#include <thread>
#include <atomic>
#include <vector>

namespace
{
bool check(bool condition, const char* message)
{
    if (!condition)
        std::cerr << message << '\n';
    return condition;
}

constexpr std::uint32_t testId = 0xffff0001;
constexpr std::uint32_t missingId = 0xffff0002;

std::vector<std::byte> testPayload()
{
    const std::uint32_t words[] = {::testId, 1, 0};
    std::vector<std::byte> payload(sizeof(words));
    std::memcpy(payload.data(), words, sizeof(words));
    return payload;
}

class MockNativeLibrary final : public ModuleFramework::NativeLibrary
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

    void* findLoadedLibrary(std::uint32_t id,
                            std::string& error) const override
    {
        if (this->failStatus)
        {
            error = "mapping check failed";
            return nullptr;
        }
        error.clear();
        return this->mapped && id == ::testId ? &this->token : nullptr;
    }

    std::optional<std::vector<std::byte>> readMetadata(
        const std::filesystem::path&, std::string& error) const override
    {
        error.clear();
        return ::testPayload();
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
    ModuleFramework::DynamicLibrary library(native, ::testId);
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
    ModuleFramework::LinuxNativeLibrary native;
    std::string error;
    if (!::check(!native.findLoadedLibrary(::testId, error) && error.empty(), "initially unmapped"))
        return false;

    const auto target = directory / "libTestModule.so";
    const auto payload = native.readMetadata(target, error);
    if (!::check(payload && *payload == ::testPayload() && error.empty(), "raw metadata before dlopen"))
        return false;

    std::error_code filesystemError;
    const auto temporary = directory / "identity-test";
    if (!std::filesystem::create_directory(temporary, filesystemError))
        return ::check(false, "create isolated test directory");

    const auto renamed = temporary / "renamed.bin";
    std::ofstream(temporary / "aaa-unrelated.txt") << "not an ELF file";
    const bool copied = std::filesystem::copy_file(target, renamed, filesystemError);
    auto* external = copied ? ::dlopen(renamed.c_str(), RTLD_NOW | RTLD_LOCAL) : nullptr;
    ModuleFramework::DynamicLibrary library(native, ::testId);
    const bool blocked = ::check(external != nullptr, "load renamed copy")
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
        && ::check(native.findLoadedLibrary(::testId, error) && error.empty(), "identity in RAM");
    result = ::check(library.close(), "close symlink target") && result;
    result = ::check(!native.findLoadedLibrary(::testId, error) && error.empty(), "identity unmapped") && result;

    std::filesystem::remove(temporary / "libTestModule.so", filesystemError);
    std::filesystem::create_symlink(std::filesystem::canonical(target, filesystemError),
                                    temporary / "libWrongId.so", filesystemError);
    ModuleFramework::DynamicLibrary wrong(native, ::missingId);
    result = ::check(!wrong.discover({temporary}) && !wrong.error().empty(), "reject wrong identity") && result;
    std::filesystem::remove_all(temporary, filesystemError);
    return result && ::check(!filesystemError, "remove test directory");
}

bool testAccessLock()
{
    ModuleFramework::ModuleAccessLock lock;
    {
        ModuleFramework::ActiveCall first(lock);
        ModuleFramework::ActiveCall second(lock);
        ModuleFramework::ExclusiveAccess exclusive(lock);
        if (!::check(first && second && !exclusive, "shared access excludes exclusive access"))
            return false;
        auto moved = std::move(first);
        if (!::check(!first && moved, "shared guard transfers ownership"))
            return false;
    }
    {
        ModuleFramework::ExclusiveAccess exclusive(lock);
        ModuleFramework::ActiveCall shared(lock);
        if (!::check(exclusive && !shared, "exclusive access excludes shared access"))
            return false;
    }
    {
        ModuleFramework::ActiveCall shared(lock);
        lock.block();
        ModuleFramework::ActiveCall denied(lock);
        if (!::check(shared && !denied, "shutdown blocks new calls but preserves existing access"))
            return false;
    }
    ModuleFramework::ExclusiveAccess exclusive(lock);
    ModuleFramework::ActiveCall shared(lock);
    return ::check(!exclusive && !shared, "shutdown remains blocked after releasing active calls");
}

struct TestConsumer : public ModuleFramework::ExportGroup
{
    TestConsumer() = default;
    int cleanups = 0;
    std::function<void()> onCleanup;

    void cleanup() noexcept override
    {
        ++this->cleanups;
        if (this->onCleanup)
            this->onCleanup();
    }
};

template<class Interface>
bool invalidated(ModuleFramework::Export<Interface>& entry)
{
    if (entry)
        return false;
    try
    {
        (void)entry.acquire();
    }
    catch (const ModuleFramework::InvalidExportAccess&)
    {
        return true;
    }
    return false;
}

bool testExports(ModuleFramework::ModuleManager& manager)
{
    ::TestConsumer firstGroup;
    ::TestConsumer secondGroup;
    auto first = manager.acquire<::ITestExport>(::testId, {1, 0}, firstGroup);
    auto second = manager.acquire<::ISecondTestExport>(::testId, {1, 0}, secondGroup);
    bool denied = false;
    firstGroup.onCleanup = [&] {
        denied = !first->acquire();
        first.reset();
    };
    if (!first || !second)
        return false;
    {
        auto firstAccess = first->acquire();
        auto secondAccess = second->acquire();
        if (!::check(firstAccess && secondAccess && firstAccess.call<&::ITestExport::value>() == 42
                     && secondAccess.call<&::ISecondTestExport::otherValue>() == 17,
                     "one access permits multiple typed calls")
            || !::check(!manager.unload(::testId).ok && !manager.reload(::testId).ok,
                        "active accesses block unload and reload")
            || !::check(firstGroup.cleanups == 0 && secondGroup.cleanups == 0, "blocked unload does not call cleanup"))
            return false;

        secondAccess.revoke();
        if (!::check(!secondAccess && firstAccess && !manager.unload(::testId).ok,
                     "revoking one access preserves the other"))
            return false;
    }

    if (!::check(manager.unload(::testId).ok && !manager.isLoaded(::testId),
                 "a retained export does not block unload")
        || !::check(denied && !first && firstGroup.cleanups == 1 && secondGroup.cleanups == 1,
                    "exclusive cleanup blocks new access")
        || !::check(::invalidated(*second), "retained export throws on acquisition")
        || !::check(manager.load(::testId).ok && ::invalidated(*second),
                    "reload cannot revive a stale export"))
        return false;

    static_assert(!std::is_default_constructible_v<ModuleFramework::Export<::ITestExport>>);
    static_assert(!std::is_copy_constructible_v<ModuleFramework::Export<::ITestExport>>);
    static_assert(!std::is_move_constructible_v<ModuleFramework::Export<::ITestExport>>);
    static_assert(!std::is_copy_assignable_v<ModuleFramework::Export<::ITestExport>>);
    static_assert(!std::is_move_assignable_v<ModuleFramework::Export<::ITestExport>>);
    static_assert(!std::is_copy_constructible_v<ModuleFramework::Export<::ITestExport>::Access>);
    static_assert(!std::is_move_constructible_v<ModuleFramework::Export<::ITestExport>::Access>);
    static_assert(!std::is_copy_assignable_v<ModuleFramework::Export<::ITestExport>::Access>);
    static_assert(!std::is_move_assignable_v<ModuleFramework::Export<::ITestExport>::Access>);

    static_assert(!std::is_constructible_v<ModuleFramework::Export<::ITestExport>,
                  std::shared_ptr<ModuleFramework::ExportGroup>, ::ITestExport*>);
    auto exported = manager.acquire<::ITestExport>(::testId, {1, 0}, secondGroup);
    if (!::check(exported && *exported && !*second, "consumer can acquire a fresh export"))
        return false;
    auto access = exported->acquire();
    auto other = exported->acquire();
    auto third = exported->acquire();
    other.revoke();
    exported.reset();
    if (!::check(!access && !other && !third && !exported, "reset revokes all accesses")
        || !::check(manager.reload(::testId).ok, "revocation releases all guards"))
        return false;
    try
    {
        access.call<&::ITestExport::value>();
        return ::check(false, "invalid access must throw");
    }
    catch (const ModuleFramework::InvalidExportAccess&) {}

    exported = manager.acquire<::ITestExport>(::testId, {1, 0}, secondGroup);
    if (!exported)
        return false;
    auto alive = exported->acquire();
    auto moved = std::move(exported);
    if (!::check(!exported && moved && alive && alive.call<&::ITestExport::value>() == 42,
                 "moving ownership preserves access"))
        return false;
    moved.reset();
    if (!::check(!alive && manager.reload(::testId).ok, "destruction revokes and releases guards"))
        return false;
    try
    {
        alive.call<&::ITestExport::value>();
        return ::check(false, "destroyed owner access must throw");
    }
    catch (const ModuleFramework::InvalidExportAccess&) {}
    return true;
}

bool testExportGroups(ModuleFramework::ModuleManager& manager)
{
    ::TestConsumer source;
    ::TestConsumer destination;
    ::TestConsumer separate;
    auto root = manager.acquire<::ITestExport>(::testId, {1, 0}, source);
    auto other = manager.acquire<::ISecondTestExport>(::testId, {1, 0}, source);
    if (!root || !other)
        return false;
    auto children = root->acquire().call<&::ITestExport::children>();
    auto child = root->acquire().call<&::ITestExport::child>();
    auto reference = root->acquire().call<&::ITestExport::childReference>();
    if (!::check(children.size() == 3 && children[0] && !children[1] && children[2]
                 && child && reference && reference->acquire().call<&::ISecondTestExport::otherValue>() == 17,
                 "typed child results preserve null positions"))
        return false;

    auto clone = child->createExport();
    auto independent = child->createExport(destination);
    if (!clone || !independent)
        return false;
    {
        auto access = child->acquire();
        if (!::check(access && !child->split(separate) && !child->changeGroup(*independent),
                     "live access prevents group change and split"))
            return false;
    }
    if (!::check(child->changeGroup(*independent) && clone->split(separate)
                 && root->changeGroup(*independent), "transfer and split across interface types"))
        return false;

    bool lastSawLiveExports = false;
    source.onCleanup = [&] { children.clear(); };
    separate.onCleanup = [&] {
        lastSawLiveExports = *root && *other && *clone && *reference && *independent && *child;
    };
    if (!::check(manager.reload(::testId).ok && source.cleanups == 1 && destination.cleanups == 1
                 && separate.cleanups == 1 && children.empty() && lastSawLiveExports,
                 "all cleanup callbacks precede forced invalidation")
        || !::check(::invalidated(*root) && ::invalidated(*other) && ::invalidated(*clone)
                    && ::invalidated(*child) && ::invalidated(*reference) && ::invalidated(*independent),
                    "invalidate all retained exports including child results"))
        return false;

    auto original = std::make_unique<::TestConsumer>();
    auto target = std::make_unique<::TestConsumer>();
    auto transferred = manager.acquire<::ITestExport>(::testId, {1, 0}, *original);
    auto anchor = manager.acquire<::ISecondTestExport>(::testId, {1, 0}, *target);
    if (!transferred || !anchor)
        return false;
    auto retained = transferred->createExport();
    if (!retained || !transferred->changeGroup(*anchor))
        return false;
    original.reset();
    if (!::check(::invalidated(*retained) && *transferred && transferred->acquire(),
                 "transfer unlinks the export from the original consumer"))
        return false;
    target.reset();
    if (!::check(::invalidated(*transferred) && ::invalidated(*anchor),
                 "new consumer tracks transferred and original exports"))
        return false;

    auto temporary = std::make_unique<::TestConsumer>();
    auto escaped = manager.acquire<::ITestExport>(::testId, {1, 0}, *temporary);
    if (!escaped)
        return false;
    auto held = escaped->acquire();
    temporary.reset();
    if (!::check(!held && ::invalidated(*escaped) && manager.reload(::testId).ok,
                 "consumer destruction revokes access and detaches surviving export"))
        return false;

    ::TestConsumer earlier;
    auto later = std::make_unique<::TestConsumer>();
    auto left = manager.acquire<::ITestExport>(::testId, {1, 0}, earlier);
    auto right = manager.acquire<::ITestExport>(::testId, {1, 0}, *later);
    if (!left || !right)
        return false;
    earlier.onCleanup = [&] { later.reset(); };
    if (!::check(manager.reload(::testId).ok && earlier.cleanups == 1 && !later
                 && ::invalidated(*left) && ::invalidated(*right),
                 "earlier cleanup can destroy a later consumer"))
        return false;

    ::TestConsumer expired;
    auto released = manager.acquire<::ITestExport>(::testId, {1, 0}, expired);
    released.reset();
    if (!::check(manager.reload(::testId).ok && expired.cleanups == 0, "empty groups expire"))
        return false;

    // Independent consumers can register groups concurrently; manager topology is stable.
    std::atomic<bool> success{true};
    std::vector<std::thread> workers;
    for (int index = 0; index < 8; ++index)
        workers.emplace_back([&] {
            for (int repeat = 0; repeat < 200; ++repeat)
            {
                ::TestConsumer initial;
                ::TestConsumer target;
                auto root = manager.acquire<::ITestExport>(::testId, {1, 0}, initial);
                const bool available = root && static_cast<bool>(root->acquire());
                if (!available || !root->split(target))
                    success = false;
            }
        });
    for (auto& worker : workers)
        worker.join();
    return ::check(success && manager.reload(::testId).ok, "concurrent independent group registration");
}

bool testManager(const std::filesystem::path& directory)
{
    auto& manager = ModuleFramework::ModuleManager::instance();
    if (!::check(manager.registerModules({::missingId, ::testId}), "register")
        || !::check(manager.registerModules({::testId}), "duplicate register")
        || !::check(manager.modules().size() == 2, "persistent registrations")
        || !::check(!manager.load(::testId).ok, "missing search path"))
        return false;

    // Load using a non-canonical spelling before the manager has discovered the module.
    auto* firstExternal = ::dlopen((directory / "." / "libTestModule.so").c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!::check(firstExternal != nullptr, "external handle before discovery"))
        return false;
    manager.addSearchPath(directory);
    manager.addSearchPath(directory);

    const auto beforeLoad = manager.modules();
    const auto firstRecord = std::ranges::find(beforeLoad, ::testId, &ModuleFramework::ModuleInfo::id);
    const bool detected = ::check(firstRecord != beforeLoad.end()
        && firstRecord->status == ModuleFramework::LibraryStatus::Found && firstRecord->statusError.empty(),
        "mapping detected before first manager load")
        && ::check(!manager.load(::testId).ok, "reject first load while mapped");
    const bool firstReleased = ::check(::dlclose(firstExternal) == 0, "release first external handle");
    if (!detected || !firstReleased)
        return false;
    if (!::check(manager.searchPaths().size() == 1, "deduplicate paths")
        || !::check(!manager.load(::missingId).ok, "missing module")
        || !::check(firstRecord->version && firstRecord->version->major == 1, "version available before load")
        || !::check(!manager.load(::testId, ModuleFramework::Version{2, 0}).ok, "incompatible version")
        || !::check(manager.load(::testId, ModuleFramework::Version{1, 0}).ok, "load")
        || !::check(manager.modules().size() == 3, "module registered its dependency"))
        return false;

    if (!::testExports(manager) || !::testExportGroups(manager))
        return false;

    auto* external = ::dlopen((directory / "libTestModule.so").c_str(), RTLD_NOW | RTLD_LOCAL);
    if (!::check(external != nullptr, "external handle"))
        return false;

    const auto unload = manager.unload(::testId);
    const auto records = manager.modules();
    const auto record = std::ranges::find(records, ::testId, &ModuleFramework::ModuleInfo::id);
    const bool retained = ::check(!unload.ok && !manager.isLoaded(::testId), "unload with external handle")
        && ::check(record != records.end()
            && record->status == ModuleFramework::LibraryStatus::Found && record->statusError.empty(),
            "retained mapping status")
        && ::check(!manager.load(::testId).ok, "reject load while mapped");
    const bool released = ::check(::dlclose(external) == 0, "release external handle");
    if (!retained || !released)
        return false;

    return ::check(manager.load(::testId).ok, "reopen after external release")
        && ::check(manager.reload(::testId).ok, "hot reload")
        && ::check(manager.unload(::testId).ok, "unload")
        && ::check(manager.modules().size() == 3, "registrations survive unload");
}
}

int main(int argc, char** argv)
{
    if (argc != 2)
        return 1;
    const std::filesystem::path directory(argv[1]);
    const bool result = ::testAccessLock() && ::testMock(directory) && ::testIdentity(directory) && ::testManager(directory);
    ModuleFramework::ModuleManager::instance().shutdown();
    return result ? 0 : 1;
}
