#pragma once
#include "main.h"

#define HISTORY_LIMIT 50
typedef struct _SESSION_STATS
{
	ULONG64 count, measured, released, last_tick;
	CLEANUP_RESULT last;
	CLEANUP_SOURCE_ENUM source;
	ULONG triggers;
} SESSION_STATS;

const SESSION_STATS *_app_session (void);
VOID _app_reasontext (CLEANUP_SOURCE_ENUM source, ULONG triggers, LPWSTR text, ULONG length);
VOID _app_activityadd (const APP_CLEANUP_CONTEXT *context);
BOOLEAN _app_activitymessage (HWND hwnd, UINT msg, WPARAM wparam);
