#pragma once
#include "main.h"

ULONG _app_getdangervalue (void);
ULONG _app_getwarningvalue (void);
HICON _app_iconcreate (ULONG percent);
VOID _app_iconinit (LONG dpi_value);
VOID _app_icondestroy (void);
