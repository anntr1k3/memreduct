#pragma once
#include "memory_info.h"

ULONG _app_getlimitvalue (void);
ULONG _app_getintervalvalue (void);
ULONG _app_getcooldownvalue (void);
ULONG _app_getcommittedlimitvalue (void);
ULONG _app_getstandbylimitvalue (void);
VOID _app_resetautoreductinterval (void);
VOID _app_recordcleanup (CLEANUP_RESULT result);
BOOLEAN _app_needsstandby (void);
ULONG _app_schedule (const APP_MEMORY_SNAPSHOT *snapshot);
VOID _app_schedulefailed (void);
