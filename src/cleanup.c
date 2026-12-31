// Mem Reduct
// Copyright (c) 2011-2027 Henry++

#include "main.h"

#include "cleanup.h"
#include "memory_info.h"

static NTSTATUS _app_flushvolumecache ()
{
	PMOUNTMGR_MOUNT_POINTS object_mountpoints;
	PMOUNTMGR_MOUNT_POINT mountpoint;
	OBJECT_ATTRIBUTES oa = {0};
	IO_STATUS_BLOCK isb;
	UNICODE_STRING us;
	HANDLE hdevice, hvolume;
	NTSTATUS status;
	ULONG volumes = 0;

	RtlInitUnicodeString (&us, MOUNTMGR_DEVICE_NAME);

	InitializeObjectAttributes (&oa, &us, OBJ_CASE_INSENSITIVE, NULL, NULL);

	status = NtCreateFile (
		&hdevice,
		FILE_READ_ATTRIBUTES | SYNCHRONIZE,
		&oa,
		&isb,
		NULL,
		FILE_ATTRIBUTE_NORMAL,
		FILE_SHARE_READ | FILE_SHARE_WRITE,
		FILE_OPEN,
		FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT,
		NULL,
		0
	);

	if (!NT_SUCCESS (status))
	{
		_r_log (LOG_LEVEL_ERROR, NULL, L"NtCreateFile", L"MountPointManager", status);
		return status;
	}

	status = _r_fs_getvolumemountpoints (&object_mountpoints, hdevice);

	if (!NT_SUCCESS (status))
	{
		_r_log (LOG_LEVEL_ERROR, NULL, L"_r_fs_getvolumemountpoints", NULL, status);
		goto CleanupExit;
	}

	for (ULONG i = 0; i < object_mountpoints->NumberOfMountPoints; i++)
	{
		NTSTATUS vol_status;

		mountpoint = &object_mountpoints->MountPoints[i];

		us.Length = mountpoint->SymbolicLinkNameLength;
		us.MaximumLength = mountpoint->SymbolicLinkNameLength;
		us.Buffer = PTR_ADD_OFFSET (object_mountpoints, mountpoint->SymbolicLinkNameOffset);

		if (MOUNTMGR_IS_VOLUME_NAME (&us)) // \\??\\Volume{1111-2222}
		{
			volumes++;
			InitializeObjectAttributes (&oa, &us, OBJ_CASE_INSENSITIVE, NULL, NULL);

			vol_status = NtCreateFile (
				&hvolume,
				FILE_WRITE_DATA | SYNCHRONIZE,
				&oa,
				&isb,
				NULL,
				FILE_ATTRIBUTE_NORMAL,
				FILE_SHARE_READ | FILE_SHARE_WRITE,
				FILE_OPEN,
				FILE_NON_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT,
				NULL,
				0
			);

			if (NT_SUCCESS (vol_status))
			{
				vol_status = _r_fs_flushfile (hvolume);

				NtClose (hvolume);
			}

			if (!NT_SUCCESS (vol_status))
				status = vol_status;
		}
	}

	_r_mem_free (object_mountpoints);
	if (!volumes)
		status = STATUS_NOT_FOUND;

CleanupExit:

	NtClose (hdevice);

	return status;
}

CLEANUP_RESULT _app_executecleanup (
	_In_ ULONG mask
)
{
	MEMORY_COMBINE_INFORMATION_EX combine_info_ex = {0};
	SYSTEM_FILECACHE_INFORMATION sfci = {0};
	SYSTEM_MEMORY_LIST_COMMAND command;
	R_MEMORY_OBJECT before, after;
	BOOLEAN measured;
	NTSTATUS status;
	CLEANUP_RESULT result = {0};
	LARGE_INTEGER frequency, start, end;

	result.attempted = mask;
	if (_r_sys_isosversionlower (WINDOWS_8_1))
		result.attempted &= ~REDUCT_REGISTRYCACHE;
	if (_r_sys_isosversionlower (WINDOWS_10))
		result.attempted &= ~REDUCT_COMBINEMEMORYLISTS;

	// difference (before)
	measured = _app_physical (&before);
	QueryPerformanceFrequency (&frequency);
	QueryPerformanceCounter (&start);

	// Working set (vista+)
	if ((mask & REDUCT_WORKINGSET) == REDUCT_WORKINGSET)
	{
		command = MemoryEmptyWorkingSets;

		status = NtSetSystemInformation (SystemMemoryListInformation, &command, sizeof (SYSTEM_MEMORY_LIST_COMMAND));

		if (!NT_SUCCESS (status))
		{
			result.failed |= REDUCT_WORKINGSET;
			_r_log (LOG_LEVEL_ERROR, NULL, L"NtSetSystemInformation", L"MemoryEmptyWorkingSets", status);
		}
	}

	// System file cache
	if ((mask & REDUCT_SYSTEMFILECACHE) == REDUCT_SYSTEMFILECACHE)
	{
		sfci.MinimumWorkingSet = MAXSIZE_T;
		sfci.MaximumWorkingSet = MAXSIZE_T;

		status = NtSetSystemInformation (SystemFileCacheInformationEx, &sfci, sizeof (SYSTEM_FILECACHE_INFORMATION));

		if (!NT_SUCCESS (status))
		{
			result.failed |= REDUCT_SYSTEMFILECACHE;
			_r_log (LOG_LEVEL_ERROR, NULL, L"NtSetSystemInformation", L"SystemFileCacheInformation", status);
		}
	}

	// Flush volume cache
	if ((mask & REDUCT_MODIFIEDFILECACHE) == REDUCT_MODIFIEDFILECACHE)
	{
		status = _app_flushvolumecache ();
		if (!NT_SUCCESS (status))
		{
			result.failed |= REDUCT_MODIFIEDFILECACHE;
			_r_log (LOG_LEVEL_ERROR, NULL, L"FlushVolumeCache", NULL, status);
		}
	}

	// Modified page list (vista+)
	if ((mask & REDUCT_MODIFIEDLIST) == REDUCT_MODIFIEDLIST)
	{
		command = MemoryFlushModifiedList;

		status = NtSetSystemInformation (SystemMemoryListInformation, &command, sizeof (SYSTEM_MEMORY_LIST_COMMAND));

		if (!NT_SUCCESS (status))
		{
			result.failed |= REDUCT_MODIFIEDLIST;
			_r_log (LOG_LEVEL_ERROR, NULL, L"NtSetSystemInformation", L"MemoryFlushModifiedList", status);
		}
	}

	// Standby list (vista+)
	if ((mask & REDUCT_STANDBYLIST) == REDUCT_STANDBYLIST)
	{
		command = MemoryPurgeStandbyList;

		status = NtSetSystemInformation (SystemMemoryListInformation, &command, sizeof (SYSTEM_MEMORY_LIST_COMMAND));

		if (!NT_SUCCESS (status))
		{
			result.failed |= REDUCT_STANDBYLIST;
			_r_log (LOG_LEVEL_ERROR, NULL, L"NtSetSystemInformation", L"MemoryPurgeStandbyList", status);
		}
	}

	// Standby priority-0 list (vista+)
	if ((mask & REDUCT_STANDBYPRIORITY0LIST) == REDUCT_STANDBYPRIORITY0LIST)
	{
		command = MemoryPurgeLowPriorityStandbyList;

		status = NtSetSystemInformation (SystemMemoryListInformation, &command, sizeof (SYSTEM_MEMORY_LIST_COMMAND));

		if (!NT_SUCCESS (status))
		{
			result.failed |= REDUCT_STANDBYPRIORITY0LIST;
			_r_log (LOG_LEVEL_ERROR, NULL, L"NtSetSystemInformation", L"MemoryPurgeLowPriorityStandbyList", status);
		}
	}

	// Flush registry cache (win8.1+)
	if (_r_sys_isosversiongreaterorequal (WINDOWS_8_1) && (mask & REDUCT_REGISTRYCACHE) == REDUCT_REGISTRYCACHE)
	{
		status = NtSetSystemInformation (SystemRegistryReconciliationInformation, NULL, 0);

		if (!NT_SUCCESS (status))
		{
			result.failed |= REDUCT_REGISTRYCACHE;
			_r_log (LOG_LEVEL_ERROR, NULL, L"NtSetSystemInformation", L"SystemRegistryReconciliationInformation", status);
		}
	}

	// Combine memory lists (win10+)
	if (_r_sys_isosversiongreaterorequal (WINDOWS_10) && (mask & REDUCT_COMBINEMEMORYLISTS) == REDUCT_COMBINEMEMORYLISTS)
	{
		status = NtSetSystemInformation (SystemCombinePhysicalMemoryInformation, &combine_info_ex, sizeof (MEMORY_COMBINE_INFORMATION_EX));

		if (!NT_SUCCESS (status))
		{
			result.failed |= REDUCT_COMBINEMEMORYLISTS;
			_r_log (LOG_LEVEL_ERROR, NULL, L"NtSetSystemInformation", L"SystemCombinePhysicalMemoryInformation", status);
		}
	}

	// difference (after)
	QueryPerformanceCounter (&end);
	result.duration_ms = (ULONG64)(end.QuadPart - start.QuadPart) * 1000 / frequency.QuadPart;
	GetLocalTime (&result.completed);
	if (measured && _app_physical (&after))
	{
		result.measured = TRUE;
		result.before_percent = before.percent;
		result.after_percent = after.percent;
		if (before.used_bytes > after.used_bytes)
			result.released = before.used_bytes - after.used_bytes;
	}
	return result;
}
