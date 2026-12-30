#pragma once

// Only the UI thread accesses the handle. The worker exclusively owns the
// context until a successful wait synchronizes its writes with the UI.
static DWORD _app_startworker (HANDLE *thread, LPTHREAD_START_ROUTINE callback, PVOID context)
{
	if (*thread)
		return ERROR_BUSY;
	*thread = CreateThread (NULL, 0, callback, context, 0, NULL);
	return *thread ? ERROR_SUCCESS : GetLastError ();
}

static BOOLEAN _app_reapworker (HANDLE *thread)
{
	if (!*thread || WaitForSingleObject (*thread, 0) != WAIT_OBJECT_0)
		return FALSE;
	CloseHandle (*thread);
	*thread = NULL;
	return TRUE;
}
