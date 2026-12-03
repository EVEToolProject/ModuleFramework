#include <ModuleFramework/ModuleManager.hpp>

#include "DynamicLibrary.hpp"
#include "TestInterfaces.hpp"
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

constexpr std::uint32_t testId = 0xffff0001;
constexpr std::uint32_t missingId = 0xffff0002;

std::vector<std::byte> testPayload()
{
    const std::uint32_t words[] = {::testId, 1, 0};
    std::vector<std::byte> payload(sizeof(words));
    std::memcpy(payload.data(), words, sizeof(words));
    return payload;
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
    ModuleFramework::Detail::DynamicLibrary library(native, ::testId);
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
    ModuleFramework::Detail::DynamicLibrary library(native, ::testId);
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
    ModuleFramework::Detail::DynamicLibrary wrong(native, ::missingId);
    result = ::check(!wrong.discover({temporary}) && !wrong.error().empty(), "reject wrong identity") && result;
    std::filesystem::remove_all(temporary, filesystemError);
    return result && ::check(!filesystemError, "remove test directory");
}

bool testAccessLock()
{
    ModuleFramework::Detail::ModuleAccessLock lock;
    {
        ModuleFramework::Detail::ActiveCall first(lock);
        ModuleFramework::Detail::ActiveCall second(lock);
        ModuleFramework::Detail::ExclusiveAccess exclusive(lock);
        if (!::check(first && second && !exclusive, "shared access excludes exclusive access"))
            return false;
        auto moved = std::move(first);
        if (!::check(!first && moved, "shared guard transfers ownership"))
            return false;
    }
    {
        ModuleFramework::Detail::ExclusiveAccess exclusive(lock);
        ModuleFramework::Detail::ActiveCall shared(lock);
        if (!::check(exclusive && !shared, "exclusive access excludes shared access"))
            return false;
    }
    {
        ModuleFramework::Detail::ActiveCall shared(lock);
        lock.block();
        ModuleFramework::Detail::ActiveCall denied(lock);
        if (!::check(shared && !denied, "shutdown blocks new calls but preserves existing access"))
            return false;
    }
    ModuleFramework::Detail::ExclusiveAccess exclusive(lock);
    ModuleFramework::Detail::ActiveCall shared(lock);
    return ::check(!exclusive && !shared, "shutdown remains blocked after releasing active calls");
}

bool testExports(ModuleFramework::ModuleManager& manager)
{
    struct CleanupContext
    {
        ModuleFramework::Export<::ITestExport> first;
        bool denied = false;
    } context;

    context.first = manager.acquire<::ITestExport>(::testId, {1, 0}, [](void* pointer) noexcept {
        auto& context = *static_cast<CleanupContext*>(pointer);
        context.denied = !context.first.acquire();
        context.first.reset();
    }, &context);

    int refused = 0;
    auto second = manager.acquire<::ISecondTestExport>(::testId, {1, 0}, [](void* context) noexcept {
        ++*static_cast<int*>(context);
    }, &refused);

    {
        auto firstAccess = context.first.acquire();
        auto secondAccess = second.acquire();
        if (!::check(firstAccess && secondAccess && firstAccess->value() == 42
                     && (*firstAccess).value() == 42 && secondAccess->otherValue() == 17,
                     "one access permits multiple typed calls")
            || !::check(!manager.unload(::testId).ok && !manager.reload(::testId).ok,
                        "active accesses block unload and reload")
            || !::check(refused == 0, "blocked unload does not call cleanup"))
            return false;

        auto moved = std::move(firstAccess);
        secondAccess = {};
        if (!::check(!firstAccess && moved && !manager.unload(::testId).ok,
                     "moved access still blocks unload"))
            return false;
    }

    if (!::check(!manager.unload(::testId).ok && manager.isLoaded(::testId) && refused == 1,
                 "cleanup refusal blocks unload")
        || !::check(context.denied && !context.first.acquire(), "exclusive cleanup blocks new access")
        || !::check(static_cast<bool>(second.acquire()), "refusing export remains usable"))
        return false;

    second.reset();
    if (!::check(manager.unload(::testId).ok, "unload after consumer release")
        || !::check(manager.load(::testId).ok, "load after export cleanup")
        || !::check(!context.first.acquire(), "old export remains invalid after reload"))
        return false;

    auto exported = manager.acquire<::ITestExport>(::testId, {1, 0}, [](void*) noexcept {}, nullptr);
    auto access = exported.acquire();
    exported.reset();
    if (!::check(access && access->value() == 42 && !exported.acquire(),
                 "access remains valid after resetting export")
        || !::check(!manager.unload(::testId).ok, "access keeps module loaded after export reset"))
        return false;

    access = {};
    return ::check(manager.reload(::testId).ok, "release permits reload");
}

bool testExportGroups(ModuleFramework::ModuleManager& manager)
{
    struct Consumer
    {
        ModuleFramework::Export<::ITestExport> root;
        std::vector<ModuleFramework::Export<::ISecondTestExport>> children;
        int cleanups = 0;
    } consumer;

    consumer.root = manager.acquire<::ITestExport>(::testId, {1, 0}, [](void* context) noexcept {
        auto& consumer = *static_cast<Consumer*>(context);
        ++consumer.cleanups;
        consumer.root.reset();
        consumer.children.clear();
    }, &consumer);

    {
        auto access = consumer.root.acquire();
        if (!::check(access && access.call<&::ITestExport::value>() == 42, "scalar call"))
            return false;
        consumer.children = access.call<&::ITestExport::children>();
        consumer.children.push_back(access.call<&::ITestExport::child>());
        consumer.children.push_back(access.call<&::ITestExport::childReference>());
        if (!::check(consumer.children.size() == 4 && consumer.children[0].acquire()
                     && consumer.children[3].acquire(), "typed child results"))
            return false;
    }

    consumer.root.reset();
    if (!::check(manager.unload(::testId).ok && consumer.cleanups == 1 && consumer.children.empty(),
                 "one cleanup for all remaining children")
        || !::check(manager.load(::testId).ok, "load after grouped cleanup"))
        return false;

    int unusedCleanups = 0;
    {
        auto root = manager.acquire<::ITestExport>(::testId, {1, 0}, [](void* context) noexcept {
            ++*static_cast<int*>(context);
        }, &unusedCleanups);
        auto access = root.acquire();
        if (!::check(static_cast<bool>(access), "temporary root access"))
            return false;
        auto child = access.call<&::ITestExport::child>();
        root.reset();
        child.reset();
    }
    if (!::check(manager.unload(::testId).ok && unusedCleanups == 0, "expired group needs no cleanup")
        || !::check(manager.load(::testId).ok, "load after expired group"))
        return false;

    struct SplitConsumer
    {
        ModuleFramework::Export<::ITestExport> root;
        ModuleFramework::Export<::ISecondTestExport> first;
        ModuleFramework::Export<::ISecondTestExport> second;
        int sourceCalls = 0;
        int destinationCalls = 0;
    } split;

    split.root = manager.acquire<::ITestExport>(::testId, {1, 0}, [](void* context) noexcept {
        auto& split = *static_cast<SplitConsumer*>(context);
        ++split.sourceCalls;
        split.root.reset();
        split.first.reset();
        split.second.reset();
    }, &split);

    {
        auto access = split.root.acquire();
        if (!::check(static_cast<bool>(access), "split root access"))
            return false;
        split.first = access.call<&::ITestExport::child>();
        split.second = access.call<&::ITestExport::child>();
    }

    auto extracted = split.first.extract([](void* context) noexcept {
        auto& split = *static_cast<SplitConsumer*>(context);
        ++split.destinationCalls;
        split.first.reset();
        split.second.reset();
    }, &split);
    if (!::check(!split.first.acquire() && extracted.acquire(), "extract moves one handle to independent group"))
        return false;
    split.first = std::move(extracted);
    if (!::check(split.second.changeGroup(split.first), "move another handle into independent group")
        || !::check(split.root.mergeGroup(split.first), "merge source group into destination")
        || !::check(manager.unload(::testId).ok && split.sourceCalls == 1 && split.destinationCalls == 0,
                    "merged group invokes only destination callback"))
        return false;

    return ::check(manager.load(::testId).ok, "load after group transfer");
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
