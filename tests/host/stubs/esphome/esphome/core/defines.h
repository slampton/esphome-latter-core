#pragma once
#ifdef _MSC_VER
#ifndef __attribute__
#define __attribute__(x)
#endif
#endif
#ifndef USE_TIME_TIMEZONE
#define USE_TIME_TIMEZONE 1
#endif
#ifndef LATTER_BOARD_ID
#define LATTER_BOARD_ID "verify_stub"
#endif
#ifndef CONFIG_FREERTOS_USE_TRACE_FACILITY
#define CONFIG_FREERTOS_USE_TRACE_FACILITY 1
#endif
#ifndef LATTER_DIAG_NVS_GUARD
#define LATTER_DIAG_NVS_GUARD 1
#endif
#ifndef LATTER_DIAG_TWDT_BREADCRUMB
#define LATTER_DIAG_TWDT_BREADCRUMB 1
#endif
#ifndef USE_API_HOMEASSISTANT_SERVICES
#define USE_API_HOMEASSISTANT_SERVICES 1
#endif
