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

Each consumer declares its required module version and owns private, noncopyable,
nonmovable `Export<T>` slots. Initialize a new slot directly via
`manager.acquire<T>(id, version, cleanup, context)`, or fill an empty slot with
`manager.acquireInto(slot, id, version, cleanup, context)` (returns false on failure;
does not overwrite an occupied slot). A scope-local `auto access = slot.acquire()`
is also noncopyable and nonmovable. Check it before using
`access.call<&Interface::method>(args...)`; invoking an invalid access throws
`ModuleFramework::InvalidExportAccess`. No raw pointer or reference operators exist.
The interface method must be noexcept; supported results are independent values,
module interface pointers/references (new exports in the same group), and vectors
of interface pointers (returned as `std::list<Export<T>>`, with stable element
addresses). Use direct initialization, list emplacement/splicing or owning
pointers to stable exports, not assignment or moving an export.

`createExport()` explicitly creates a new independent slot in the same group;
`createExport(cleanup, context)` creates one in its own group. Use a fresh cleanup
group when another consumer owns the new export unless the existing cleanup
context is responsible for both. `createExportInto(slot, ...)` initializes an empty
existing slot with either grouping option, including a newly emplaced list node.
`split(cleanup, context)` and
`changeGroup(destination)` affect only the calling export, reject a live Access
and never transfer across module instances. `reset()` and destruction revoke all
Access objects and release their ActiveCall guards. The guard remains held for
the entire lifetime of a valid Access, not just its call.

Consumers synchronize their own exports, accesses, and cleanup callbacks,
including reentrant calls: never reset, revoke, or destroy a slot or its access
while its call is executing. Never expose existing exports, access objects or
raw module interface pointers to others; create a new export instead. Ensure
cleanup context and callback code remain valid until the last export in the
group is gone and any running cleanup has returned. Cleanup executes on the
unload caller's thread under exclusive module access; it must detach external
resources and release the corresponding exports without trying to acquire
the unloading module. Cleanup may run again if an unload is refused.
An active access prevents cleanup from starting. Core invokes each live group
once per attempt, releases its temporary ownership and refuses unload if any
group survives. Unload can also fail if the library remains mapped.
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
