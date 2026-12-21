#pragma once

#include <stdbool.h>
#include <stddef.h>

size_t strlen(const char *s);
int    strcmp(const char *s1, const char *s2);

bool   strisvalid(const char *s, size_t max);

char *strtok_r(char *s, const char *delim, char **save);

char *strdup(const char *s);
