# Code Writing Guidelines
## General
As per the [Philosophy](docs/docs/philosophy.md), "The kernel should consist of code that is readable and auditable, and not a mess."

## Code Style
### Blocks & braces
- Opening braces should be on the same line as the statement that introduces the block. (K&R style)
- Omit braces if unnecessary. If braces were omitted for a block, keep it on a single line.
- For switch statements, the inner contents of the block must be indented.

```c
void foo() {
    auto r = rand();

    if (r == 666) printf("You got 666!\n");
    else if (r == 23) {
        printf("You got 23.\n");
        exit(r);
    }

    switch (r) {
        case 1:  break;
        case 2:  break;
        default: break;
    }
}
```

### Comments
- Do not use comments for obvious / self-explainatory behavior

### Naming
- Use `snake_case` for every identifier, except for constants & non-functional macro definitions where uppercase `SNAKE_CASE` should be used.
- Type definitions must have the `_t` suffix.

```c
#define TIMER_BASE 0x20'000

const int TIMER_INFO_REGISTER     = 0;
const int TIMER_CONTROL1_REGISTER = 1;
const int TIMER_CONTROL2_REGISTER = 2;

struct timer_settings {
    int a;
    int b;
    int c;
};
typedef struct timer_settings timer_settings_t;

void foo() {
    return;
}

#define timer_apply_settings(sett) memcpy((void*)TIMER_BASE + TIMER_CONTROL1_REGISTER, sett, sizeof(timer_settings_t))
```

### C
The C parts of Newgoat are written in C2Y (the future C29)

Use the latest C standard features whenever possible, and prefer them over compiler-specific extensions.

C2Y & C23 provide these features that are often neglected by AI agents:
- defer blocks: `_Defer { printf("Goodbye!"); }`
- ... in cases (example: `case 1 ... 9`)
- `_Countof` operator to get the number of elements of a static array (example: `sizeof(thing) / sizeof(thing[0])` becomes `_Countof(thing)`)
- auto (example: `auto result = pmm_alloc(...)`)
- `nullptr` instead of `NULL`
- Number splitting with ' (example: `0xFFFF'FFFF'8000'8A28`)
- `[[]]` for attributes (example: `__attribute__(packed, used, format(printf, 1, 2))` becomes `[[gnu::packed,gnu::used,gnu::format(printf, 1, 2)]]`)
- `#embed` to embed files in arrays
  Example:
  ```c
  uint8_t myPng[] = {
  #embed "myPng.png"
  }
  ```

#### Newlines
A newline must be present at the end of every C source & C header file.

#### Functions
When declaring a function without parameters, please don't use `void` in the parameter list.

Example: 
- Don't: `void foo(void)`
- Do: `void foo()`

#### Order
A C file should follow this order:

- Compiler pragmas (especially `#pragma once` for header files)
- Includes
- Macros
- Constants
- Structures
- Enums
- Type definitions
- Global variables
- Static variables
- Functions
- Functional macros

```c
#include "timer.h"

#define TIMER_BASE 0x20'000

const int TIMER_INFO_REGISTER     = 0;
const int TIMER_CONTROL1_REGISTER = 1;
const int TIMER_CONTROL2_REGISTER = 2;

// structs & enums would go here

typedef struct {
    int a;
    int b;
    int c;
} timer_settings_t;

int timer_counter;
static int timer_resolution;

void foo() {
    return;
}

#define timer_apply_settings(sett) memcpy((void*)TIMER_BASE + TIMER_CONTROL1_REGISTER, sett, sizeof(*sett))
```

#### Exceptions
- In C header files, `#pragma once` should be preferred over the classic `#ifdef ..`, `#define ..` & `#endif` sequence.
- Pointer arithmetic can be used.

## Newgoat Conventions
### Status
In programming languages where an exception mechanism doesn't exist (C, assembly languages, ...), code written for Newgoat should have functions returning `ngstatus_t` (from [ng/status.h](include/ng/status.h)) if they might fail for various reasons. Possible status codes are in [status.h](include/ng/status.h).

If called code returns a non-OK status, a human-readable description can be obtained with `const char *ngstatus_string(ngstatus_t)`

#### Real-life example
`mmu_pm_new` in [mm/mmu.c](source/mm/mmu.c) (comments aren't present in the real file):

```c
ngstatus_t mmu_pm_new(pagemap_t **out_pm) {
    if (!out_pm) 
        // User has a skill issue: return INVALID_PARAMETER.
        return NGS_INVALID_PARAMETER;
    
    *out_pm = NULL;

    ngstatus_t status;

    void *pm_phys;
    if ((status = pmm_alloc_pages(1, &pm_phys)) != NGS_OK) 
        // PMM doing the crybaby: return the returned status.
        return status;

    void *root_phys;
    if ((status = pmm_alloc_pages(1, &root_phys)) != NGS_OK) {
        // Same thing as above.
        pmm_free_pages(pm_phys, 1);
        return status;
    }

    pagemap_t *pm = hhdmptr(pm_phys);
    spinlock_init(&pm->spinlock);
    pm->ptr = hhdmptr(root_phys);
    memset(pm->ptr, 0, PMM_PAGE_SIZE);

    if ((status = mmu_pm_postinit(pm)) != NGS_OK) {
        // Post-initialization code failed: return the returned status.
        pmm_free_pages(root_phys, 1);
        pmm_free_pages(pm_phys, 1);
        return status;
    }

    *out_pm = pm;

    // Yay success!
    return NGS_OK;
}
```

part of `kmain` in [main.c](source/main.c) (simplified, the real code uses a `KM_INIT` macro, and MMU is initialized by `mm_init`):

```c
auto result = mmu_init(); \
if (result != NGS_OK) \
    kabort("Couldn't initialize MMU: %s", ngstatus_string(result));
```

Example output:
`[   0.000000;  crit] The kernel encountered an unrecoverable error and can't continue: Couldn't initialize MMU: An invalid parameter was provided`