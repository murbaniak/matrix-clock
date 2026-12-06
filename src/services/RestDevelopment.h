#pragma once

#include "DiagnosticsConfig.h"

#if defined(WOKWI_SIMULATION) && defined(MATRIX_CLOCK_WOKWI_HTTP_DEV) && MATRIX_CLOCK_WOKWI_HTTP_DEV == 1 && DIAGNOSTICS_LEVEL == 0
#define MATRIX_CLOCK_READ_ONLY_HTTP 1
#else
#define MATRIX_CLOCK_READ_ONLY_HTTP 0
#endif
