#pragma once
#include "memory_info.h"

#define TRIGGER_RAM       0x01
#define TRIGGER_AVAILABLE 0x02
#define TRIGGER_COMMIT    0x04
#define TRIGGER_STANDBY   0x08
#define TRIGGER_INTERVAL  0x10
#define AVAILABLE_MAX_MIB 1048576
#define RETRY_HOLD_COUNT 6UL

ULONG _app_availablelimit (void);
ULONG _app_effectivecooldown (void);
ULONG _app_getlimitvalue (void);
ULONG _app_getintervalvalue (void);
ULONG _app_getcooldownvalue (void);
ULONG _app_getcommittedlimitvalue (void);
ULONG _app_getstandbylimitvalue (void);
VOID _app_resetautoreductinterval (void);
VOID _app_recordcleanup (CLEANUP_RESULT result, ULONG triggers);
BOOLEAN _app_needsstandby (void);
BOOLEAN _app_ramheld (void);
BOOLEAN _app_autopause (_Out_writes_opt_ (length) LPWSTR reason, _In_ ULONG length);
ULONG _app_standbytrigger (void);
ULONG _app_autotriggers (ULONG64 total_bytes);
ULONG _app_intervalleft (void);
ULONG _app_schedule_ex (const APP_MEMORY_SNAPSHOT *snapshot, PULONG triggers, BOOLEAN paused, _In_opt_ LPCWSTR reason);
ULONG _app_schedule (const APP_MEMORY_SNAPSHOT *snapshot, PULONG triggers);
VOID _app_schedulefailed (void);
