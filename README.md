# ModuleFramework

Shared module infrastructure for EVETool. Project-wide documentation is maintained in [EVEToolProject/master](https://github.com/EVEToolProject/master).

## Build

Build with CMake 3.20 or later and a C++20 compiler on Linux or WSL with glibc.

```sh
cmake -S . -B build
cmake --build build
```

`ModuleFramework::Interfaces` provides the module ABI and
`ModuleFramework::Core` provides the shared host implementation. Plugins that
only implement the module contract link the interface target.

## Plugin and consumer contracts

A plugin defines `MODULE_FRAMEWORK_IDENTITY(1, major, minor)` exactly
once in its C++ source and provides the two C-linkage creation/destruction
entry points in `ModuleFramework/Module.hpp`. Linux stores the ID and version
in a retained, allocated ELF note. Discovery identifies registered libraries by their embedded ID and reads their
version without opening them, independently of the filename. The
manager checks compatibility before loading. Module IDs are nonzero uint32_t
values assigned manually, independently of display names; IDs must be unique.
The ELF note payload consists of three uint32_t values: ID, major, minor (12 bytes).
IDs 0xffff0001–0xffff0003 are reserved for framework tests.
Plugin initialization belongs in the create entry point. The module owns the objects
it returns from `findExport` and keeps them alive until destruction.

Use the singleton in the shared Core. Register module IDs explicitly; a module
may register its dependencies during creation. Registration is idempotent and
keeps a persistent record even when the library is missing. Append search paths
in priority order. Each DynamicLibrary scans regular files (including symlinks
to regular files) in those directories. The first valid matching ID wins,
with candidates sorted by path within each directory. Unrelated or unreadable
files are skipped.
Optional configuration files list one directory per line; relative paths are
resolved from the file's directory. Blank lines and comments are ignored.
Loading rechecks discovery, validates metadata, and never reopens a still-mapped
library. The status flags Found, Opened, and NotMapped are independent:
absence in memory can be checked even without a discovered file.
`DynamicLibrary::Load` checks the module ID against loaded ELF notes before
calling its private `open`; the version is ignored for this mapping check.
Discovery resolves a canonical path and reads metadata from its ELF program
headers. The loader scan reads only notes inside readable load segments;
it does not access filenames or the filesystem. NativeLibrary reads raw note payloads from disk and finds loaded libraries by
numeric ID; DynamicLibrary interprets the version. The address returned
by findLoadedLibrary is a non-owning load bias, not a dlopen handle. A mapped ID or a failed scan
blocks loading. The same ID under another name also blocks loading, while
unrelated libraries with the same filename do not. Separate loader namespaces,
concurrent unmanaged loading, and replacing the binary during a load operation
are outside the contract. Use glibc 2.35 or newer and a GNU-compatible
assembler/linker supporting SHF_GNU_RETAIN. Call shutdown on the owning
thread before destroying host consumer contexts.

Serialize manager topology, discovery, load, unload, shutdown and status operations
on the owning thread. Independent consumers may acquire exports and create groups
concurrently while manager topology is stable; Core protects its group registry.
The module itself must support the concurrent calls made by its consumers.

Derive the consumer from `ModuleFramework::ExportGroup` and override
`void cleanup() noexcept`. Pass `*this` to `manager.acquire<T>(id, version, *this)`.
Use one group per module at a time. Multiple acquisitions share a registration
until its last export is released or invalidated. An empty group can be reused.

Acquisition, cloning and interface results return `std::unique_ptr<ModuleFramework::Export<T>>`.
A null pointer means creation failed or the module returned null. A non-null
pointer can outlive the module. Test `owner && *owner` for a live export.
Calling `owner->acquire()` on an invalidated export throws `InvalidExportAccess`.
A temporarily busy module returns an empty access. Check the access before using
`access.call<&Interface::method>(args...)`. Calling through a revoked access
throws `InvalidExportAccess`. Interface methods are noexcept. Independent values
pass through directly. Interface pointers and references share the parent group.
Vectors become `std::vector<std::unique_ptr<Export<T>>>` with null positions preserved.

Exports and accesses cannot be copied or moved. Moving the owning pointer preserves
the export address. Destroying an export revokes its accesses. Keep each export
private to its consumer. Clone with `owner->createExport()` or pass another group
to `owner->createExport(consumer)`. Use `owner->split(consumer)` or
`owner->changeGroup(*destination)` to transfer a single export without live
accesses. Cross-module transfers are rejected.

An active access prevents unload from starting. With exclusive module access,
Core calls each still-live group's `cleanup()` once, without holding the registry
mutex. Detach external resources such as GTK widgets here. Cleanup may release
exports or destroy other consumers. After all callbacks, Core invalidates every
remaining export before destroying the module and closing its library. The module
owns the underlying objects. Invalidated exports never revive on reload.
Destroying a consumer also invalidates escaped exports and revokes their accesses,
without calling virtual cleanup from the base destructor.

Serialize consumer destruction with unload and synchronize operations on each
group, including cleanup and invalidation. Never destroy, reset or revoke an owner
or access during a call, including via reentrancy. Run cleanup on the consumer's
required thread. Do not wait for operations blocked by unload. Independent groups
can register concurrently while manager topology is stable.

For GCC-built plugins, compile with `-fno-gnu-unique` to avoid loader pinning.

## Regression tests

```sh
cmake -S . -B build -DMODULEFRAMEWORK_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

The tests exercise a mock native loader and a real Linux module, including
failed operations, persistent registration, reentrant dependency registration,
external loader references, and unloading/reopening.
