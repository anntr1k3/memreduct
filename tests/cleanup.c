#include "main.h"
#include "cleanup.h"
#include "regions.h"
#include "memory_info.h"
#include "scheduler.h"
#include "tray_icon.h"
#include "cleanup_args.h"
#include "cleanup_policy.h"
#include "cleanup_worker.h"
#include "activity.h"
#include "exclusions.h"
#include "overview.h"
#include <stdio.h>

#define CHECK(expr) do { if (!(expr)) { fprintf (stderr, "Line %d: %s\n", __LINE__, #expr); return 1; } ++checks; } while (0)

typedef struct _TEST_JOB
{
	HANDLE gate;
	DWORD result;
} TEST_JOB;

static DWORD WINAPI test_job (LPVOID param)
{
	TEST_JOB *job = param;
	if (WaitForSingleObject (job->gate, 5000) == WAIT_OBJECT_0)
		job->result = 42;
	return 0;
}

static INT_PTR CALLBACK test_regions (HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
{
	if (_app_activitymessage (hwnd, msg, wparam))
		return FALSE;
	if (msg == WM_NOTIFY && ((NMHDR *)lparam)->code == LVN_ITEMCHANGED)
		_app_regionchanged (hwnd, (LPNMLISTVIEW)lparam);
	if (msg == WM_COMMAND && HIWORD (wparam) == BN_CLICKED &&
		LOWORD (wparam) >= IDC_REGIONS_MANUAL && LOWORD (wparam) <= IDC_REGIONS_HOTKEY)
		_app_refreshregions (hwnd);
	return FALSE;
}

int main (int argc, char **argv)
{
	unsigned checks = 0;
	AUTO_STATE state = {0};
	AUTO_CLOCK clock = {0};
	AUTO_INPUT input = {0};
	CLEANUP_RESULT result = {0};
	CLEAN_OPTIONS options = {0};
	LPWSTR full[] = {L"app", L"-clean:full", L"-silent"};
	LPWSTR combined[] = {L"app", L"--clean=silent:FULL"};
	LPWSTR invalid[] = {L"app", L"-clean:fulll"};
	LPWSTR unknown[] = {L"app", L"-clean", L"-sillent"};
	LPWSTR duplicate[] = {L"app", L"-clean", L"/clean"};
	LPWSTR standard[] = {L"app", L"/clean", L"/silent"};
	LPWSTR status_args[] = {L"app", L"--status", L"/JSON"};
	LPWSTR conflict[] = {L"app", L"-clean", L"-json"};
	LPWSTR bad_status[] = {L"app", L"-status:bad"};
	LPWSTR json_only[] = {L"app", L"-json"};
	TEST_JOB job = {0};
	HANDLE thread = NULL;
	APP_MEMORY_SNAPSHOT snapshot;
	R_MEMORY_OBJECT physical;
	HWND parent, dialog, list;
	BOOLEAN inherited;
	ULONG triggers;

	CHECK (_r_app_isportable ());
	if (argc == 2 && !strcmp (argv[1], "--reload"))
	{
		CHECK (_app_regionmask (SOURCE_MANUAL) == 0);
		CHECK (_app_autoregions (&inherited) == REDUCT_WORKINGSET && !inherited);
		CHECK (_app_regionmask (SOURCE_HOTKEY) == REDUCT_SYSTEMFILECACHE);
		CHECK (_r_config_getulong (L"ReductMask2", 0, NULL) == REDUCT_WORKINGSET);
		CHECK (_r_config_getulong (L"OverviewGroups", 0, NULL) == 64);
		CHECK (_r_config_getboolean (L"IntervalRequiresRam", FALSE, NULL));
		CHECK (_r_config_getboolean (L"PauseInFullscreen", FALSE, NULL));
		PR_STRING saved_excl = _r_config_getstring (L"ExcludedProcesses", NULL);
		CHECK (saved_excl && _app_matchprocesslist (saved_excl->buffer, L"cs2.exe") && _app_matchprocesslist (saved_excl->buffer, L"blender.exe"));
		if (saved_excl)
			_r_obj_dereference (saved_excl);
		CHECK (_app_traymetric () == TRAY_METRIC_COMMIT);
		printf ("%u reload checks passed\n", checks);
		return 0;
	}

	CHECK (_app_physical (&physical) && physical.total_bytes > 0);
	HWND main_window = CreateDialogParamW (GetModuleHandleW (NULL), MAKEINTRESOURCE (IDD_MAIN), NULL, test_regions, 0);
	CHECK (main_window);
	WCHAR title[128];
	CHECK (GetWindowTextW (main_window, title, RTL_NUMBER_OF (title)) && !wcscmp (title, APP_NAME));
	CHECK (GetMenuState (GetSubMenu (GetMenu (main_window), 0), IDM_SETTINGS, MF_BYCOMMAND) != (UINT)-1);
	HWND button = FindWindowExW (main_window, NULL, L"Button", NULL);
	CHECK (button && button == GetDlgItem (main_window, IDC_CLEAN));
	CHECK (!FindWindowExW (main_window, button, L"Button", NULL));
	RECT list_rect, clean_rect;
	CHECK (GetWindowRect (GetDlgItem (main_window, IDC_LISTVIEW), &list_rect));
	CHECK (GetWindowRect (GetDlgItem (main_window, IDC_CLEAN), &clean_rect));
	CHECK (list_rect.bottom < clean_rect.top && list_rect.left == clean_rect.left && list_rect.right == clean_rect.right);
	CHECK (_app_snapshot (&snapshot, FALSE));
	CHECK (snapshot.standby_low == MAXULONG && snapshot.standby_all == MAXULONG);
	CHECK (_app_snapshot (&snapshot, TRUE));
	CHECK (snapshot.memory.physical_memory.total_bytes == physical.total_bytes);
	CHECK (snapshot.memory.physical_memory.free_bytes + snapshot.memory.physical_memory.used_bytes == physical.total_bytes);
	CHECK (snapshot.memory.physical_memory.percent <= 100);
	CHECK (snapshot.memory.page_file.percent <= 100);
	CHECK (snapshot.memory.system_cache.percent <= 100);
	CHECK (snapshot.commit_limit_bytes ? snapshot.committed_bytes * 100 / snapshot.commit_limit_bytes == snapshot.committed :
		snapshot.committed == MAXULONG);
	CHECK (snapshot.standby_low <= snapshot.standby_all);
	CHECK (snapshot.priority0_bytes <= snapshot.standby_bytes && snapshot.standby_bytes <= physical.total_bytes);
	CHECK (snapshot.standby_all == MAXULONG || snapshot.standby_all == snapshot.standby_bytes * 100 / physical.total_bytes);

	// The executable and its portable INI live in a fresh temporary directory.
	_r_app_initialize_controls ();
	_r_app_initialize_components ();
	HWND overview = GetDlgItem (main_window, IDC_LISTVIEW);
	HMENU view = GetSubMenu (GetMenu (main_window), 1);
	_r_listview_setstyle (main_window, IDC_LISTVIEW, LVS_EX_DOUBLEBUFFER, TRUE);
	_r_listview_addcolumn (main_window, IDC_LISTVIEW, 0, NULL, 10, LVCFMT_RIGHT);
	_r_listview_addcolumn (main_window, IDC_LISTVIEW, 1, NULL, 10, LVCFMT_LEFT);
	_app_overviewbuild (main_window, 0);
	CHECK (ListView_GetItemCount (overview) == 15 && _app_showstandby ());
	CHECK (GetMenuState (view, IDM_VIEW_LAST, MF_BYCOMMAND) & MF_CHECKED);
	CHECK (!(GetMenuState (view, IDM_VIEW_AUTO, MF_BYCOMMAND) & MF_CHECKED));
	RECT expanded;
	CHECK (GetWindowRect (overview, &expanded) && expanded.bottom - expanded.top > list_rect.bottom - list_rect.top);
	APP_MEMORY_SNAPSHOT sample = snapshot;
	sample.standby_all = 25;
	sample.standby_low = 3;
	sample.standby_bytes = 2ULL << 30;
	sample.priority0_bytes = 64ULL << 20;
	_app_overviewupdate (main_window, &sample);
	ListView_GetItemText (overview, 11, 1, title, RTL_NUMBER_OF (title));
	CHECK (!wcscmp (title, L"25%"));
	ListView_GetItemText (overview, 10, 1, title, RTL_NUMBER_OF (title));
	CHECK (wcsstr (title, L"(3%)"));
	_r_config_setboolean (L"AutoreductStandbyEnable", TRUE, NULL);
	CHECK (_app_standbytrigger () == REDUCT_STANDBYPRIORITY0LIST);
	_app_overviewupdate (main_window, &sample);
	ListView_GetItemText (overview, 10, 1, title, RTL_NUMBER_OF (title));
	CHECK (wcsstr (title, L"/ 50%"));
	_r_config_setboolean (L"IsAllowStandbyListCleanup", TRUE, NULL);
	CHECK (_app_standbytrigger () == REDUCT_STANDBYLIST);
	_app_overviewupdate (main_window, &sample);
	ListView_GetItemText (overview, 11, 1, title, RTL_NUMBER_OF (title));
	CHECK (!wcscmp (title, L"25% / 50%"));
	_r_config_setboolean (L"IsAllowStandbyListCleanup", FALSE, NULL);
	_r_config_setboolean (L"AutoreductStandbyEnable", FALSE, NULL);
	ListView_GetItemText (overview, 12, 1, title, RTL_NUMBER_OF (title));
	CHECK (!wcscmp (title, L"-"));
	_app_overviewbuild (main_window, IDM_VIEW_COMMIT);
	CHECK (ListView_GetItemCount (overview) == 18);
	sample.committed = 75;
	sample.committed_bytes = 12ULL << 30;
	sample.commit_limit_bytes = 16ULL << 30;
	sample.memory.system_cache.total_bytes = sample.memory.system_cache.used_bytes = 64ULL << 20;
	sample.memory.system_cache.percent_f = 100;
	sample.pagefile_valid = FALSE;
	_app_overviewupdate (main_window, &sample);
	ListView_GetItemText (overview, 15, 1, title, RTL_NUMBER_OF (title));
	CHECK (!wcscmp (title, L"75%"));
	ListView_GetItemText (overview, 3, 1, title, RTL_NUMBER_OF (title));
	CHECK (!wcscmp (title, L"-"));
	ListView_GetItemText (overview, 7, 0, title, RTL_NUMBER_OF (title));
	CHECK (!wcscmp (title, _r_locale_getstring (IDS_CACHE_PEAK)));
	CHECK ((ULONG)_r_listview_getitemlparam (main_window, IDC_LISTVIEW, 8) == MAXULONG);
	sample.commit_limit_bytes = 0;
	sample.pagefile_valid = TRUE;
	sample.memory.page_file.total_bytes = 0;
	_app_overviewupdate (main_window, &sample);
	ListView_GetItemText (overview, 15, 1, title, RTL_NUMBER_OF (title));
	CHECK (!wcscmp (title, L"-"));
	ListView_GetItemText (overview, 3, 1, title, RTL_NUMBER_OF (title));
	CHECK (!wcscmp (title, _r_locale_getstring (IDS_NO_PAGEFILE)));
	_app_overviewbuild (main_window, IDM_VIEW_COMMIT);
	sample.standby_all = MAXULONG;
	_app_overviewupdate (main_window, &sample);
	ListView_GetItemText (overview, 9, 1, title, RTL_NUMBER_OF (title));
	CHECK (!wcscmp (title, L"-"));
	_app_overviewbuild (main_window, IDM_VIEW_AUTO);
	_app_overviewbuild (main_window, IDM_VIEW_SESSION);
	CHECK (ListView_GetItemCount (overview) == 22);
	CHECK (!_app_autotriggers (physical.total_bytes));
	_r_config_setboolean (L"AutoreductIntervalEnable", TRUE, NULL);
	_app_resetautoreductinterval ();
	CHECK (_app_autotriggers (physical.total_bytes) == TRIGGER_INTERVAL);
	CHECK (_app_intervalleft () > 0 && _app_intervalleft () <= _app_getintervalvalue () * 60);
	_r_config_setboolean (L"AutoreductIntervalEnable", FALSE, NULL);
	_r_config_setulong (L"ReductMask2", REDUCT_MODIFIEDFILECACHE, NULL);
	CHECK (!_app_autoregions (&inherited) && inherited);
	CHECK (_app_regionmask (SOURCE_MANUAL) == REDUCT_MODIFIEDFILECACHE);
	CHECK (_app_regionmask (SOURCE_HOTKEY) == REDUCT_MODIFIEDFILECACHE);
	CHECK (_r_config_getulong (L"ReductMask2", 0, NULL) == REDUCT_MODIFIEDFILECACHE);
	_r_config_setulong (L"ReductMask2", REDUCT_WORKINGSET, NULL);
	CHECK (_app_regionmask (SOURCE_MANUAL) == REDUCT_WORKINGSET);
	CHECK (_app_regionmask (SOURCE_AUTO) == REDUCT_WORKINGSET);
	CHECK (_app_autoregions (&inherited) == REDUCT_WORKINGSET && inherited);
	CHECK (_app_regionmask (SOURCE_HOTKEY) == REDUCT_WORKINGSET);
	_app_saveregions (SOURCE_AUTO, REDUCT_SYSTEMFILECACHE);
	_app_saveregions (SOURCE_HOTKEY, 0);
	CHECK (_app_regionmask (SOURCE_AUTO) == REDUCT_SYSTEMFILECACHE);
	CHECK (_app_autoregions (&inherited) == REDUCT_SYSTEMFILECACHE && !inherited);
	CHECK (_app_regionmask (SOURCE_HOTKEY) == 0);
	CHECK (_app_regionmask (SOURCE_MANUAL) == REDUCT_WORKINGSET);
	CHECK (_app_regionmask (SOURCE_CMDLINE) == REDUCT_MASK_DEFAULT);
	_r_config_setulong (L"AutomaticCleanupMask", REDUCT_MODIFIEDFILECACHE | REDUCT_SYSTEMFILECACHE, NULL);
	CHECK (_app_autoregions (&inherited) == REDUCT_SYSTEMFILECACHE && !inherited);
	CHECK (_r_config_getulong (L"AutomaticCleanupMask", 0, NULL) == (REDUCT_MODIFIEDFILECACHE | REDUCT_SYSTEMFILECACHE));
	_r_config_setboolean (L"AutoreductEnable", TRUE, NULL);
	_r_config_setulong (L"AutoreductValue", 80, NULL);
	snapshot.memory.physical_memory.percent = 81;
	_r_config_setboolean (L"AvailableLimitEnable", TRUE, NULL);
	snapshot.memory.physical_memory.total_bytes = 8ULL << 30;
	snapshot.memory.physical_memory.free_bytes = 512ULL << 20;
	CHECK (_app_schedule (&snapshot, &triggers) == REDUCT_SYSTEMFILECACHE);
	CHECK (triggers == (TRIGGER_RAM | TRIGGER_AVAILABLE));
	_r_config_setulong (L"AvailableLimitMiB", 16384, NULL);
	CHECK (_app_schedule (&snapshot, &triggers) == REDUCT_SYSTEMFILECACHE && triggers == TRIGGER_RAM);
	_r_config_setulong (L"AvailableLimitMiB", 1024, NULL);
	_r_config_setboolean (L"AvailableLimitEnable", FALSE, NULL);
	CHECK (_app_schedule (&snapshot, &triggers) == REDUCT_SYSTEMFILECACHE);
	CHECK (triggers == TRIGGER_RAM);
	_app_schedulefailed ();
	CHECK (!_app_schedule (&snapshot, &triggers) && !triggers);

	parent = CreateWindowW (L"STATIC", L"", WS_POPUP, 0, 0, 500, 500, NULL, NULL, GetModuleHandleW (NULL), NULL);
	CHECK (parent);
	dialog = CreateDialogParamW (GetModuleHandleW (NULL), MAKEINTRESOURCE (IDD_SETTINGS_MEMORY), parent, test_regions, 0);
	CHECK (dialog);
	_app_initregions (dialog);
	_app_localizeregions (dialog);
	list = GetDlgItem (dialog, IDC_REGIONS);
	CHECK (ListView_GetItemCount (list) == 8);
	for (INT i = 0; i < 8; ++i)
	{
		WCHAR tip_buf[256] = {0};
		NMLVGETINFOTIPW tip = {0};
		tip.hdr.idFrom = IDC_REGIONS;
		tip.iItem = i;
		tip.pszText = tip_buf;
		tip.cchTextMax = RTL_NUMBER_OF (tip_buf);
		_app_regioninfotip (dialog, &tip);
		CHECK (tip_buf[0] != UNICODE_NULL);
	}
	{
		WCHAR tip_buf[32] = L"unchanged";
		NMLVGETINFOTIPW tip = {0};
		tip.hdr.idFrom = IDC_REGIONS;
		tip.iItem = 99;
		tip.pszText = tip_buf;
		tip.cchTextMax = RTL_NUMBER_OF (tip_buf);
		_app_regioninfotip (dialog, &tip);
		CHECK (!wcscmp (tip_buf, L"unchanged"));
	}
	CHECK (_app_regionsource (dialog) == SOURCE_MANUAL && ListView_GetCheckState (list, 0));
	SendDlgItemMessageW (dialog, IDC_REGIONS_AUTO, BM_CLICK, 0, 0);
	CHECK (_app_regionsource (dialog) == SOURCE_AUTO && !ListView_GetCheckState (list, 0) && ListView_GetCheckState (list, 1));
	CHECK (!ListView_GetCheckState (list, 2));
	ListView_SetCheckState (list, 2, TRUE);
	CHECK (!ListView_GetCheckState (list, 2) && _app_regionmask (SOURCE_AUTO) == REDUCT_SYSTEMFILECACHE);
	ListView_GetItemText (list, 2, 0, title, RTL_NUMBER_OF (title));
	CHECK (!wcscmp (title, _r_locale_getstring (IDS_VOLUME_MANUAL)));
	ListView_SetCheckState (list, 0, TRUE);
	CHECK (_app_regionmask (SOURCE_AUTO) == (REDUCT_WORKINGSET | REDUCT_SYSTEMFILECACHE));
	ListView_SetCheckState (list, 1, FALSE);
	CHECK (_app_regionmask (SOURCE_AUTO) == REDUCT_WORKINGSET);
	SendDlgItemMessageW (dialog, IDC_REGIONS_HOTKEY, BM_CLICK, 0, 0);
	CHECK (_app_regionsource (dialog) == SOURCE_HOTKEY && !ListView_GetCheckState (list, 0));
	ListView_SetCheckState (list, 1, TRUE);
	CHECK (_app_regionmask (SOURCE_HOTKEY) == REDUCT_SYSTEMFILECACHE);
	SendDlgItemMessageW (dialog, IDC_REGIONS_MANUAL, BM_CLICK, 0, 0);
	ListView_SetCheckState (list, 0, FALSE);
	CHECK (_app_regionmask (SOURCE_MANUAL) == 0);
	CHECK (_app_regionmask (SOURCE_AUTO) == REDUCT_WORKINGSET);
	CHECK (_app_regionmask (SOURCE_HOTKEY) == REDUCT_SYSTEMFILECACHE);
	CHECK (_r_config_getulong (L"ReductMask2", 0, NULL) == REDUCT_WORKINGSET);
	DestroyWindow (dialog);
	dialog = CreateDialogParamW (GetModuleHandleW (NULL), MAKEINTRESOURCE (IDD_SETTINGS_ACTIVITY), parent, test_regions, 0);
	CHECK (dialog);
	SendMessageW (dialog, RM_INITIALIZE, IDD_SETTINGS_ACTIVITY, 0);
	SendMessageW (dialog, RM_LOCALIZE, IDD_SETTINGS_ACTIVITY, 0);
	list = GetDlgItem (dialog, IDC_HISTORY);
	CHECK (Header_GetItemCount (ListView_GetHeader (list)) == 5);
	CHECK (GetDlgItemTextW (dialog, IDC_HISTORY_TITLE, title, RTL_NUMBER_OF (title)) &&
		!wcscmp (title, _r_locale_getstring (IDS_HISTORY_EMPTY)));
	CHECK (!ListView_GetItemCount (list));
	CHECK (!_r_button_ischecked (dialog, IDC_ADAPTIVE) && !_r_button_ischecked (dialog, IDC_LOW_ENABLE));
	CHECK (!_r_button_ischecked (dialog, IDC_INTERVAL_RAM));
	_r_button_setcheck (dialog, IDC_INTERVAL_RAM, TRUE);
	SendMessageW (dialog, WM_COMMAND, MAKEWPARAM (IDC_INTERVAL_RAM, BN_CLICKED), 0);
	CHECK (_r_config_getboolean (L"IntervalRequiresRam", FALSE, NULL));
	CHECK (_app_availablelimit () == 1024);
	SetDlgItemInt (dialog, IDC_LOW_VALUE, 512, FALSE);
	SendMessageW (dialog, WM_COMMAND, MAKEWPARAM (IDC_LOW_VALUE, EN_KILLFOCUS), 0);
	CHECK (_app_availablelimit () == 512);
	SetDlgItemInt (dialog, IDC_LOW_VALUE, 0, FALSE);
	SendMessageW (dialog, WM_COMMAND, MAKEWPARAM (IDC_LOW_VALUE, EN_KILLFOCUS), 0);
	CHECK (GetDlgItemInt (dialog, IDC_LOW_VALUE, NULL, FALSE) == 512);
	APP_CLEANUP_CONTEXT context = {0};
	context.src = SOURCE_AUTO;
	context.triggers = TRIGGER_AVAILABLE | TRIGGER_RAM;
	context.result.attempted = REDUCT_WORKINGSET;
	context.result.measured = TRUE;
	context.result.released = 1024;
	for (ULONG i = 0; i < HISTORY_LIMIT + 3; ++i)
	{
		context.result.duration_ms = i;
		_app_activityadd (&context);
	}
	SendMessageW (dialog, WM_SHOWWINDOW, TRUE, 0);
	CHECK (_app_session ()->count == 53 && _app_session ()->released == 53 * 1024);
	_app_overviewupdate (main_window, &snapshot);
	ListView_GetItemText (overview, 14, 1, title, RTL_NUMBER_OF (title));
	CHECK (wcsstr (title, L" + ") != NULL);
	ListView_GetItemText (overview, 19, 1, title, RTL_NUMBER_OF (title));
	CHECK (!wcscmp (title, L"53"));
	CHECK (GetDlgItemTextW (dialog, IDC_HISTORY_TITLE, title, RTL_NUMBER_OF (title)) &&
		!wcscmp (title, _r_locale_getstring (IDS_HISTORY_TITLE)));
	CHECK (ListView_GetItemCount (list) == HISTORY_LIMIT);
	WCHAR cell[64];
	ListView_GetItemText (list, 0, 4, cell, RTL_NUMBER_OF (cell));
	CHECK (!wcscmp (cell, L"52"));
	ListView_GetItemText (list, HISTORY_LIMIT - 1, 4, cell, RTL_NUMBER_OF (cell));
	CHECK (!wcscmp (cell, L"3"));
	ListView_GetItemText (list, 0, 1, cell, RTL_NUMBER_OF (cell));
	CHECK (wcsstr (cell, L" + ") != NULL);
	SendDlgItemMessageW (dialog, IDC_HISTORY_CLEAR, BM_CLICK, 0, 0);
	CHECK (!ListView_GetItemCount (list));
	CHECK (!_app_session ()->last_tick && _app_session ()->count == 53);
	APP_CLEANUP_CONTEXT failed = context;
	failed.result.failed = failed.result.attempted;
	_app_activityadd (&failed);
	CHECK (_app_session ()->count == 54 && _app_session ()->measured == 53);
	for (UINT id = IDM_VIEW_RAM; id <= IDM_VIEW_SESSION; ++id)
		_app_overviewbuild (main_window, id);
	CHECK (!_app_showstandby () && ListView_GetItemCount (overview) == 3);
	CHECK (GetMenuState (view, IDM_VIEW_SESSION, MF_BYCOMMAND) & MF_GRAYED);
	_app_overviewupdate (main_window, &snapshot);
	ListView_GetItemText (overview, 0, 1, title, RTL_NUMBER_OF (title));
	CHECK (!wcscmp (title, L"54"));
	DestroyWindow (main_window);
	DestroyWindow (parent);

	CHECK (!_app_availablelow (512ULL << 20, 512));
	CHECK (_app_availablelow ((512ULL << 20) - 1, 512));
	CHECK (_app_availablelow (65535ULL << 20, 65536));
	CHECK (_app_backoff (30, 1) == 30);
	CHECK (_app_backoff (30, 2) == 60);
	CHECK (_app_backoff (30, 9) == 480);
	CHECK (_app_backoff (1800, 4) == 3600);
	CHECK (_app_nextstreak (5, context.result) == RETRY_HOLD_COUNT);
	AUTO_CLOCK hold = {100, TRUE};
	CHECK (!_app_holdexpired (&hold, 36000000099ULL, 90, 94));
	CHECK (_app_holdexpired (&hold, 36000000100ULL, 90, 94));
	CHECK (_app_holdexpired (&hold, 101, 90, 95));
	AUTO_CLOCK periodic = {100, TRUE};
	CHECK (_app_intervaldue (&periodic, 600000100ULL, 60, TRUE));
	CHECK (!_app_intervaldue (&periodic, 610000100ULL, 60, TRUE));
	CHECK (_app_intervaldue (&periodic, 1200000100ULL, 60, TRUE));
	_r_config_setboolean (L"AdaptiveCooldown", TRUE, NULL);
	_app_recordcleanup (context.result, TRIGGER_RAM);
	CHECK (_app_effectivecooldown () == 30);
	_app_recordcleanup (context.result, TRIGGER_AVAILABLE);
	CHECK (_app_effectivecooldown () == 60);
	_app_recordcleanup (context.result, TRIGGER_INTERVAL);
	CHECK (_app_effectivecooldown () == 60);
	context.result.released = 16ULL << 20;
	_app_recordcleanup (context.result, TRIGGER_AVAILABLE);
	CHECK (_app_effectivecooldown () == 30);
	context.result.failed = REDUCT_WORKINGSET;
	CHECK (_app_nextstreak (2, context.result) == 3);
	_app_recordcleanup (context.result, TRIGGER_RAM);
	_app_recordcleanup (context.result, TRIGGER_RAM);
	snapshot.memory.physical_memory.percent = 50;
	CHECK (!_app_schedule (&snapshot, &triggers) && _app_effectivecooldown () == 30);
	context.result.after_percent = 90;
	snapshot.memory.physical_memory.percent = 90;
	for (ULONG attempt = 0; attempt < RETRY_HOLD_COUNT; ++attempt)
		_app_recordcleanup (context.result, TRIGGER_RAM);
	CHECK (_app_ramheld () && !_app_schedule (&snapshot, &triggers));
	_app_recordcleanup (context.result, TRIGGER_INTERVAL);
	CHECK (_app_ramheld ());
	snapshot.memory.physical_memory.percent = 95;
	CHECK (!_app_schedule (&snapshot, &triggers) && !_app_ramheld ());
	for (ULONG attempt = 0; attempt < RETRY_HOLD_COUNT; ++attempt)
		_app_recordcleanup (context.result, TRIGGER_RAM);
	CHECK (_app_ramheld ());
	_app_recordcleanup (context.result, 0);
	CHECK (!_app_ramheld ());
	_r_config_setboolean (L"AutoreductIntervalEnable", TRUE, NULL);
	CHECK (_app_autotriggers (physical.total_bytes) == (TRIGGER_RAM | TRIGGER_INTERVAL));
	_r_config_setboolean (L"AutoreductIntervalEnable", FALSE, NULL);

	_app_iconinit (96);
	CHECK (_app_iconcreate (100));
	CHECK (_app_iconcreate_ex (0, FALSE));
	CHECK (_app_iconcreate_ex (MAXULONG, FALSE));
	CHECK (_app_iconcreate_ex (50, TRUE));
	DWORD gdi = GetGuiResources (GetCurrentProcess (), GR_GDIOBJECTS);
	DWORD user = GetGuiResources (GetCurrentProcess (), GR_USEROBJECTS);
	for (ULONG i = 0; i < 1000; ++i)
	{
		if (!(i % 100))
			_app_iconinit (96 + (i / 100 % 4) * 24);
		if (!_app_iconcreate_ex (i % 101, (i % 10) == 0))
			return 1;
	}
	CHECK (GetGuiResources (GetCurrentProcess (), GR_GDIOBJECTS) <= gdi);
	CHECK (GetGuiResources (GetCurrentProcess (), GR_USEROBJECTS) <= user);
	_app_icondestroy ();

	{
		APP_MEMORY_SNAPSHOT metric_snap = snapshot;
		metric_snap.memory.physical_memory.percent = 42;
		metric_snap.committed = 67;
		metric_snap.pagefile_valid = TRUE;
		metric_snap.memory.page_file.total_bytes = 1024;
		metric_snap.memory.page_file.percent = 19;
		_r_config_setulong (L"TrayMetric", TRAY_METRIC_RAM, NULL);
		CHECK (_app_trayvalue (&metric_snap) == 42);
		_r_config_setulong (L"TrayMetric", TRAY_METRIC_COMMIT, NULL);
		CHECK (_app_trayvalue (&metric_snap) == 67);
		_r_config_setulong (L"TrayMetric", TRAY_METRIC_PAGEFILE, NULL);
		CHECK (_app_trayvalue (&metric_snap) == 19);
		metric_snap.pagefile_valid = FALSE;
		CHECK (_app_trayvalue (&metric_snap) == MAXULONG);
		metric_snap.pagefile_valid = TRUE;
		metric_snap.memory.page_file.total_bytes = 0;
		CHECK (_app_trayvalue (&metric_snap) == MAXULONG);
		_r_config_setulong (L"TrayMetric", 99, NULL);
		CHECK (_app_traymetric () == TRAY_METRIC_PAGEFILE);
		_r_config_setulong (L"TrayMetric", TRAY_METRIC_COMMIT, NULL);
		CHECK (_app_traymetric () == TRAY_METRIC_COMMIT);
	}

	job.gate = CreateEventW (NULL, TRUE, FALSE, NULL);
	CHECK (job.gate);
	CHECK (!_app_startworker (&thread, test_job, &job));
	CHECK (_app_startworker (&thread, test_job, &job) == ERROR_BUSY);
	CHECK (!_app_reapworker (&thread) && thread);
	CHECK (SetEvent (job.gate));
	CHECK (WaitForSingleObject (thread, 5000) == WAIT_OBJECT_0);
	CHECK (_app_reapworker (&thread) && !thread && job.result == 42);
	CHECK (!_app_reapworker (&thread));
	CloseHandle (job.gate);

	CHECK (_app_elapsed (&clock, 100, 3600, TRUE));
	CHECK (!_app_elapsed (&clock, 100, 60, FALSE));
	CHECK (!_app_elapsed (&clock, 100, 60, FALSE));
	CHECK (!_app_elapsed (&clock, 600000099ULL, 60, FALSE));
	CHECK (_app_elapsed (&clock, 600000100ULL, 60, FALSE));
	CHECK (!_app_elapsed (&clock, 50, 60, FALSE) && clock.start == 50);
	CHECK (!_app_elapsed (&clock, 36000000049ULL, 3600, TRUE));
	CHECK (_app_elapsed (&clock, 36000000050ULL, 3600, TRUE));
	CHECK (_app_elapsed (&clock, 864000000050ULL, 86400, FALSE));

	input.regions = REDUCT_MODIFIEDFILECACHE;
	input.cooldown_due = input.allow_freezes = input.physical_high = input.interval_due = TRUE;
	input.inherited_regions = input.available_low = TRUE;
	input.commit_limit = input.commit = input.standby_limit = input.standby_all = 90;
	CHECK (!_app_evaluateauto (&state, &input) && !state.triggers);
	input.regions = REDUCT_MASK_ALL;
	CHECK (_app_evaluateauto (&state, &input) == REDUCT_MASK_AUTO);
	CHECK (state.triggers == (TRIGGER_RAM | TRIGGER_AVAILABLE | TRIGGER_COMMIT | TRIGGER_STANDBY | TRIGGER_INTERVAL));
	input = (AUTO_INPUT){0};
	state = (AUTO_STATE){0};
	input.regions = REDUCT_MASK_DEFAULT;
	input.combine_interval = input.cooldown_due = input.physical_high = TRUE;
	CHECK (!_app_evaluateauto (&state, &input));
	input.interval_due = TRUE;
	input.physical_high = FALSE;
	CHECK (!_app_evaluateauto (&state, &input));
	input.physical_high = TRUE;
	CHECK (_app_evaluateauto (&state, &input) == (REDUCT_MASK_DEFAULT & REDUCT_MASK_AUTO));
	CHECK (state.triggers == (TRIGGER_RAM | TRIGGER_INTERVAL));
	input.ram_paused = TRUE;
	CHECK (!_app_evaluateauto (&state, &input));
	input.combine_interval = FALSE;
	CHECK (_app_evaluateauto (&state, &input) && state.triggers == TRIGGER_INTERVAL);
	input.interval_due = FALSE;
	input.commit = input.commit_limit = 90;
	CHECK (_app_evaluateauto (&state, &input) && state.triggers == TRIGGER_COMMIT);
	input = (AUTO_INPUT){0};
	state = (AUTO_STATE){0};
	input.regions = REDUCT_WORKINGSET | REDUCT_MODIFIEDLIST;
	input.available_low = TRUE;
	CHECK (!_app_evaluateauto (&state, &input));
	input.cooldown_due = TRUE;
	CHECK (_app_evaluateauto (&state, &input) == REDUCT_WORKINGSET && state.triggers == TRIGGER_AVAILABLE);
	input.physical_high = TRUE;
	CHECK (_app_evaluateauto (&state, &input) == REDUCT_WORKINGSET && state.triggers == (TRIGGER_RAM | TRIGGER_AVAILABLE));
	input.available_low = FALSE;
	input.cooldown_due = FALSE;
	input.physical_high = TRUE;
	CHECK (!_app_evaluateauto (&state, &input));
	input.cooldown_due = TRUE;
	CHECK (_app_evaluateauto (&state, &input) == REDUCT_WORKINGSET);
	input.physical_high = FALSE;
	input.commit_limit = 90;
	input.commit = 90;
	CHECK (_app_evaluateauto (&state, &input) == REDUCT_WORKINGSET);
	CHECK (!_app_evaluateauto (&state, &input));
	input.commit = MAXULONG;
	CHECK (!_app_evaluateauto (&state, &input));
	input.commit = 86;
	CHECK (!_app_evaluateauto (&state, &input));
	input.commit = 99;
	CHECK (!_app_evaluateauto (&state, &input));
	input.commit = 85;
	input.cooldown_due = FALSE;
	CHECK (!_app_evaluateauto (&state, &input));
	input.commit = 90;
	CHECK (!_app_evaluateauto (&state, &input));
	input.cooldown_due = TRUE;
	CHECK (_app_evaluateauto (&state, &input) == REDUCT_WORKINGSET);
	input.inherited_regions = TRUE;
	input.standby_low = input.standby_all = input.standby_limit = 50;
	CHECK (_app_evaluateauto (&state, &input) == REDUCT_STANDBYPRIORITY0LIST);
	CHECK (!_app_evaluateauto (&state, &input));
	input.allow_freezes = TRUE;
	input.interval_due = TRUE;
	CHECK (_app_evaluateauto (&state, &input) == (input.regions | REDUCT_STANDBYLIST));
	input.allow_freezes = FALSE;
	input.standby_low = 0;
	input.regions = REDUCT_MASK_FREEZES;
	CHECK (!_app_evaluateauto (&state, &input));
	input.regions = REDUCT_WORKINGSET;
	input.cooldown_due = FALSE;
	CHECK (_app_evaluateauto (&state, &input) == REDUCT_WORKINGSET);

	input = (AUTO_INPUT){0};
	state = (AUTO_STATE){0};
	input.cooldown_due = TRUE;
	input.allow_freezes = TRUE;
	input.standby_limit = 50;
	input.standby_low = 20;
	input.standby_all = 80;
	CHECK (!_app_evaluateauto (&state, &input));
	input.regions = REDUCT_STANDBYPRIORITY0LIST;
	CHECK (!_app_evaluateauto (&state, &input));
	input.standby_low = 55;
	CHECK (_app_evaluateauto (&state, &input) == REDUCT_STANDBYPRIORITY0LIST);
	input.regions = REDUCT_STANDBYLIST;
	CHECK (_app_evaluateauto (&state, &input) == REDUCT_STANDBYLIST);
	input.allow_freezes = FALSE;
	CHECK (!_app_evaluateauto (&state, &input));
	input.regions = REDUCT_MODIFIEDLIST;
	input.interval_due = TRUE;
	input.allow_freezes = TRUE;
	CHECK (_app_evaluateauto (&state, &input) == REDUCT_MODIFIEDLIST);

	CHECK (_app_resultcode (result) == 2);
	result.attempted = REDUCT_WORKINGSET | REDUCT_SYSTEMFILECACHE;
	CHECK (!_app_resultcode (result));
	result.failed = REDUCT_WORKINGSET;
	CHECK (_app_resultcode (result) == 1);
	result.failed = result.attempted;
	CHECK (_app_resultcode (result) == 2);

	CHECK (!_app_parseclean (3, full, &options) && options.clean && options.full && options.silent);
	options = (CLEAN_OPTIONS){0};
	CHECK (!_app_parseclean (2, combined, &options) && options.full && options.silent);
	options = (CLEAN_OPTIONS){0};
	CHECK (_app_parseclean (2, invalid, &options) == ERROR_INVALID_PARAMETER);
	options = (CLEAN_OPTIONS){0};
	CHECK (_app_parseclean (3, unknown, &options) == ERROR_INVALID_PARAMETER);
	options = (CLEAN_OPTIONS){0};
	CHECK (_app_parseclean (3, duplicate, &options) == ERROR_INVALID_PARAMETER);
	options = (CLEAN_OPTIONS){0};
	CHECK (!_app_parseclean (3, standard, &options) && !options.full && options.silent);
	options = (CLEAN_OPTIONS){0};
	CHECK (!_app_parseclean (3, status_args, &options) && options.status && options.json && !options.clean);
	options = (CLEAN_OPTIONS){0};
	CHECK (!_app_parseclean (2, json_only, &options) && options.status && options.json);
	options = (CLEAN_OPTIONS){0};
	CHECK (_app_parseclean (3, conflict, &options) == ERROR_INVALID_PARAMETER);
	options = (CLEAN_OPTIONS){0};
	CHECK (_app_parseclean (2, bad_status, &options) == ERROR_INVALID_PARAMETER);

	// Stage 6: Game mode & process exclusions tests
	CHECK (_app_matchprocesslist (L"cs2.exe; blender.exe", L"CS2.EXE"));
	CHECK (_app_matchprocesslist (L"cs2, blender", L"cs2.exe"));
	CHECK (_app_matchprocesslist (L"  game.exe \r\n video.exe ", L"video.exe"));
	CHECK (!_app_matchprocesslist (L"cs2.exe", L"cs.exe"));
	CHECK (!_app_matchprocesslist (L"cs2.exe", L"cs20.exe"));
	CHECK (!_app_matchprocesslist (L"", L"cs2.exe"));
	CHECK (!_app_matchprocesslist (NULL, L"cs2.exe"));
	{
		WCHAR norm[256] = {0};
		_app_normalizeprocesslist (L"  cs2.exe,  BLENDER.EXE ;\r\n cs2.exe ; ", norm, RTL_NUMBER_OF (norm));
		CHECK (!wcscmp (norm, L"cs2.exe;BLENDER.EXE"));
		_r_config_setboolean (L"PauseInFullscreen", TRUE, NULL);
		_r_config_setstring (L"ExcludedProcesses", norm);
	}
	{
		WCHAR pause_buf[128] = {0};
		APP_MEMORY_SNAPSHOT high = snapshot;
		high.memory.physical_memory.percent = 99;
		_r_config_setboolean (L"AutoreductEnable", TRUE, NULL);
		_r_config_setulong (L"AutoreductValue", 80, NULL);
		CHECK (!_app_schedule_ex (&high, &triggers, TRUE, L"cs2.exe") && !triggers);
		CHECK (_app_autopause (pause_buf, RTL_NUMBER_OF (pause_buf)) && !wcscmp (pause_buf, L"cs2.exe"));
		// Resuming clears pause and resets cooldown so no immediate burst fires.
		CHECK (!_app_schedule_ex (&high, &triggers, FALSE, NULL) && !triggers);
		CHECK (!_app_autopause (pause_buf, RTL_NUMBER_OF (pause_buf)) && !pause_buf[0]);
		_r_config_setboolean (L"AutoreductEnable", FALSE, NULL);
	}
	printf ("%u checks passed\n", checks);
	return 0;
}
