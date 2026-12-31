#pragma once
#include "main.h"

BOOLEAN _app_matchprocesslist (
	_In_opt_ LPCWSTR list_text,
	_In_ LPCWSTR process_name
);

VOID _app_normalizeprocesslist (
	_In_opt_ LPCWSTR input,
	_Out_writes_ (output_len) LPWSTR output,
	_In_ ULONG output_len
);

BOOLEAN _app_exclusionactive (
	_Out_writes_opt_ (reason_len) LPWSTR reason,
	_In_ ULONG reason_len,
	_Out_opt_ PBOOLEAN is_fullscreen
);

BOOLEAN _app_exclusionsmessage (
	_In_ HWND hwnd,
	_In_ UINT msg,
	_In_ WPARAM wparam
);
