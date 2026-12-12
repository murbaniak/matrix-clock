#pragma once

#include "DiagnosticsConfig.h"

#if defined(MATRIX_CLOCK_ENABLE_HTTP) && MATRIX_CLOCK_ENABLE_HTTP == 1
#define MATRIX_CLOCK_HTTP 1
#else
#define MATRIX_CLOCK_HTTP 0
#endif
