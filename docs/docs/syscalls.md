---
icon: fontawesome/solid/phone
---

## ABI
### AMD64

amd64 system calls are made through the `syscall` instruction

The system call number is passed via the `rax` register. Parameters are passed using `rdi`, `rsi`, `rdx`, `r10`, `r8`, `r9` (rcx can't be used as it is used by the HART for storing the return address). The returned value is passed by the kernel via `rax`.

Every system call is preserved, except for `rax`

## System calls
System calls returns UNIX error codes.

### 0. Exit
```c
[[noreturn]] void exit(int code);
```

Exit the calling process.

- `code`: The exit code

This system call doesn't return anything since the process is disposed.