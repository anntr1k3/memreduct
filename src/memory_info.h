#pragma once
#include "main.h"

typedef struct _APP_MEMORY_SNAPSHOT
{
	R_MEMORY_INFO memory;
	ULONG committed;
	ULONG64 committed_bytes, commit_limit_bytes;
	BOOLEAN pagefile_valid;
	ULONG standby_low;
	ULONG standby_all;
	ULONG64 standby_bytes, priority0_bytes;
} APP_MEMORY_SNAPSHOT;

BOOLEAN _app_physical (PR_MEMORY_OBJECT physical);
BOOLEAN _app_snapshot (APP_MEMORY_SNAPSHOT *snapshot, BOOLEAN query_standby);
