---
icon: fontawesome/solid/puzzle-piece
---

# Module Manager
The module manager (`sys/module/`, `ng/module.h`) keeps track of every kernel module: Newgoat itself, the modules built into it, and the modules loaded from outside.

## Module types
| Type | Description |
|-|-|
| Kernel | Newgoat itself, called `ng`. It is already running, so it has no `init()` or `dispose()`, and it can't be disposed. |
| Built-in | Modules in the Newgoat codebase. They share Newgoat's ELF image and memory region, and the symbols they export are part of the kernel's exports. |
| Dynamic | Modules outside Newgoat, loaded from an ELF file. |

## Module statuses
| Status | Description |
|-|-|
| Not Initialized | The module's `init()` hasn't been called. |
| Initializing | The module's `init()` is running. |
| Online | The module's `init()` succeeded. |
| Disposing | The module's `dispose()` is running. |
| Failure | The module's `init()` returned a non-OK status. |

## Dynamic module format
A dynamic module is an `ET_DYN` ELF file with `ELFOSABI_NEWGOATKM` (43) in its OSABI field. It can't have a `PT_INTERP` or `PT_TLS` segment.

The linker can't set the OSABI field, so it has to be patched in after linking:

```sh
printf '\053' | dd of=module.ngk bs=1 seek=7 count=1 conv=notrunc
```

### The module descriptor
Every module exports an `ngmodule_desc_t`. A dynamic module places it in its `.ngmodule_desc` section, which must hold exactly one descriptor, aligned on 8 bytes.

This structure is part of the module ABI and isn't expected to change.

| Offset | Name | Type | Description |
|-|-|-|-|
| 0 | `magic` | `uint64_t` | `0x00474E45'564F4C49` (`"ILOVENG\0"` in little-endian). |
| 8 | `name` | `char[128]` | The module's name, e.g. `viorng`. Must be non-empty and null-terminated. |
| 136 | `description` | `const char *` | The module's description, e.g. `"Driver for the VirtIO RNG device"`. Optional. |
| 144 | `dependencies` | `const char *const *` | The names of the modules this module relies on. Must include the kernel, `ng`. |
| 152 | `dependency_count` | `uint32_t` | The number of entries in `dependencies`. |
| 156 | `min_kernel_version` | `uint32_t` | Reserved: stored, but not checked yet. |
| 160 | `init` | `ngstatus_t (*)()` | Called when the module is started. Mandatory. |
| 168 | `dispose` | `void (*)()` | Called when the module is disposed, including after `init()` failed. Mandatory. |

`dispose()` must be able to release whatever a failed `init()` left behind.

The descriptor lives in the module's own memory: it can't be read once the module has been disposed.

## Exporting and importing symbols
Symbols are exported with the `NG_EXPORT(symbol)` macro, which adds an entry to the `.ng_exports` section.

- The kernel's `.ng_exports` holds the exports of the kernel and of every built-in module.
- A dynamic module's `.ng_exports` holds its own exports.

A dynamic module can only import symbols from the modules listed in its dependencies, searched in the order it lists them. A dependency on the kernel or on any built-in module gives access to the kernel's exports.

Loading fails with `NGS_NOT_FOUND` if an imported symbol isn't exported by any dependency.

## Writing a module
```c
#include <ng/log.h>
#include <ng/module.h>
#include <ng/status.h>

#define KLOG_COMPONENT "m/hello"

static const char *const hello_dependencies[] = { NGMODULE_KERNEL_NAME };

static ngstatus_t hello_init() {
    klinfo("Hello!");
    return NGS_OK;
}

static void hello_dispose() {}

NG_MODULE_DESC(hello_module) = {
    .magic            = NGMODULE_DESC_MAGIC,
    .name             = "hello",
    .dependencies     = hello_dependencies,
    .dependency_count = _Countof(hello_dependencies),
    .init             = hello_init,
    .dispose          = hello_dispose,
};
```

A built-in module declares its descriptor as a `static const ngmodule_desc_t`, then registers it with `NG_MODULE_BUILTIN(descriptor)`.

`test/module-hello.c` is a working example, built by `test.mk`.

## Boot sequence
`module_init()` registers the kernel, then registers and starts every built-in module and every module passed by the bootloader.

Those modules come in no particular order, so a module whose dependencies aren't online yet is retried in the next round. Rounds go on until one makes no progress: the modules still waiting are then reported with `NGS_DEPENDENCIES_UNMET`.

A module whose `init()` fails during boot is disposed right away.

## API
### `const ngmodule_t *module_get_kernel()`
Returns the kernel's module, creating it on first use. It needs no allocation, so it works before the memory manager is up: the MMU uses it to map the kernel.

Returns `nullptr` if the bootloader didn't describe the kernel's executable.

### `ngstatus_t module_init()`
Sets up the module manager and starts the boot modules, as described in [Boot sequence](#boot-sequence).

### `ngstatus_t module_load(const uint8_t *base, size_t size, ngmodule_t **out)`
Loads a dynamic module from its file, without starting it. The file is copied, so the caller can free it afterwards.

| Status | Meaning |
|-|-|
| `NGS_ALREADY_EXISTS` | A module with the same name is already loaded. |
| `NGS_DEPENDENCIES_UNMET` | A dependency isn't loaded or isn't online. |
| `NGS_NOT_FOUND` | An imported symbol isn't exported by any dependency. |
| `NGS_EXEC_INVALID_FMT` | The descriptor is missing or invalid. |

### `ngstatus_t module_start(ngmodule_t *module)`
Calls the module's `init()`.

| Status | Meaning |
|-|-|
| `NGS_ALREADY_LOADED` | The module is the kernel, or its `init()` has already been called. |
| `NGS_FAILURE` | `init()` failed. The module is left in the Failure status, and the caller can then dispose of it. |

### `ngstatus_t module_dispose(ngmodule_t *module)`
Calls the module's `dispose()` if its `init()` was ever called, then frees the module.

A built-in module only has its `ngmodule_t` freed, as unmapping kernel memory could cause a memory access violation in kernel mode.

| Status | Meaning |
|-|-|
| `NGS_UNSUPPORTED` | The module is the kernel, or another loaded module depends on it, whatever that module's status. |
| `NGS_NOT_READY` | The module is being initialized or disposed. |

### `ngstatus_t module_query_symbol(uintptr_t address, const ngmodule_t **out_module, const char **out_symname, uintptr_t *out_symbase, uintptr_t *out_offset)`
Finds the module whose memory region holds `address`, and the symbol at or below it. Backtraces use it.

- Built-in modules aren't scanned: their addresses belong to the kernel.
- If a module matches but no symbol does, it returns `NGS_OK` with `out_symname` set to `nullptr`, and `out_symbase` and `out_offset` set to 0.
- It returns `NGS_UNKNOWN` when no module's memory region holds `address`.
- It doesn't write to any module.
- It is safe to call while the kernel is aborting: it returns `NGS_NOT_READY` rather than wait for the module list.

### `size_t module_count()`
Returns the number of modules, kernel included.

### `ngstatus_t module_get(size_t index, const ngmodule_t **out)`
Returns the module at `index`, which must be less than `module_count()`. The kernel is always at index 0.

## What a module can't do
A module must never hook into the kernel in any way, such as by replacing trap vectors or patching kernel code in memory. A module that does is considered malware.

A watchdog is meant to enforce this, but its design is still to be decided.
