#include "exclusions.h"

#include <tlhelp32.h>

#define EXCLUSION_PICK_LIMIT 60
#define EXCLUSION_TEXT_LIMIT 2048

static HWND exclusions_page;

static BOOLEAN _app_isseparator (WCHAR ch)
{
	return ch == L';' || ch == L',' || ch == L'\r' || ch == L'\n';
}

static BOOLEAN _app_isspace (WCHAR ch)
{
	return ch == L' ' || ch == L'\t';
}

static BOOLEAN _app_tokenmatches (
	_In_reads_ (token_len) LPCWSTR token,
	_In_ ULONG token_len,
	_In_ LPCWSTR process_name
)
{
	ULONG name_len;

	if (!token_len || !process_name || !process_name[0])
		return FALSE;

	name_len = (ULONG)wcslen (process_name);

	if (token_len == name_len && _wcsnicmp (token, process_name, token_len) == 0)
		return TRUE;

	// Allow omitting ".exe" suffix in exclusion list (e.g. "cs2" matches "cs2.exe").
	if (name_len == token_len + 4 &&
		_wcsnicmp (token, process_name, token_len) == 0 &&
		_wcsicmp (process_name + token_len, L".exe") == 0)
	{
		return TRUE;
	}

	return FALSE;
}

BOOLEAN _app_matchprocesslist (
	_In_opt_ LPCWSTR list_text,
	_In_ LPCWSTR process_name
)
{
	LPCWSTR cursor;

	if (!list_text || !list_text[0] || !process_name || !process_name[0])
		return FALSE;

	cursor = list_text;

	while (*cursor)
	{
		LPCWSTR start;
		LPCWSTR end;

		while (*cursor && (_app_isseparator (*cursor) || _app_isspace (*cursor)))
			++cursor;

		if (!*cursor)
			break;

		start = cursor;

		while (*cursor && !_app_isseparator (*cursor))
			++cursor;

		end = cursor;

		while (end > start && _app_isspace (*(end - 1)))
			--end;

		if (end > start && _app_tokenmatches (start, (ULONG)(end - start), process_name))
			return TRUE;
	}

	return FALSE;
}

VOID _app_normalizeprocesslist (
	_In_opt_ LPCWSTR input,
	_Out_writes_ (output_len) LPWSTR output,
	_In_ ULONG output_len
)
{
	LPCWSTR cursor;

	if (!output || !output_len)
		return;

	output[0] = UNICODE_NULL;

	if (!input || !input[0])
		return;

	cursor = input;

	while (*cursor)
	{
		WCHAR token[MAX_PATH];
		LPCWSTR start;
		LPCWSTR end;
		ULONG len;

		while (*cursor && (_app_isseparator (*cursor) || _app_isspace (*cursor)))
			++cursor;

		if (!*cursor)
			break;

		start = cursor;

		while (*cursor && !_app_isseparator (*cursor))
			++cursor;

		end = cursor;

		while (end > start && _app_isspace (*(end - 1)))
			--end;

		len = (ULONG)(end - start);

		if (!len || len >= RTL_NUMBER_OF (token))
			continue;

		RtlCopyMemory (token, start, len * sizeof (WCHAR));
		token[len] = UNICODE_NULL;

		if (_app_matchprocesslist (output, token))
			continue;

		_r_str_appendformat (output, output_len, L"%s%s", output[0] ? L";" : L"", token);
	}
}

static BOOLEAN _app_isfullscreenactive (void)
{
	QUERY_USER_NOTIFICATION_STATE state = QUNS_ACCEPTS_NOTIFICATIONS;

	if (FAILED (SHQueryUserNotificationState (&state)))
		return FALSE;

	return state == QUNS_BUSY ||
		state == QUNS_RUNNING_D3D_FULL_SCREEN ||
		state == QUNS_PRESENTATION_MODE;
}

BOOLEAN _app_exclusionactive (
	_Out_writes_opt_ (reason_len) LPWSTR reason,
	_In_ ULONG reason_len,
	_Out_opt_ PBOOLEAN is_fullscreen
)
{
	PR_STRING list;

	if (reason && reason_len)
		reason[0] = UNICODE_NULL;

	if (is_fullscreen)
		*is_fullscreen = FALSE;

	if (_r_config_getboolean (L"PauseInFullscreen", FALSE, NULL) && _app_isfullscreenactive ())
	{
		if (is_fullscreen)
			*is_fullscreen = TRUE;

		if (reason && reason_len)
			_r_str_copy (reason, reason_len, _r_locale_getstring (IDS_PAUSE_FULLSCREEN));

		return TRUE;
	}

	list = _r_config_getstring (L"ExcludedProcesses", NULL);

	if (!list)
		return FALSE;

	if (list->sr.length > 0)
	{
		HANDLE snapshot = CreateToolhelp32Snapshot (TH32CS_SNAPPROCESS, 0);

		if (snapshot != INVALID_HANDLE_VALUE)
		{
			PROCESSENTRY32W entry = {0};
			entry.dwSize = sizeof (entry);

			if (Process32FirstW (snapshot, &entry))
			{
				do
				{
					if (_app_matchprocesslist (list->buffer, entry.szExeFile))
					{
						if (reason && reason_len)
							_r_str_copy (reason, reason_len, entry.szExeFile);

						CloseHandle (snapshot);
						_r_obj_dereference (list);
						return TRUE;
					}
				}
				while (Process32NextW (snapshot, &entry));
			}

			CloseHandle (snapshot);
		}
	}

	_r_obj_dereference (list);
	return FALSE;
}

static VOID _app_loadexcludededit (HWND hwnd)
{
	WCHAR text[EXCLUSION_TEXT_LIMIT] = {0};
	PR_STRING list = _r_config_getstring (L"ExcludedProcesses", NULL);

	if (list)
	{
		LPCWSTR cursor = list->buffer;

		while (cursor && *cursor)
		{
			LPCWSTR start;
			LPCWSTR end;
			WCHAR token[MAX_PATH];
			ULONG len;

			while (*cursor && (_app_isseparator (*cursor) || _app_isspace (*cursor)))
				++cursor;

			if (!*cursor)
				break;

			start = cursor;

			while (*cursor && !_app_isseparator (*cursor))
				++cursor;

			end = cursor;

			while (end > start && _app_isspace (*(end - 1)))
				--end;

			len = (ULONG)(end - start);

			if (len > 0 && len < RTL_NUMBER_OF (token))
			{
				RtlCopyMemory (token, start, len * sizeof (WCHAR));
				token[len] = UNICODE_NULL;
				_r_str_appendformat (text, RTL_NUMBER_OF (text), L"%s%s", text[0] ? L"\r\n" : L"", token);
			}
		}

		_r_obj_dereference (list);
	}

	SetDlgItemTextW (hwnd, IDC_EXCLUDED_LIST, text);
}

static VOID _app_saveexcludededit (HWND hwnd)
{
	WCHAR raw[EXCLUSION_TEXT_LIMIT] = {0};
	WCHAR normalized[EXCLUSION_TEXT_LIMIT] = {0};

	GetDlgItemTextW (hwnd, IDC_EXCLUDED_LIST, raw, RTL_NUMBER_OF (raw));
	_app_normalizeprocesslist (raw, normalized, RTL_NUMBER_OF (normalized));
	_r_config_setstring (L"ExcludedProcesses", normalized[0] ? normalized : NULL);
}

static INT WINAPIV _app_compareprocessnames (
	_In_opt_ PVOID context,
	_In_ LPCVOID left,
	_In_ LPCVOID right
)
{
	UNREFERENCED_PARAMETER (context);

	return _wcsicmp ((LPCWSTR)left, (LPCWSTR)right);
}

static VOID _app_pickrunningprocess (HWND hwnd)
{
	WCHAR names[EXCLUSION_PICK_LIMIT][MAX_PATH];
	ULONG count = 0;
	HANDLE snapshot;
	HMENU hmenu;
	INT selected;

	snapshot = CreateToolhelp32Snapshot (TH32CS_SNAPPROCESS, 0);

	if (snapshot == INVALID_HANDLE_VALUE)
		return;

	{
		PROCESSENTRY32W entry = {0};
		entry.dwSize = sizeof (entry);

		if (Process32FirstW (snapshot, &entry))
		{
			do
			{
				BOOLEAN exists = FALSE;

				if (!entry.szExeFile[0] ||
					_wcsicmp (entry.szExeFile, L"[System Process]") == 0 ||
					_wcsicmp (entry.szExeFile, L"System") == 0 ||
					_wcsicmp (entry.szExeFile, L"Registry") == 0 ||
					_wcsicmp (entry.szExeFile, L"memreduct.exe") == 0)
				{
					continue;
				}

				for (ULONG i = 0; i < count; ++i)
				{
					if (_wcsicmp (names[i], entry.szExeFile) == 0)
					{
						exists = TRUE;
						break;
					}
				}

				if (!exists && count < EXCLUSION_PICK_LIMIT)
				{
					_r_str_copy (names[count], MAX_PATH, entry.szExeFile);
					++count;
				}
			}
			while (Process32NextW (snapshot, &entry));
		}
	}

	CloseHandle (snapshot);

	if (!count)
		return;

	qsort_s (names, count, sizeof (names[0]), &_app_compareprocessnames, NULL);

	hmenu = CreatePopupMenu ();

	if (!hmenu)
		return;

	for (ULONG i = 0; i < count; ++i)
		_r_menu_additem (hmenu, (UINT)(i + 1), names[i]);

	selected = _r_menu_popup (hmenu, hwnd, NULL, FALSE);
	DestroyMenu (hmenu);

	if (selected > 0 && (ULONG)selected <= count)
	{
		WCHAR raw[EXCLUSION_TEXT_LIMIT] = {0};
		WCHAR normalized[EXCLUSION_TEXT_LIMIT] = {0};

		GetDlgItemTextW (hwnd, IDC_EXCLUDED_LIST, raw, RTL_NUMBER_OF (raw));
		_app_normalizeprocesslist (raw, normalized, RTL_NUMBER_OF (normalized));

		if (!_app_matchprocesslist (normalized, names[selected - 1]))
		{
			_r_str_appendformat (normalized, RTL_NUMBER_OF (normalized), L"%s%s", normalized[0] ? L";" : L"", names[selected - 1]);
			_r_config_setstring (L"ExcludedProcesses", normalized);
			_app_loadexcludededit (hwnd);
		}
	}
}

static VOID _app_exclusionslocalize (void)
{
	_r_ctrl_setstring (exclusions_page, IDC_PAUSE_FULLSCREEN, _r_locale_getstring (IDS_PAUSE_FULLSCREEN_CHK));
	_r_ctrl_setstring (exclusions_page, IDC_EXCLUDED_HINT, _r_locale_getstring (IDS_EXCLUDED_HINT));
	_r_ctrl_setstring (exclusions_page, IDC_EXCLUDED_PICK, _r_locale_getstring (IDS_EXCLUDED_PICK));
	_r_ctrl_setstring (exclusions_page, IDC_EXCLUDED_NOTE, _r_locale_getstring (IDS_EXCLUDED_NOTE));
}

BOOLEAN _app_exclusionsmessage (
	_In_ HWND hwnd,
	_In_ UINT msg,
	_In_ WPARAM wparam
)
{
	if (msg == RM_INITIALIZE && wparam == IDD_SETTINGS_EXCLUSIONS)
	{
		BOOLEAN admin = _r_sys_iselevated ();

		exclusions_page = hwnd;
		_r_button_setcheck (exclusions_page, IDC_PAUSE_FULLSCREEN, _r_config_getboolean (L"PauseInFullscreen", FALSE, NULL));
		SendDlgItemMessageW (exclusions_page, IDC_EXCLUDED_LIST, EM_SETLIMITTEXT, EXCLUSION_TEXT_LIMIT - 1, 0);
		_app_loadexcludededit (exclusions_page);

		_r_ctrl_enable (exclusions_page, IDC_PAUSE_FULLSCREEN, admin);
		_r_ctrl_enable (exclusions_page, IDC_EXCLUDED_LIST, admin);
		_r_ctrl_enable (exclusions_page, IDC_EXCLUDED_PICK, admin);

		return TRUE;
	}

	if (hwnd != exclusions_page)
		return FALSE;

	if (msg == WM_DESTROY)
	{
		if (_r_sys_iselevated ())
			_app_saveexcludededit (exclusions_page);

		exclusions_page = NULL;
	}
	else if (msg == RM_LOCALIZE)
	{
		_app_exclusionslocalize ();
	}
	else if (msg == WM_COMMAND)
	{
		INT id = LOWORD (wparam);
		INT code = HIWORD (wparam);

		if (id == IDC_PAUSE_FULLSCREEN && code == BN_CLICKED)
		{
			_r_config_setboolean (L"PauseInFullscreen", _r_button_ischecked (exclusions_page, id), NULL);
		}
		else if (id == IDC_EXCLUDED_LIST && code == EN_KILLFOCUS)
		{
			_app_saveexcludededit (exclusions_page);
		}
		else if (id == IDC_EXCLUDED_PICK && code == BN_CLICKED)
		{
			_app_pickrunningprocess (exclusions_page);
		}
	}

	return TRUE;
}
