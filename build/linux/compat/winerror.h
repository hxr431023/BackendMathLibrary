// Non-Microsoft compatibility header for BackendMathLibrary (Linux / GCC).
// The engine's pch.h includes <winerror.h>; on non-MSVC builds the project's own
// winerror_cross_platform.h already provides the handful of HRESULT codes used.
#pragma once

#include "winerror_cross_platform.h"
