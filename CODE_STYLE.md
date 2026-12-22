# Code Writing Guidelines
As per the [Philosophy](docs/docs/philosophy.md), "The kernel should consist of code that is readable and auditable, and not a mess."

## General
- Code files should have 4-space indentation, and finish with a newline.
- Lines should not exceed 80 columns, nor end with spaces.
- Do not mix up foreign languages in the code. English must be used consistently.
- A function should do one thing. If it needs comments to separate its parts, split it.
- Only write what is needed today: no unused parameters, options or abstractions "for later".
- Profanity is tolerated, though walls of pointless insults aren't.

**Good**:
```c
void foo() {
    if (!ready) return;

    task_manager_t *task_manager;
    auto status = pmm_alloc_object(&task_manager, sizeof(task_manager_t));
    if (status != NGS_OK) return;

    bar();
}
```

**Bad**:
```c
void foo() {
   // /CheEck If THhsis Is ReadDd dydydy!!! ! ! 
  if (!ready)           
         return;

    // Do Crap.
    if (some_function_that_does_whatever_blabla(param1, param2, param3, param4, param5, param6, param7, param8, param9, param_whatever_ahhhh_programming_is_so_hard_crap_i_ahahhahaahahhhhhhhh))        return;   

        // / Exécuter bar() pour obtenir un Bar.
	auto s = bar();
    if (s != NGS_OK)
        // SCHEISSE!!!! !! ! ! !! ! ! ! СУКА БЛЯТЬ, ДОЛБОЁБ, ИДИ НАХУЙ!СУКА БЛЯТЬ, ДОЛБОЁБ, ИДИ НАХУЙ!СУКА БЛЯТЬ, ДОЛБОЁБ, ИДИ НАХУЙ!СУКА БЛЯТЬ, ДОЛБОЁБ, ИДИ НАХУЙ!СУКА БЛЯТЬ, ДОЛБОЁБ, ИДИ НАХУЙ!СУКА БЛЯТЬ, ДОЛБОЁБ, ИДИ НАХУЙ!
                 RückkehrAusDerFunktion;
}
```

### Comments
Lots of AI agents (and humans too but mainly AI agents) tend to try explaining everything to make the code more "readable" for beginners.

Comments should explain **why**, if necessary, and not what.

**Good**:
```c
// Some firmwares may give us a GOP that isn't ready
// until we reset the mode.
int reset_efi_gop_mode() {
    ...

    gop->SetMode(gop, mode);
}
```

**Bad**:
```c
int bar() {
    // Reset the mode
    reset_mode();

    // Loop on each framebuffer
    for (int i = 0; i < fb_count; i++) {
        // Get the framebuffer from the array
        auto fb = fbs[i];

        ...
    }
}
```

## Braces & blocks
- Opening braces should be on the same line as the statement that introduces the block (K&R style)
- Omit braces only when the whole statement fits on a single line
- Do not set variables inside conditions.
- For switch statements, the content must be indented.

**Good**:
```c
int main() {
    auto i = readint();

    switch (i) {
        case 1: break;
        case 2:
            printf("Hello\n");
            break;
        default:
            printf("Default\n");
    }

    task_manager_t *task_manager = malloc(sizeof(task_manager_t) * 4);
    if (task_manager == nullptr) return 1;

    free(task_manager);
    return 0;
}
```

**Bad**:
```c
void main()
{ // Do Like Microslop Corp.® Because I Like Bill Gates UwU

    int i = BbReadWord();

    switch (i) {
    case 1: break;
    case 2:
        printf("Hello\n");
        break;
    default:
        printf("Default\n");
    }

    if ((task_manager = BbVirtualMemoryAllocateWithSize(sizeof(task_manager_t) * 4)) == nullptr || i == 0) {
        return;
    }
}
```

## Identifiers
- `snake_case` should be used for identifiers (e.g. function / variable names, ...);
- For macros, constants and enum definitions, uppercase `SNAKE_CASE` should be used.
- Type definitions must end with the `_t` suffix.

**Good**:
```c
#define TIMER_BASE 0x20'000

const int TIMER_INFO_REGISTER     = 0;
const int TIMER_CONTROL1_REGISTER = 1;
const int TIMER_CONTROL2_REGISTER = 2;

enum timer_mode {
    TIMER_EVENT,
    TIMER_COUNTER
};
typedef enum timer_mode timer_mode_t;

struct timer_settings {
    int a;
    int b;
    int c;
};
typedef struct timer_settings timer_settings_t;

void timer_apply_settings(const timer_settings_t *settings) {
    void *registers = (void*)(TIMER_BASE + TIMER_CONTROL1_REGISTER);
    memcpy(registers, settings, sizeof(*settings));
}
```

**Bad**:
```c
#define TimerBase 0x20'000

const int timerInfoRegister     = 0;
const int TiMerCoNtrOl1ReGisTer = 1;
const int timer_ControlDue_REGISTER = 2;

enum timer_mode {
    TIMER_EVENT,
    TIMER_COUNTER
};
typedef enum timer_mode timer_mode_t;


struct timer_settings {
    int a;
    int b;
    int c;
};
typedef struct timer_settings timer_settings_t;

void foo() {
    return;
}

#define TIMER_APPLY_SETTINGS(sett) memcpy((void*)TIMER_BASE + TIMER_CONTROL1_REGISTER, sett, sizeof(timer_settings_t))
```

## Literals
- If the programming language supports it, split integer literals using:
  - 8-digit split for addresses
  - 4-digit split for other hexadecimal numbers
  - 3-digit split for decimal numbers
- Split multi-line string literals on multiple lines. These lines may exceed the column per line limit.

**Good**:
```c
volatile uint8_t *const ns16550_base = (uint8_t*)0x00000000'10000000;

const uint16_t days_until_christmas_2040 = 5'117;
const uint64_t pte_address_mask          = 0x000F'FFFF'FFFF'F000;

const char *shader =
    "#version 450\n"
    "\n"
    "layout(location = 0) in vec2 uv;\n"
    "layout(location = 0) out vec4 color;\n"
    "\n"
    "void main() {\n"
    "    float vignette = smoothstep(0.8, 0.2, distance(uv, vec2(0.5, 0.5)));\n"
    "    color = vec4(mix(vec3(0.1, 0.0, 0.3), vec3(1.0, 0.4, 0.7), uv.y) * vignette, 1.0);\n"
    "}\n";
```

**Also good**:
```c
// We should compile this with an old ahhhh compiler.
volatile uint8_t *const ns16550_base = (uint8_t*)0x0000000010000000;

const uint16_t days_until_christmas_2040 = 5117;
const uint64_t pte_address_mask          = 0x000FFFFFFFFFF000;

const char *shader =
    "#version 450\n"
    "\n"
    "layout(location = 0) in vec2 uv;\n"
    "layout(location = 0) out vec4 color;\n"
    "\n"
    "void main() {\n"
    "    float vignette = smoothstep(0.8, 0.2, distance(uv, vec2(0.5, 0.5)));\n"
    "    color = vec4(mix(vec3(0.1, 0.0, 0.3), vec3(1.0, 0.4, 0.7), uv.y) * vignette, 1.0);\n"
    "}\n";
```

**Bad**:
```c
// Compiled with a flagship, modern (or whatever term you want) Clang C compiler.
volatile uint8_t  *const ns16550_base = (uint8_t*)0x0000000010000000;
const uint16_t           days_until_christmas_2040 = 5117;
const uint64_t           pte_address_mask = 0x000FFFFFFFFFF000;

const char *shader =
    "#version 450\nlayout(location = 0) in vec2 uv;\nlayout(location = 0) out vec4 color;\nvoid main() {\n    float vignette = smoothstep(0.8, 0.2, distance(uv, vec2(0.5, 0.5)));\n    color = vec4(mix(vec3(0.1, 0.0, 0.3), vec3(1.0, 0.4, 0.7), uv.y) * vignette, 1.0);\n}\n";
```

## Alignment
- Align the names of consecutive variables/constants or structure fields. The `*` stays attached to the name.
- Align the `=` of consecutive constants and initialisers.
- An empty line ends the alignment, so unrelated declarations don't affect each other.

**Good**:
```c
uint8_t            something;
volatile uint64_t *something_else;

const int TIMER_INFO_REGISTER     = 0;
const int TIMER_CONTROL1_REGISTER = 1;
```

**Bad**:
```c
uint8_t something;
volatile uint64_t* something_else;

const int TIMER_INFO_REGISTER = 0;
const int TIMER_CONTROL1_REGISTER = 1;
```

## Breathing
Code should breathe for two reasons:
- Otherwise it will choke, then die.
- It's easier to read.

To make code breathe:
- Separate the steps of a function with an empty line.
- Keep a call and its error check together.
- Never use more than one empty line in a row, nor one right after `{` or right before `}`.

**Good**:
```c
ngstatus_t foo_create(foo_t **out_foo) {
    if (!out_foo) return NGS_INVALID_PARAMETER;

    void *physical;
    auto status = pmm_alloc_bytes(sizeof(foo_t), &physical);
    if (status != NGS_OK) return status;

    foo_t *foo = hhdmptr(physical);
    memset(foo, 0, sizeof(*foo));
    foo->refcount = 1;

    *out_foo = foo;
    return NGS_OK;
}
```

**Bad**:
```c
ngstatus_t foo_create(foo_t **out_foo) {

    if (!out_foo) return NGS_INVALID_PARAMETER;
    void *physical;
    auto status = pmm_alloc_bytes(sizeof(foo_t), &physical);

    if (status != NGS_OK) return status;
    foo_t *foo = hhdmptr(physical);
    memset(foo, 0, sizeof(*foo));
    foo->refcount = 1;
    *out_foo = foo;


    return NGS_OK;

}
```

## Programming language-specific
### C
Newgoat uses the C2Y standard.

- Prefer standard features to compiler-specific extensions. Use a new feature because it makes the code clearer, not because it is new.
- Use `nullptr` instead of `NULL`.
- Use `auto` when the type is obvious from the right-hand side. Not with functions returning `void *`: the variable would be a `void *` too.
- Use `defer` (from `<stddefer.h>`) to release resources, instead of repeating it in every error path.
- Use `countof(array)` (from `<stdcountof.h>`) instead of `sizeof(array) / sizeof(array[0])`.
- Use `[[attributes]]` instead of `__attribute__((attributes))`.
- Use the `0o` prefix for octal literals: `0o755`, not `0755`.
- Use `static_assert` to check the size of structures whose layout is imposed by hardware or a file format.
- Use `#embed` to embed files, instead of pasting their bytes in the code or doing ELF black magic.
- Do not use `void` for empty parameter lists: `foo()`, not `foo(void)`.
- Functions and variables that aren't used outside of their file must be `static`.
- Prefer functions to functional macros.
- Header files must start with `#pragma once`, instead of using an `#ifndef` guard.

**Good**:
```c
struct [[gnu::packed]] packet {
    uint8_t  type;
    uint32_t length;
};
typedef struct packet packet_t;
static_assert(sizeof(packet_t) == 5);

static const char *packet_names[] = { "data", "ack", "reset" };

static ngstatus_t packet_print_next() {
    void *physical;
    auto status = pmm_alloc_bytes(sizeof(packet_t), &physical);
    if (status != NGS_OK) return status;
    defer { pmm_free_bytes(physical, sizeof(packet_t)); }

    packet_t *packet = hhdmptr(physical);
    status = packet_receive(packet);
    if (status != NGS_OK) return status;

    if (packet->type >= countof(packet_names)) return NGS_UNSUPPORTED;

    klinfo("Received a packet: %s", packet_names[packet->type]);
    return NGS_OK;
}
```

**Bad**:
```c
struct packet {
    uint8_t  type;
    uint32_t length;
} __attribute__((packed)); // Trust me bro, it's 5 bytes.
typedef struct packet packet_t;

const char *packet_names[] = { "data", "ack", "reset" };

#define PACKET_COUNT (sizeof(packet_names) / sizeof(packet_names[0]))

ngstatus_t packet_print_next(void) {
    void *physical = NULL;
    ngstatus_t status = pmm_alloc_bytes(sizeof(packet_t), &physical);
    if (status != NGS_OK) return status;

    packet_t *packet = hhdmptr(physical);
    status = packet_receive(packet);
    if (status != NGS_OK) {
        pmm_free_bytes(physical, sizeof(packet_t));
        return status;
    }

    // Oops, we forgot to free the packet.
    if (packet->type >= PACKET_COUNT) return NGS_UNSUPPORTED;

    klinfo("Received a packet: %s", packet_names[packet->type]);
    pmm_free_bytes(physical, sizeof(packet_t));
    return NGS_OK;
}
```

#### File order
A C file should follow this order:
1. `#pragma once` (header files only)
2. Includes
3. Macros
4. Constants
5. Types (structures, enums, type definitions)
6. Variables
7. Functions
8. Functional macros

## Newgoat-specific
### Status codes
Functions that may fail return an `ngstatus_t` (from [ng/status.h](include/ng/status.h)).

- Return `NGS_OK` on success, and the most precise status on failure. `NGS_FAILURE` is for when nothing else fits.
- Results go through `out_` parameters, placed last. Only set them on success.
- If a function you called fails, return its status as is. Do not guess the reason: a failed allocation doesn't always mean that we're out of memory.
- Never ignore a status. If a failure doesn't matter, log it, or explain why in a comment.
- Use `ngstatus_string(status)` to log a status, never its number.
- Functions that can't fail shouldn't return a status.
- If no status fits, add one to `ng/status.h` and its description to `ngstatus_string`.

**Good**:
```c
ngstatus_t config_open(const char *path, vnode_t **out_config) {
    if (!path || !out_config) return NGS_INVALID_PARAMETER;

    vnode_t *config;
    auto status = vfs_open(vn_root, path, O_RDONLY, cred_kern, &config);
    if (status != NGS_OK) return status;

    *out_config = config;
    return NGS_OK;
}

void config_init() {
    vnode_t *config;
    auto status = config_open("/etc/newgoat.conf", &config);
    if (status != NGS_OK) {
        klwarn("Couldn't open the config: %s", ngstatus_string(status));
        return;
    }

    config_parse(config);
    vnode_put(config);
}
```

**Bad**:
```c
// Returns 0 if it fails, 1 if it works, and -1 on Tuesdays.
int config_open(const char *path, vnode_t **out_config) {
    if (vfs_open(vn_root, path, O_RDONLY, cred_kern, out_config) != NGS_OK) {
        klerrr("Out of memory!"); // The file doesn't exist.
        return 0;
    }

    return 1;
}

void config_init() {
    vnode_t *config;
    config_open("/etc/newgoat.conf", &config); // What could go wrong?

    config_parse(config);
    vnode_put(config);
}
```

## Exceptions
Code from external projects (e.g. the printf implementation) isn't affected by those guidelines.