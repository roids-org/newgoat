#pragma once

typedef enum ngstatus {
    NGS_OK = 0,

    NGS_INVALID_PARAMETER   = 0x1'0000,
    NGS_FAILURE             = 0x1'0001,
    NGS_OUT_OF_MEMORY       = 0x1'0002,
    NGS_NOT_INITIALIZED     = 0x1'0003,
    NGS_NOT_ALLOCATED       = 0x1'0004,
    NGS_NO_USABLE_MEMORY    = 0x1'0005,
    NGS_MAPPING_FAILED      = 0x1'0006,
    NGS_EXPECTATION_FAILED  = 0x1'0007,
    NGS_NOT_FOUND           = 0x1'0008,
    NGS_ALREADY_EXISTS      = 0x1'0009,
    NGS_CORRUPT             = 0x1'000A,
    NGS_UNSUPPORTED         = 0x1'000B,
    NGS_NOT_READY           = 0x1'000C,
    NGS_DEPENDENCIES_UNMET  = 0x1'000D,
    NGS_UNKNOWN             = 0x1'000E,
    NGS_ALREADY_LOADED      = 0x1'000F,
    NGS_NOT_IMPLEMENTED     = 0x1'0010,
    NGS_ACCESS_DENIED       = 0x1'0011,
    NGS_BUSY                = 0x1'0012,
    NGS_TOO_MANY_LINKS      = 0x1'0013,

    NGS_EXEC_NOT_MATCHING    = 0x2'0000,
    NGS_EXEC_WRONG_ARCH      = 0x2'0001,
    NGS_EXEC_UNSUPPORTED_FMT = 0x2'0002,
    NGS_EXEC_INVALID_FMT     = 0x2'0003,
} ngstatus_t;

const char *ngstatus_string(ngstatus_t status);
