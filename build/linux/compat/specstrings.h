// Non-Microsoft compatibility header for BackendMathLibrary (Linux / GCC).
// The api sources include <specstrings.h> for the MSVC SAL annotations; the
// project already ships sal_cross_platform.h, which defines exactly the macros
// used here, so this header just forwards to it.
#pragma once

#include "sal_cross_platform.h"
