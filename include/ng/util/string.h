#pragma once

#include <stdbool.h>
#include <stddef.h>

size_t strlen(const char *s);
int    strcmp(const char *s1, const char *s2);

// Does s hold a 0-terminated string within its first max bytes?
bool   strisvalid(const char *s, size_t max);

// Splits s on any character of delim. Pass s on the first call, then nullptr; save holds the position.
char *strtok_r(char *s, const char *delim, char **save);
