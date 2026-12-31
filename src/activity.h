#pragma once
#include "main.h"

#define HISTORY_LIMIT 50
VOID _app_activityadd (const APP_CLEANUP_CONTEXT *context);
BOOLEAN _app_activitymessage (HWND hwnd, UINT msg, WPARAM wparam);
