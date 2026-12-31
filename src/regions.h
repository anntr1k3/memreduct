#pragma once
#include "main.h"

// Keep ReductMask2 as the read-only migration fallback for all three modes.
static inline LPCWSTR _app_regionkey (CLEANUP_SOURCE_ENUM source)
{
	switch (source)
	{
		case SOURCE_MANUAL: return L"ManualCleanupMask";
		case SOURCE_AUTO: return L"AutomaticCleanupMask";
		case SOURCE_HOTKEY: return L"HotkeyCleanupMask";
		default: return NULL;
	}
}

ULONG _app_regionmask (CLEANUP_SOURCE_ENUM source);
ULONG _app_autoregions (PBOOLEAN inherited);
VOID _app_saveregions (CLEANUP_SOURCE_ENUM source, ULONG mask);
CLEANUP_SOURCE_ENUM _app_regionsource (HWND hwnd);
VOID _app_initregions (HWND hwnd);
VOID _app_localizeregions (HWND hwnd);
VOID _app_refreshregions (HWND hwnd);
VOID _app_regionchanged (HWND hwnd, const NMLISTVIEW *change);
VOID _app_regioninfotip (HWND hwnd, LPNMLVGETINFOTIPW tip);
VOID _app_describeregions (ULONG mask, LPWSTR text, ULONG count);
