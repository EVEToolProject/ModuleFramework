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

Run manager operations and visits on a single owning thread. Consumers declare
their required version and acquire an interface with a cleanup callback.
A move-only `Export` allows access through `visit` while the library is loaded.
Use the interface and any borrowed values within that visit. If a host toolkit
retains a widget from a visit, keep the corresponding export until the widget
is detached. Cleanup callbacks detach consumers and reset their exports.
Keep the cleanup context alive while its export is held. Unload can be retried
if a consumer retains an export, a visit is active, or the library remains
mapped. For GCC-built plugins, compile with `-fno-gnu-unique` to avoid
loader pinning from GNU unique symbols.

## Regression tests

```sh
cmake -S . -B build -DMODULEFRAMEWORK_BUILD_TESTS=ON
cmake --build build
ctest --test-dir build --output-on-failure
```

The tests exercise a mock native loader and a real Linux module, including
failed operations, persistent registration, reentrant dependency registration,
external loader references, and unloading/reopening.
