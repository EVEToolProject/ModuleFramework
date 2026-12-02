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

A plugin provides the three C-linkage entry points declared in
`ModuleFramework/Module.hpp`. Metadata must remain valid while the library is
open. Discovery locates the registered library by filename without opening it.
The manager reads metadata at load time and checks the registered ID.
Plugin initialization belongs in the create entry point. The module owns the objects
it returns from `findExport` and keeps them alive until destruction.

Use the singleton in the shared Core. Register module IDs explicitly; a module
may register its dependencies during creation. Registration is idempotent and
keeps a persistent record even when the library is missing. Append search paths
in priority order. On Linux, discovery checks lib<ID>.so in each directory.
Optional configuration files list one directory per line; relative paths are
resolved from the file's directory. Blank lines and comments are ignored.
Loading rechecks discovery, validates metadata, and never reopens a still-mapped
library. The status flags Found, Opened, and NotMapped describe the library;
the module object is distinct from its handle. Discovery stores a canonical
absolute path, which is also used for loading. Linux compares only the basename
of that path against names reported by the dynamic loader. This needs no file
identity or mapping snapshot and supports managed symlinks. The previous path
is retained until its filename is confirmed unmapped. A matching basename
blocks loading even when another directory contains the file. An unknown
mapping status also blocks loading and is reported separately. External loads
under different basenames or loader namespaces are outside the supported
contract. Call shutdown on the owning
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
