// Where the game's core spends its time: a timer notes the program counter, tools/profile.py makes sense of it
#pragma once
#include <stddef.h>
#include <stdint.h>

const uint32_t *profile_take(size_t *bytes);    // two seconds of it; NULL: something is missing
