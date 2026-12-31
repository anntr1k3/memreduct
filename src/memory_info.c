#include "memory_info.h"

static VOID _app_usage (PR_MEMORY_OBJECT object, ULONG64 total, ULONG64 used)
{
	object->total_bytes = total;
	object->used_bytes = min (total, used);
	object->free_bytes = total - object->used_bytes;
	object->percent_f = total ? PR_CALC_PERCENTOF (object->used_bytes, total) : 0;
	object->percent = (ULONG)object->percent_f;
}

static BOOLEAN _app_queryphysical (PR_MEMORY_OBJECT physical, APP_MEMORY_SNAPSHOT *snapshot, PULONG page_size)
{
	SYSTEM_BASIC_INFORMATION basic = {0};
	SYSTEM_PERFORMANCE_INFORMATION perf = {0};

	if (!NT_SUCCESS (NtQuerySystemInformation (SystemBasicInformation, &basic, sizeof (basic), NULL)) ||
		!basic.PageSize || !basic.NumberOfPhysicalPages ||
		!NT_SUCCESS (NtQuerySystemInformation (SystemPerformanceInformation, &perf, sizeof (perf), NULL)) ||
		perf.AvailablePages > basic.NumberOfPhysicalPages)
		return FALSE;

	*page_size = basic.PageSize;
	if (snapshot)
	{
		snapshot->committed_bytes = (ULONG64)perf.CommittedPages * basic.PageSize;
		snapshot->commit_limit_bytes = (ULONG64)perf.CommitLimit * basic.PageSize;
		snapshot->committed = perf.CommitLimit ? (ULONG)(perf.CommittedPages * 100ULL / perf.CommitLimit) : MAXULONG;
	}
	_app_usage (physical, (ULONG64)basic.NumberOfPhysicalPages * basic.PageSize,
		(ULONG64)(basic.NumberOfPhysicalPages - perf.AvailablePages) * basic.PageSize);
	return TRUE;
}

BOOLEAN _app_physical (PR_MEMORY_OBJECT physical)
{
	ULONG page_size;
	return _app_queryphysical (physical, NULL, &page_size);
}

// Sum page counts first. Commit charge is not page file usage.
static BOOL CALLBACK _app_pagefile (LPVOID context, PENUM_PAGE_FILE_INFORMATION file, LPCWSTR name)
{
	PR_MEMORY_OBJECT pages = context;
	UNREFERENCED_PARAMETER (name);
	pages->total_bytes += file->TotalSize;
	pages->used_bytes += file->TotalInUse;
	return TRUE;
}

BOOLEAN _app_snapshot (APP_MEMORY_SNAPSHOT *snapshot, BOOLEAN query_standby)
{
	SYSTEM_FILECACHE_INFORMATION cache = {0};
	SYSTEM_MEMORY_LIST_INFORMATION list = {0};
	R_MEMORY_OBJECT pages = {0};
	ULONG page_size;

	RtlZeroMemory (snapshot, sizeof (*snapshot));
	snapshot->standby_low = snapshot->standby_all = MAXULONG;
	if (!_app_queryphysical (&snapshot->memory.physical_memory, snapshot, &page_size))
		return FALSE;

	if (query_standby && NT_SUCCESS (NtQuerySystemInformation (SystemMemoryListInformation, &list, sizeof (list), NULL)))
	{
		ULONG64 total = snapshot->memory.physical_memory.total_bytes / page_size;
		ULONG64 standby = 0;
		for (ULONG i = 0; i < RTL_NUMBER_OF (list.PageCountByPriority); ++i)
			standby += list.PageCountByPriority[i];
		snapshot->standby_low = (ULONG)(list.PageCountByPriority[0] * 100ULL / total);
		snapshot->standby_all = (ULONG)(standby * 100ULL / total);
		snapshot->standby_bytes = standby * page_size;
		snapshot->priority0_bytes = (ULONG64)list.PageCountByPriority[0] * page_size;
	}

	if (NT_SUCCESS (NtQuerySystemInformation (SystemFileCacheInformation, &cache, sizeof (cache), NULL)) &&
		cache.CurrentSize <= cache.PeakSize)
		_app_usage (&snapshot->memory.system_cache, cache.PeakSize, cache.CurrentSize);

	if (EnumPageFilesW (_app_pagefile, &pages))
	{
		snapshot->pagefile_valid = TRUE;
		_app_usage (&snapshot->memory.page_file, pages.total_bytes * page_size, pages.used_bytes * page_size);
	}
	return TRUE;
}
