#include "status.h"
#include <stdio.h>

static LPCSTR _app_metric (CHAR buffer[16], ULONG percent, BOOLEAN json)
{
	if (percent == MAXULONG)
		return json ? "null" : "n/a";
	sprintf_s (buffer, 16, "%lu", percent);
	return buffer;
}

DWORD _app_printstatus (BOOLEAN json)
{
	APP_MEMORY_SNAPSHOT snapshot;
	CHAR text[512], commit[16], standby[16], low[16], used[32], limit[32];
	HANDLE output = GetStdHandle (STD_OUTPUT_HANDLE);
	DWORD written;

	if (!_app_snapshot (&snapshot, TRUE))
		return ERROR_GEN_FAILURE;

	const R_MEMORY_OBJECT *ram = &snapshot.memory.physical_memory;
	sprintf_s (used, sizeof (used), "%llu", snapshot.committed_bytes);
	sprintf_s (limit, sizeof (limit), "%llu", snapshot.commit_limit_bytes);
	LPCSTR missing = json ? "null" : "n/a";
	INT length = sprintf_s (text, sizeof (text), json ?
		"{\"total_bytes\":%llu,\"available_bytes\":%llu,\"used_bytes\":%llu,"
		"\"ram_percent\":%lu,\"committed_percent\":%s,\"standby_percent\":%s,"
		"\"standby_priority0_percent\":%s,\"committed_bytes\":%s,\"commit_limit_bytes\":%s}\r\n" :
		"Physical RAM (bytes): total %llu, available %llu, used %llu\r\n"
		"Usage (%%): RAM %lu, committed %s, standby %s, standby priority 0 %s\r\n"
		"Commit (bytes): used %s, limit %s\r\n",
		ram->total_bytes, ram->free_bytes, ram->used_bytes, ram->percent,
		_app_metric (commit, snapshot.committed, json),
		_app_metric (standby, snapshot.standby_all, json),
		_app_metric (low, snapshot.standby_low, json),
		snapshot.commit_limit_bytes ? used : missing, snapshot.commit_limit_bytes ? limit : missing);
	if (length <= 0)
		return ERROR_INVALID_DATA;

	// Windows GUI applications inherit redirected handles but may need to
	// attach to the calling console when launched without redirection.
	if (!output || output == INVALID_HANDLE_VALUE || GetFileType (output) == FILE_TYPE_UNKNOWN)
	{
		if (!AttachConsole (ATTACH_PARENT_PROCESS))
			return ERROR_INVALID_HANDLE;
		output = GetStdHandle (STD_OUTPUT_HANDLE);
	}
	if (!WriteFile (output, text, (DWORD)length, &written, NULL))
		return GetLastError ();
	return written == (DWORD)length ? ERROR_SUCCESS : ERROR_WRITE_FAULT;
}
