#pragma once
#include <stdbool.h>
#define STORAGE_ROOT "/sd"
// Look for the card again. NULL: it is there; otherwise what is wrong. fresh: newly put in
const char *storage_ready(bool *fresh);
