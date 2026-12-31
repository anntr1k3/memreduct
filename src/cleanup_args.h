#pragma once

typedef struct _CLEAN_OPTIONS
{
	BOOLEAN clean;
	BOOLEAN full;
	BOOLEAN silent;
	BOOLEAN status;
	BOOLEAN json;
} CLEAN_OPTIONS;

static DWORD _app_parseclean (INT count, LPWSTR *args, CLEAN_OPTIONS *options)
{
	BOOLEAN unknown = FALSE;
	for (INT i = 1; i < count; ++i)
	{
		LPCWSTR key = args[i];
		LPCWSTR value = NULL;
		if (*key != L'-' && *key != L'/')
		{
			unknown = TRUE;
			continue;
		}
		key += (key[0] == L'-' && key[1] == L'-') ? 2 : 1;
		if (!_wcsicmp (key, L"status"))
		{
			options->status = TRUE;
			continue;
		}
		if (!_wcsicmp (key, L"json"))
		{
			options->json = TRUE;
			continue;
		}
		if (!_wcsnicmp (key, L"status", 6) || !_wcsnicmp (key, L"json", 4))
			return ERROR_INVALID_PARAMETER;
		if (!_wcsicmp (key, L"silent"))
		{
			options->silent = TRUE;
			continue;
		}
		if (!_wcsicmp (key, L"portable") || !_wcsicmp (key, L"minimized"))
			continue;
		if (_wcsnicmp (key, L"clean", 5))
		{
			unknown = TRUE;
			continue;
		}
		if (options->clean)
			return ERROR_INVALID_PARAMETER;
		options->clean = TRUE;
		if (key[5] == L':' || key[5] == L'=')
			value = key + 6;
		else if (key[5])
			return ERROR_INVALID_PARAMETER;
		else if (i + 1 < count && args[i + 1][0] != L'-' && args[i + 1][0] != L'/')
			value = args[++i];

		if (!value)
			continue;
		if (!_wcsicmp (value, L"full"))
			options->full = TRUE;
		else if (!_wcsicmp (value, L"silent"))
			options->silent = TRUE;
		else if (!_wcsicmp (value, L"full:silent") || !_wcsicmp (value, L"silent:full"))
			options->full = options->silent = TRUE;
		else
			return ERROR_INVALID_PARAMETER;
	}
	if (options->json)
		options->status = TRUE;
	if (options->status && (options->clean || unknown || options->silent))
		return ERROR_INVALID_PARAMETER;
	return options->clean && unknown ? ERROR_INVALID_PARAMETER : ERROR_SUCCESS;
}
