#pragma once

typedef enum ngstatus {
    NGS_OK = 0,

    NGS_INVALID_PARAMETER   = 0x10000,
    NGS_FAILURE             = 0x10001,
    NGS_OUT_OF_MEMORY       = 0x10002,
    NGS_NOT_INITIALIZED     = 0x10003,
    NGS_NOT_ALLOCATED       = 0x10004,
    NGS_NO_USABLE_MEMORY    = 0x10005,
    NGS_MAPPING_FAILED      = 0x10006,
    NGS_EXPECTATION_FAILED  = 0x10007,
    NGS_NOT_FOUND           = 0x10008,
    NGS_ALREADY_EXISTS      = 0x10009,
    NGS_CORRUPT             = 0x1000A,
    NGS_UNSUPPORTED         = 0x1000B,
    NGS_NOT_READY           = 0x1000C,
    NGS_DEPENDENCIES_UNMET  = 0x1000D,
    NGS_UNKNOWN             = 0x1000E,
    NGS_ALREADY_LOADED      = 0x1000F,
    NGS_NOT_IMPLEMENTED     = 0x10010,
    NGS_ACCESS_DENIED       = 0x10011,

    NGS_EXEC_NOT_MATCHING    = 0x20000,
    NGS_EXEC_WRONG_ARCH      = 0x20001,
    NGS_EXEC_UNSUPPORTED_FMT = 0x20002,
    NGS_EXEC_INVALID_FMT     = 0x20003,
} ngstatus_t;

const char *ngstatus_string(ngstatus_t status);
