#ifndef SC_BENCHMARK_FILE_H
#define SC_BENCHMARK_FILE_H

#include "common.h"

#include <stdbool.h>
#include <stdio.h>

// UTF-8 path, exclusive creation, no inheritable handle.
FILE *
sc_benchmark_file_open(const char *filename);

// Returns true for an alias or if identity cannot be determined safely.
// Neither argument is owned by this function.
bool
sc_benchmark_file_conflicts(FILE *file, const char *filename);

#endif
