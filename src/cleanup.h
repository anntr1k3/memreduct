#pragma once
#include "main.h"

CLEANUP_RESULT _app_executecleanup (ULONG mask);

static inline DWORD _app_resultcode (CLEANUP_RESULT result)
{
	if (result.attempted == result.failed)
		return 2;
	return result.failed ? 1 : ERROR_SUCCESS;
}
