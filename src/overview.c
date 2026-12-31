#include "overview.h"
#include "activity.h"
#include "scheduler.h"

// Append new groups so that persisted OverviewGroups bits keep their meaning.
enum { RAM, PAGEFILE_USAGE, CACHE, STANDBY, LAST, AUTOMATIC, SESSION, COMMIT_USAGE, GROUP_COUNT };
static const UINT titles[GROUP_COUNT] = {
	IDS_GROUP_1, IDS_GROUP_2, IDS_GROUP_3, IDS_VIEW_STANDBY, IDS_VIEW_LAST, IDS_VIEW_AUTO, IDS_VIEW_SESSION, IDS_VIEW_COMMIT
};
static const UINT labels[GROUP_COUNT][4] = {
	{IDS_ITEM_1, IDS_ITEM_2, IDS_ITEM_3},
	{IDS_ITEM_1, IDS_ITEM_2, IDS_ITEM_3},
	{IDS_CACHE_NOW, IDS_CACHE_PEAK, IDS_CACHE_RATIO},
	{IDS_VIEW_TOTAL, IDS_VIEW_LOW, IDS_VIEW_SHARE},
	{IDS_VIEW_RELEASED, IDS_VIEW_WHEN, IDS_HISTORY_REASON},
	{IDS_VIEW_STATE, IDS_VIEW_LIMIT, IDS_VIEW_PAUSE, IDS_VIEW_NEXT},
	{IDS_VIEW_COUNT, IDS_VIEW_SUM, IDS_VIEW_AVG},
	{IDS_ITEM_1, IDS_TRIGGER_COMMIT, IDS_COMMIT_LIMIT}
};

static ULONG visible;

BOOLEAN _app_showstandby (void)
{
	return !!(visible & (1UL << STANDBY));
}

VOID _app_overviewsize (HWND hwnd)
{
	if (!visible || IsIconic (hwnd))
		return;
	RECT window, client, units = {0, 0, 0, 0};
	MONITORINFO monitor = {0};
	monitor.cbSize = sizeof (monitor);
	if (!GetMonitorInfoW (MonitorFromWindow (hwnd, MONITOR_DEFAULTTONEAREST), &monitor))
		return;
	GetWindowRect (hwnd, &window);
	GetClientRect (hwnd, &client);
	// Match the original 174 dialog units for three groups.
	for (INT i = 0; i < GROUP_COUNT; ++i)
		if (visible & (1UL << i))
			units.bottom += labels[i][3] ? 70 : 58;
	units.right = 8;
	MapDialogRect (hwnd, &units);
	RECT padding = {0, 8, 0, 14};
	MapDialogRect (hwnd, &padding);
	// Horizontal and vertical dialog units differ.
	RECT gap = {0, 0, 0, 10};
	MapDialogRect (hwnd, &gap);
	const RECT *work = &monitor.rcWork;
	LONG frame = window.bottom - window.top - client.bottom;
	LONG fixed = frame + padding.top * 2 + gap.bottom + padding.bottom;
	HWND list = GetDlgItem (hwnd, IDC_LISTVIEW);
	RECT first, last;
	INT groups = (INT)ListView_GetGroupCount (list);
	// Fit the actual row and header fonts when visual styles are available.
	if (groups > 0 && ListView_GetGroupRect (list, 0, LVGGR_GROUP, &first) &&
		ListView_GetGroupRect (list, groups - 1, LVGGR_GROUP, &last) && last.bottom > first.top)
		units.bottom = last.bottom - first.top + padding.top;
	LONG height = max (1, min (units.bottom, work->bottom - work->top - fixed));
	LONG top = max (work->top, min (window.top, work->bottom - fixed - height));
	UINT flags = SWP_NOZORDER | SWP_NOACTIVATE;
	SetWindowPos (hwnd, NULL, window.left, top, window.right - window.left, fixed + height, flags);
	SetWindowPos (list, NULL, units.right, padding.top,
		client.right - 2 * units.right, height, flags);
	SetWindowPos (GetDlgItem (hwnd, IDC_CLEAN), NULL, units.right, padding.top + height + gap.bottom,
		client.right - 2 * units.right, padding.bottom, flags);
	for (INT i = 0; i < 2; ++i)
		_r_listview_setcolumn (hwnd, IDC_LISTVIEW, i, NULL, -50);
}

VOID _app_overviewbuild (HWND hwnd, UINT command)
{
	const ULONG defaults = (1UL << AUTOMATIC) - 1;
	ULONG mask = _r_config_getulong (L"OverviewGroups", defaults, NULL) & ((1UL << GROUP_COUNT) - 1);
	visible = mask ? mask : defaults;
	if (command >= IDM_VIEW_RAM && command <= IDM_VIEW_COMMIT)
	{
		ULONG next = visible ^ (1UL << (command - IDM_VIEW_RAM));
		if (!next)
			return;
		visible = next;
		_r_config_setulong (L"OverviewGroups", visible, NULL);
	}

	HMENU menu = GetSubMenu (GetMenu (hwnd), 1);
	HWND list = GetDlgItem (hwnd, IDC_LISTVIEW);
	SendMessageW (list, WM_SETREDRAW, FALSE, 0);
	ListView_DeleteAllItems (list);
	_r_listview_deleteallgroups (hwnd, IDC_LISTVIEW);
	INT row = 0, group = 0;
	for (INT i = 0; i < GROUP_COUNT; ++i)
	{
		UINT id = IDM_VIEW_RAM + i;
		ULONG bit = 1UL << i;
		LPWSTR title = _r_locale_getstring (titles[i]);
		_r_menu_setitemtext (menu, id, FALSE, title);
		CheckMenuItem (menu, id, MF_BYCOMMAND | ((visible & bit) ? MF_CHECKED : MF_UNCHECKED));
		EnableMenuItem (menu, id, MF_BYCOMMAND | (visible == bit ? MF_GRAYED : MF_ENABLED));
		if (!(visible & bit))
			continue;
		_r_listview_addgroup (hwnd, IDC_LISTVIEW, group, title, 0, LVGS_COLLAPSIBLE, LVGS_COLLAPSIBLE);
		for (INT j = 0; j < 4 && labels[i][j]; ++j)
			_r_listview_additem (hwnd, IDC_LISTVIEW, row++, _r_locale_getstring (labels[i][j]), I_DEFAULT, group, MAXULONG);
		++group;
	}
	SendMessageW (list, WM_SETREDRAW, TRUE, 0);
	_app_overviewsize (hwnd);
	InvalidateRect (list, NULL, TRUE);
}

static VOID _app_lastvalues (WCHAR values[][160], const SESSION_STATS *stats)
{
	if (!stats->last_tick)
		return;
	const CLEANUP_RESULT *result = &stats->last;
	if (!result->attempted || result->failed)
		_r_str_copy (values[0], 160, _r_locale_getstring (
			result->attempted == result->failed ? IDS_HISTORY_FAILED : IDS_HISTORY_PARTIAL));
	else if (result->measured)
		_r_format_bytesize64 (values[0], 160, result->released);
	ULONG64 age = (GetTickCount64 () - stats->last_tick) / 1000;
	UINT format = age < 60 ? IDS_VIEW_SECONDS : age < 3600 ? IDS_VIEW_MINUTES : IDS_VIEW_HOURS;
	_r_str_printf (values[1], 160, _r_locale_getstring (format), age < 60 ? age : age < 3600 ? age / 60 : age / 3600);
	_app_reasontext (stats->source, stats->triggers, values[2], 160);
}

static VOID _app_autovalues (WCHAR values[][160], ULONG64 ram)
{
	ULONG triggers = _app_autotriggers (ram);
	BOOLEAN admin = _r_sys_iselevated ();
	WCHAR reason[128] = {0};

	if (admin && triggers && _app_autopause (reason, RTL_NUMBER_OF (reason)))
	{
		if (reason[0])
			_r_str_printf (values[0], 160, L"%s (%s)", _r_locale_getstring (IDS_VIEW_PAUSED), reason);
		else
			_r_str_copy (values[0], 160, _r_locale_getstring (IDS_VIEW_PAUSED));
	}
	else
	{
		_r_str_copy (values[0], 160, _r_locale_getstring (!triggers ? IDS_VIEW_OFF : admin ? IDS_VIEW_ON : IDS_VIEW_ADMIN));
	}

	if (triggers & TRIGGER_RAM)
		_r_str_printf (values[1], 160, L"%lu%%", _app_getlimitvalue ());
	if (!admin || !triggers)
		return;
	if (_app_ramheld ())
		_r_str_copy (values[2], 160, _r_locale_getstring (IDS_RAM_HELD));
	else if (triggers & ~TRIGGER_INTERVAL)
		_r_str_printf (values[2], 160, _r_locale_getstring (IDS_VIEW_SEC), _app_effectivecooldown ());
	if (triggers & TRIGGER_INTERVAL)
	{
		ULONG left = _app_intervalleft ();
		if (left != MAXULONG)
			_r_str_printf (values[3], 160, L"%02lu:%02lu:%02lu", left / 3600, left / 60 % 60, left % 60);
	}
}

VOID _app_overviewupdate (HWND hwnd, const APP_MEMORY_SNAPSHOT *snapshot)
{
	const SESSION_STATS *stats = _app_session ();
	const R_MEMORY_OBJECT *objects[] = {&snapshot->memory.physical_memory, &snapshot->memory.page_file};
	INT row = 0;
	for (INT i = 0; i < GROUP_COUNT; ++i)
	{
		if (!(visible & (1UL << i)))
			continue;
		WCHAR values[4][160] = {L"-", L"-", L"-", L"-"};
		ULONG percent = MAXULONG;
		if (i == RAM || (i == PAGEFILE_USAGE && snapshot->pagefile_valid))
		{
			const R_MEMORY_OBJECT *object = objects[i];
			if (object->total_bytes)
			{
				percent = object->percent;
				_r_str_printf (values[0], 160, L"%" TEXT (PR_DOUBLE) L"%%", object->percent_f);
			}
			else
				_r_str_copy (values[0], 160, _r_locale_getstring (IDS_NO_PAGEFILE));
			_r_format_bytesize64 (values[1], 160, object->free_bytes);
			_r_format_bytesize64 (values[2], 160, object->total_bytes);
		}
		else if (i == CACHE && snapshot->memory.system_cache.total_bytes)
		{
			const R_MEMORY_OBJECT *cache = &snapshot->memory.system_cache;
			_r_format_bytesize64 (values[0], 160, cache->used_bytes);
			_r_format_bytesize64 (values[1], 160, cache->total_bytes);
			_r_str_printf (values[2], 160, L"%" TEXT (PR_DOUBLE) L"%%", cache->percent_f);
		}
		else if (i == COMMIT_USAGE && snapshot->commit_limit_bytes && snapshot->committed != MAXULONG)
		{
			percent = snapshot->committed;
			_r_str_printf (values[0], 160, L"%lu%%", percent);
			_r_format_bytesize64 (values[1], 160, snapshot->committed_bytes);
			_r_format_bytesize64 (values[2], 160, snapshot->commit_limit_bytes);
		}
		else if (i == STANDBY && snapshot->standby_all != MAXULONG)
		{
			_r_format_bytesize64 (values[0], 160, snapshot->standby_bytes);
			_r_format_bytesize64 (values[1], 160, snapshot->priority0_bytes);
			ULONG target = _app_standbytrigger ();
			if (snapshot->standby_low != MAXULONG)
			{
				if (target == REDUCT_STANDBYPRIORITY0LIST)
					_r_str_appendformat (values[1], 160, L" (%lu%% / %lu%%)", snapshot->standby_low, _app_getstandbylimitvalue ());
				else
					_r_str_appendformat (values[1], 160, L" (%lu%%)", snapshot->standby_low);
			}
			_r_str_printf (values[2], 160, L"%lu%%", snapshot->standby_all);
			if (target == REDUCT_STANDBYLIST)
				_r_str_appendformat (values[2], 160, L" / %lu%%", _app_getstandbylimitvalue ());
		}
		else if (i == LAST)
			_app_lastvalues (values, stats);
		else if (i == AUTOMATIC)
			_app_autovalues (values, objects[0]->total_bytes);
		else if (i == SESSION)
		{
			_r_str_printf (values[0], 160, L"%llu", stats->count);
			if (stats->measured)
			{
				_r_format_bytesize64 (values[1], 160, stats->released);
				_r_format_bytesize64 (values[2], 160, stats->released / stats->measured);
			}
		}
		for (INT j = 0; j < 4 && labels[i][j]; ++j, ++row)
		{
			_r_listview_setitem (hwnd, IDC_LISTVIEW, row, 0, NULL, I_DEFAULT, I_DEFAULT, (LPARAM)percent);
			_r_listview_setitem (hwnd, IDC_LISTVIEW, row, 1, values[j], I_DEFAULT, I_DEFAULT, I_DEFAULT);
		}
	}
	_r_listview_redraw (hwnd, IDC_LISTVIEW);
}
