# Code style
## General
Keep the code concise & readable.

### C standard
Newgoat uses the C2Y standard (the future C29)

Use the latest C standard features whenever possible, and prefer them over compiler-specific extensions.

C2Y & C23 provides these features (that are often neglegated by AI agents):
- defer blocks
- ... in cases (example: `case 1 ... 9`)
- `_Countof` operator to get the number of elements of a static array (example: `sizeof(thing) / sizeof(thing[0])` becomes `_Countof(thing)`)
- auto (example: `auto result = pmm_alloc(...)`)
- `nullptr` instead of `NULL`
- Number splitting with ' (example: `0xFFFF'FFFF'8000'8A28`)
- `[[]]` for attributes (example: `__attribute__(packed, used, format(printf, 1, 2))` becomes `[[gnu:packed,gnu:used,gnu:format(printf, 1, 2)]]`)
- `#embed` to embed files in arrays
  Example:
  ```c
  uint8_t myPng[] = {
  #embed "myPng.png"
  }
  ```

## Blocks & braces
- Opening braces should be on the same line as the statement that introduces the block.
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

## Naming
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

## Order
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

## Functions
When declaring a function without parameters, please don't use `void` in the parameter list.

Example: 
- Don't: `void foo(void)`
- Do: `void foo()`

## Exceptions
- In C header files, `#pragma once` should be preferred over the classic `#ifdef ..`, `#define ..` & `#endif` sequence.
- Pointer arithmetic can be used.