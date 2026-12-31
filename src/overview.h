#pragma once
#include "memory_info.h"

VOID _app_overviewbuild (HWND hwnd, UINT command);
VOID _app_overviewsize (HWND hwnd);
BOOLEAN _app_showstandby (void);
VOID _app_overviewupdate (HWND hwnd, const APP_MEMORY_SNAPSHOT *snapshot);
