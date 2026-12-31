#include "activity.h"
#include "scheduler.h"

// All history and window access belongs to the UI thread.
typedef struct _ACTIVITY_ENTRY
{
	CLEANUP_RESULT result;
	CLEANUP_SOURCE_ENUM source;
	ULONG triggers;
} ACTIVITY_ENTRY;

static ACTIVITY_ENTRY history[HISTORY_LIMIT];
static ULONG next_entry, entries;
static HWND page;
static ULONG displayed_pause;
static SESSION_STATS session;

const SESSION_STATS *_app_session (void)
{
	return &session;
}

static VOID _app_showpause (void)
{
	ULONG seconds = _app_ramheld () ? MAXULONG : _app_effectivecooldown ();
	if (seconds != displayed_pause)
	{
		if (seconds == MAXULONG)
			_r_ctrl_setstring (page, IDC_PAUSE_NOW, _r_locale_getstring (IDS_HOLD_INFO));
		else
			_r_ctrl_setstringformat (page, IDC_PAUSE_NOW, _r_locale_getstring (IDS_PAUSE_NOW), seconds);
		displayed_pause = seconds;
	}
}

VOID _app_reasontext (CLEANUP_SOURCE_ENUM source, ULONG triggers, LPWSTR text, ULONG length)
{
	static const struct { ULONG flag; UINT label; } names[] = {
		{TRIGGER_RAM, IDS_TRIGGER_RAM}, {TRIGGER_AVAILABLE, IDS_TRIGGER_LOW},
		{TRIGGER_COMMIT, IDS_TRIGGER_COMMIT}, {TRIGGER_STANDBY, IDS_TRIGGER_STANDBY},
		{TRIGGER_INTERVAL, IDS_TRIGGER_INTERVAL}
	};
	text[0] = 0;
	if (source == SOURCE_AUTO)
	{
		for (ULONG i = 0; i < RTL_NUMBER_OF (names); ++i)
		{
			if (triggers & names[i].flag)
				_r_str_appendformat (text, length, L"%s%s", text[0] ? L" + " : L"", _r_locale_getstring (names[i].label));
		}
	}
	else
	{
		_r_str_copy (text, length, _r_locale_getstring (
			source == SOURCE_HOTKEY ? IDS_REGIONS_HOTKEY : IDS_REGIONS_MANUAL));
	}
}

static VOID _app_activityrow (HWND list, INT row, const ACTIVITY_ENTRY *entry)
{
	const CLEANUP_RESULT *result = &entry->result;
	const SYSTEMTIME *time = &result->completed;
	WCHAR text[160];
	LVITEMW item = {0};
	item.mask = LVIF_TEXT;
	item.iItem = row;
	item.pszText = text;
	_r_str_printf (text, RTL_NUMBER_OF (text), L"%02u:%02u:%02u", time->wHour, time->wMinute, time->wSecond);
	ListView_InsertItem (list, &item);
	_app_reasontext (entry->source, entry->triggers, text, RTL_NUMBER_OF (text));
	ListView_SetItemText (list, row, 1, text);

	if (result->measured)
		_r_str_printf (text, RTL_NUMBER_OF (text), L"%lu%% \x2192 %lu%%", result->before_percent, result->after_percent);
	else
		_r_str_copy (text, RTL_NUMBER_OF (text), L"-");
	ListView_SetItemText (list, row, 2, text);

	if (!result->attempted || result->failed)
		_r_str_printf (text, RTL_NUMBER_OF (text), L"%s (0x%02lX)",
			_r_locale_getstring (result->attempted == result->failed ? IDS_HISTORY_FAILED : IDS_HISTORY_PARTIAL), result->failed);
	else if (result->measured)
		_r_format_bytesize64 (text, RTL_NUMBER_OF (text), result->released);
	ListView_SetItemText (list, row, 3, text);
	_r_str_printf (text, RTL_NUMBER_OF (text), L"%llu", result->duration_ms);
	ListView_SetItemText (list, row, 4, text);
}

static VOID _app_activityrefresh (void)
{
	HWND list = GetDlgItem (page, IDC_HISTORY);
	_r_ctrl_setstring (page, IDC_HISTORY_TITLE, _r_locale_getstring (entries ? IDS_HISTORY_TITLE : IDS_HISTORY_EMPTY));
	SendMessageW (list, WM_SETREDRAW, FALSE, 0);
	ListView_DeleteAllItems (list);
	for (ULONG row = 0; row < entries; ++row)
		_app_activityrow (list, (INT)row, &history[(next_entry + HISTORY_LIMIT - row - 1) % HISTORY_LIMIT]);
	SendMessageW (list, WM_SETREDRAW, TRUE, 0);
	InvalidateRect (list, NULL, TRUE);
	EnableWindow (GetDlgItem (page, IDC_HISTORY_CLEAR), entries != 0);
}

VOID _app_activityadd (const APP_CLEANUP_CONTEXT *context)
{
	ACTIVITY_ENTRY *entry = &history[next_entry];
	entry->result = context->result;
	entry->source = context->src;
	entry->triggers = context->triggers;
	session.last = entry->result;
	session.source = entry->source;
	session.triggers = entry->triggers;
	session.last_tick = GetTickCount64 ();
	++session.count;
	if (entry->result.measured && (entry->result.attempted & ~entry->result.failed))
	{
		++session.measured;
		session.released += entry->result.released;
	}
	next_entry = (next_entry + 1) % HISTORY_LIMIT;
	if (entries < HISTORY_LIMIT)
		++entries;
	if (page && IsWindowVisible (page))
		_app_activityrefresh ();
}

static VOID _app_activitylabels (void)
{
	static const UINT labels[] = {IDS_HISTORY_TIME, IDS_HISTORY_REASON, IDS_TRIGGER_RAM, IDS_HISTORY_RESULT, IDS_HISTORY_MS};
	static const INT widths[] = {17, 26, 21, 22, 14};
	HWND list = GetDlgItem (page, IDC_HISTORY);
	RECT rect;
	_r_ctrl_setstring (page, IDC_LOW_ENABLE, _r_locale_getstring (IDS_LOW_ENABLE));
	_r_ctrl_setstring (page, IDC_ADAPTIVE, _r_locale_getstring (IDS_ADAPTIVE));
	_r_ctrl_setstring (page, IDC_INTERVAL_RAM, _r_locale_getstring (IDS_INTERVAL_RAM));
	_r_ctrl_setstring (page, IDC_HISTORY_CLEAR, _r_locale_getstring (IDS_HISTORY_CLEAR));
	displayed_pause = 0;
	_app_showpause ();
	_r_listview_deleteallcolumns (page, IDC_HISTORY);
	GetClientRect (list, &rect);
	INT width = rect.right - GetSystemMetrics (SM_CXVSCROLL);
	for (INT i = 0; i < (INT)RTL_NUMBER_OF (labels); ++i)
	{
		LVCOLUMNW col = {0};
		col.mask = LVCF_TEXT | LVCF_WIDTH;
		col.pszText = _r_locale_getstring (labels[i]);
		col.cx = max (48, width * widths[i] / 100);
		ListView_InsertColumn (list, i, &col);
	}
	_app_activityrefresh ();
}

BOOLEAN _app_activitymessage (HWND hwnd, UINT msg, WPARAM wparam)
{
	if (msg == RM_INITIALIZE && wparam == IDD_SETTINGS_ACTIVITY)
	{
		BOOLEAN enabled = _r_config_getboolean (L"AvailableLimitEnable", FALSE, NULL);
		BOOLEAN admin = _r_sys_iselevated ();
		page = hwnd;
		_r_button_setcheck (page, IDC_LOW_ENABLE, enabled);
		_r_button_setcheck (page, IDC_ADAPTIVE, _r_config_getboolean (L"AdaptiveCooldown", FALSE, NULL));
		_r_button_setcheck (page, IDC_INTERVAL_RAM, _r_config_getboolean (L"IntervalRequiresRam", FALSE, NULL));
		SendDlgItemMessageW (page, IDC_LOW_VALUE, EM_SETLIMITTEXT, 7, 0);
		SetDlgItemInt (page, IDC_LOW_VALUE, _app_availablelimit (), FALSE);
		_r_ctrl_enable (page, IDC_LOW_ENABLE, admin);
		_r_ctrl_enable (page, IDC_LOW_VALUE, admin && enabled);
		_r_ctrl_enable (page, IDC_ADAPTIVE, admin);
		_r_ctrl_enable (page, IDC_INTERVAL_RAM, admin);
		_r_listview_setstyle (page, IDC_HISTORY, LVS_EX_FULLROWSELECT | LVS_EX_DOUBLEBUFFER | LVS_EX_LABELTIP, TRUE);
		return TRUE;
	}
	if (hwnd != page)
		return FALSE;
	if (msg == WM_DESTROY)
	{
		KillTimer (page, UID);
		page = NULL;
	}
	else if (msg == WM_SHOWWINDOW)
	{
		if (wparam)
		{
			_app_activityrefresh ();
			_app_showpause ();
			SetTimer (page, UID, 1000, NULL);
		}
		else
			KillTimer (page, UID);
	}
	else if (msg == WM_TIMER && wparam == UID)
		_app_showpause ();
	else if (msg == RM_LOCALIZE)
		_app_activitylabels ();
	else if (msg == WM_COMMAND)
	{
		INT id = LOWORD (wparam);
		if (id == IDC_HISTORY_CLEAR && HIWORD (wparam) == BN_CLICKED)
		{
			entries = next_entry = 0;
			session.last_tick = 0;
			_app_activityrefresh ();
		}
		else if (id == IDC_LOW_ENABLE && HIWORD (wparam) == BN_CLICKED)
		{
			BOOLEAN checked = _r_button_ischecked (page, id);
			_r_config_setboolean (L"AvailableLimitEnable", checked, NULL);
			_r_ctrl_enable (page, IDC_LOW_VALUE, checked);
		}
		else if (id == IDC_INTERVAL_RAM && HIWORD (wparam) == BN_CLICKED)
		{
			_r_config_setboolean (L"IntervalRequiresRam", _r_button_ischecked (page, id), NULL);
		}
		else if (id == IDC_ADAPTIVE && HIWORD (wparam) == BN_CLICKED)
		{
			_r_config_setboolean (L"AdaptiveCooldown", _r_button_ischecked (page, id), NULL);
			_app_showpause ();
		}
		else if (id == IDC_LOW_VALUE && HIWORD (wparam) == EN_KILLFOCUS)
		{
			BOOL valid;
			UINT value = GetDlgItemInt (page, id, &valid, FALSE);
			R_MEMORY_OBJECT physical;
			if (valid && value && value <= AVAILABLE_MAX_MIB && _app_physical (&physical) &&
				value * 1024ULL * 1024 <= physical.total_bytes)
				_r_config_setulong (L"AvailableLimitMiB", value, NULL);
			SetDlgItemInt (page, id, _app_availablelimit (), FALSE);
		}
	}
	return TRUE;
}
