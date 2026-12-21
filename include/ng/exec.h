#pragma once

typedef enum {
    EXEC_UNKNOWN,
    EXEC_EXECUTABLE,
    EXEC_DYNAMIC_LIB,
    // Some libraries (such as glibc) can be either loaded or ran as a program.
    EXEC_EXECUTABLE_DYNAMIC_LIB,
    EXEC_KERNEL,
    EXEC_KERNEL_MODULE
} exec_ftype;

void exec_try_open();
