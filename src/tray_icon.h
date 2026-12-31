#pragma once
#include "main.h"
#include "memory_info.h"

ULONG _app_getdangervalue (void);
ULONG _app_getwarningvalue (void);
ULONG _app_traymetric (void);
ULONG _app_trayvalue (const APP_MEMORY_SNAPSHOT *snapshot);
HICON _app_iconcreate_ex (ULONG percent, BOOLEAN is_cleaning);
HICON _app_iconcreate (ULONG percent);
BOOLEAN _app_trayadd (HWND hwnd, HICON hicon, _In_opt_ LPCWSTR tooltip);
VOID _app_iconinit (LONG dpi_value);
VOID _app_icondestroy (void);
