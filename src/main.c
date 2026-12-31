// Mem Reduct
// Copyright (c) 2011-2027 Henry++

#include "routine.h"

#include "main.h"
#include "rapp.h"

#include "resource.h"
#include "cleanup.h"
#include "scheduler.h"
#include "tray_icon.h"
#include "regions.h"
#include "cleanup_args.h"
#include "cleanup_worker.h"
#include "status.h"
#include "activity.h"
#include "exclusions.h"
#include "overview.h"

#define WM_REFRESH_OVERVIEW (WM_APP + 42)

static ULONG previous_percent = MAXULONG;
static BOOLEAN previous_cleaning;
static BOOLEAN icon_dirty = TRUE;
static BOOLEAN tray_ready;
static ULONG tray_retries;

// Only the UI thread manages the handle, scheduler and application lifetime.
static HANDLE cleanup_thread;
static APP_CLEANUP_CONTEXT cleanup_context;
static BOOLEAN cleanup_in_progress;
static BOOLEAN shutdown_requested;
static BOOLEAN timer_ready;

VOID _app_iconredraw (_In_opt_ HWND hwnd);

static VOID _app_cleanbutton (HWND hwnd)
{
	_r_ctrl_setstring (hwnd, IDC_CLEAN, _r_locale_getstring (cleanup_thread ? IDS_CLEANING : IDS_CLEAN));
	_r_ctrl_enable (hwnd, IDC_CLEAN, !cleanup_thread && !shutdown_requested);
}

static VOID _app_about (HWND hwnd)
{
	WCHAR content[640];
	_r_str_printf (content, RTL_NUMBER_OF (content),
		L"%s\r\n\r\n<a href=\"" APP_REPOSITORY L"\">anntr1k3/memreduct</a>\r\n"
		L"<a href=\"https://github.com/henrypp/memreduct\">Mem Reduct (Henry++)</a>\r\n"
		L"<a href=\"" APP_REPOSITORY L"/blob/master/LICENSE\">GNU GPL v3</a>\r\n\r\n" APP_COPYRIGHT,
		_r_locale_getstring (IDS_FORK_ABOUT));
	_r_show_message (hwnd, MB_OK | MB_USERICON, APP_NAME L"  " APP_VERSION, content);
}

FORCEINLINE LPCWSTR _app_getcleanupreason (
	_In_ CLEANUP_SOURCE_ENUM src
)
{
	switch (src)
	{
		case SOURCE_AUTO:
		{
			return L"Cleanup (Auto)";
		}

		case SOURCE_MANUAL:
		{
			return L"Cleanup (Manual)";
		}

		case SOURCE_HOTKEY:
		{
			return L"Cleanup (Hotkey)";
		}

		case SOURCE_CMDLINE:
		{
			return L"Cleanup (Command-line)";
		}

		default:
		{
			return L"Unknown";
		}
	}
}

static VOID _app_finishcleanup (
	_In_opt_ HWND hwnd,
	_In_ CLEANUP_SOURCE_ENUM src,
	_In_ CLEANUP_RESULT result,
	_In_ LPCWSTR buffer_region,
	_In_ BOOLEAN is_silent
)
{
	WCHAR buffer_cleaned_result[0x100] = {0};
	WCHAR buffer_status[0x100] = {0};
	WCHAR buffer_result[0x200] = {0};
	ULONG flags = NIIF_WARNING;

	if (!_r_config_getboolean (L"IsNotificationsSound", TRUE, NULL))
		flags |= NIIF_NOSOUND;

	_r_format_bytesize64 (buffer_cleaned_result, RTL_NUMBER_OF (buffer_cleaned_result), result.released);

	if (!result.attempted || result.failed)
		_r_str_printf (buffer_status, RTL_NUMBER_OF (buffer_status), L"%s (0x%02X)",
			_r_locale_getstring (result.attempted == result.failed ? IDS_CLEAN_FAILED : IDS_CLEAN_PARTIAL), result.failed);
	else
		_r_str_printf (buffer_status, RTL_NUMBER_OF (buffer_status), _r_locale_getstring (IDS_STATUS_CLEANED), buffer_cleaned_result);
	_r_str_appendformat (buffer_status, RTL_NUMBER_OF (buffer_status), L" (%llu %s)", result.duration_ms, _r_locale_getstring (IDS_HISTORY_MS));
	_r_str_printf (buffer_result, RTL_NUMBER_OF (buffer_result), L"%s\r\n\r\n%s:\r\n%s", buffer_status, _r_locale_getstring (IDS_TITLE_3), buffer_region);

	if (!is_silent && _r_config_getboolean (L"BalloonCleanResults", TRUE, NULL))
	{
		if (src == SOURCE_CMDLINE)
			_r_show_message (hwnd, MB_OK | MB_ICONINFORMATION, _r_locale_getstring (IDS_SETTINGS_MEMORY), buffer_result);
		else if (hwnd && tray_ready)
			_r_tray_popup (hwnd, &GUID_TrayIcon, flags, _r_app_getname (), buffer_result);
	}

	if (_r_config_getboolean (L"LogCleanResults", FALSE, NULL))
		_r_log_v (LOG_LEVEL_INFO, NULL, _app_getcleanupreason (src), 0, L"%s", buffer_status);
}

static DWORD WINAPI _app_cleanupthread (
	_In_ LPVOID lparam
)
{
	PAPP_CLEANUP_CONTEXT ctx = (PAPP_CLEANUP_CONTEXT)lparam;

	ctx->result = _app_executecleanup (ctx->mask);
	return 0;
}

static DWORD _app_memoryclean_ex (
	_In_opt_ HWND hwnd,
	_In_ CLEANUP_SOURCE_ENUM src,
	_In_opt_ ULONG mask,
	_In_ BOOLEAN is_silent,
	_In_ ULONG triggers
)
{
	WCHAR buffer_region[0x100] = {0};
	ULONG flags = NIIF_WARNING;
	HCURSOR prev_cursor;
	CLEANUP_RESULT result;

	if (shutdown_requested || cleanup_in_progress)
		return ERROR_BUSY;

	if (!_r_config_getboolean (L"IsNotificationsSound", TRUE, NULL))
		flags |= NIIF_NOSOUND;

	if (!_r_sys_iselevated ())
	{
		if (_r_app_runasadmin ())
		{
			if (hwnd)
				DestroyWindow (hwnd);
		}
		else
		{
			if (src == SOURCE_CMDLINE)
			{
				if (hwnd && !is_silent)
					_r_show_message (hwnd, MB_OK | MB_ICONSTOP, _r_locale_getstring (IDS_STATUS_NOPRIVILEGES), NULL);
			}
			else
			{
				if (hwnd && tray_ready)
					_r_tray_popup (hwnd, &GUID_TrayIcon, flags, _r_app_getname (), _r_locale_getstring (IDS_STATUS_NOPRIVILEGES));
			}
		}

		return ERROR_ACCESS_DENIED;
	}

	if (mask == 0 && src != SOURCE_AUTO)
		mask = _app_regionmask (src);

	mask &= src == SOURCE_AUTO ? REDUCT_MASK_AUTO : REDUCT_MASK_ALL;
	if (!mask)
	{
		if (hwnd && tray_ready && !is_silent && src != SOURCE_AUTO)
			_r_tray_popup (hwnd, &GUID_TrayIcon, flags, APP_DISPLAY_NAME, _r_locale_getstring (IDS_EMPTY_PROFILE));
		return ERROR_INVALID_PARAMETER;
	}

	_app_describeregions (mask, buffer_region, RTL_NUMBER_OF (buffer_region));

	cleanup_in_progress = TRUE;
	if (src == SOURCE_MANUAL)
	{
		if (!_r_show_confirmmessage (hwnd, _r_locale_getstring (IDS_QUESTION), buffer_region, L"IsShowReductConfirmation", FALSE))
		{
			cleanup_in_progress = FALSE;
			return ERROR_CANCELLED;
		}
	}

	if (hwnd && src != SOURCE_CMDLINE)
	{
		PAPP_CLEANUP_CONTEXT ctx = &cleanup_context;
		ctx->src = src;
		ctx->triggers = triggers;
		ctx->mask = mask;
		_r_str_copy (ctx->buffer_region, RTL_NUMBER_OF (ctx->buffer_region), buffer_region);

		DWORD error = timer_ready ? _app_startworker (&cleanup_thread, &_app_cleanupthread, ctx) : ERROR_NOT_READY;
		if (error == ERROR_SUCCESS)
		{
			_app_cleanbutton (hwnd);
			_app_iconredraw (hwnd);
			return ERROR_SUCCESS;
		}

		cleanup_in_progress = FALSE;
		_r_log (LOG_LEVEL_ERROR, NULL, L"Cleanup worker", NULL, error);
		return error;
	}

	prev_cursor = SetCursor (LoadCursorW (NULL, IDC_WAIT));

	result = _app_executecleanup (mask);

	SetCursor (prev_cursor);

	_app_recordcleanup (result, 0);
	_app_finishcleanup (hwnd, src, result, buffer_region, is_silent);
	cleanup_in_progress = FALSE;

	return _app_resultcode (result);
}

VOID _app_memoryclean (
	_In_opt_ HWND hwnd,
	_In_ CLEANUP_SOURCE_ENUM src,
	_In_opt_ ULONG mask
)
{
	_app_memoryclean_ex (hwnd, src, mask, FALSE, 0);
}

static BOOLEAN _app_trayregister (HWND hwnd)
{
	HICON hicon = cleanup_in_progress ? _app_iconcreate_ex (MAXULONG, TRUE) : _app_iconcreate (MAXULONG);
	if (!hicon)
		hicon = _app_iconcreate_ex (MAXULONG, cleanup_in_progress);
	tray_ready = _app_trayadd (hwnd, hicon, APP_DISPLAY_NAME);
	if (tray_ready)
		tray_retries = 0;
	else
		_r_log (LOG_LEVEL_WARNING, NULL, L"Shell_NotifyIconW", NULL, GetLastError ());
	return tray_ready;
}

VOID _app_updateinfo (
	_In_ HWND hwnd,
	_In_ BOOLEAN is_autoclean
)
{
	R_MEMORY_INFO mem_info;
	HICON hicon = NULL;
	BOOLEAN show = _r_wnd_isvisible (hwnd, TRUE);
	APP_MEMORY_SNAPSHOT snapshot;
	BOOLEAN schedule = is_autoclean && !cleanup_in_progress && !shutdown_requested && _r_sys_iselevated ();

	if (!_app_snapshot (&snapshot, (schedule && _app_needsstandby ()) || (show && _app_showstandby ())))
		return;
	mem_info = snapshot.memory;

	if (schedule)
	{
		ULONG triggers;
		ULONG mask = _app_schedule (&snapshot, &triggers);
		if (mask && _app_memoryclean_ex (hwnd, SOURCE_AUTO, mask, FALSE, triggers) != ERROR_SUCCESS)
			_app_schedulefailed ();
	}

	// check previous value/state to prevent unnecessary icon redraw
	ULONG tray_value = _app_trayvalue (&snapshot);
	if (icon_dirty || previous_percent != tray_value || previous_cleaning != cleanup_in_progress)
	{
		hicon = _app_iconcreate_ex (tray_value, cleanup_in_progress);
		if (hicon)
		{
			icon_dirty = FALSE;
			previous_percent = tray_value;
			previous_cleaning = cleanup_in_progress;
		}
	}

	WCHAR page[32] = L"-", cache[32] = L"-", commit[32] = L"-";
	if (snapshot.pagefile_valid && mem_info.page_file.total_bytes)
		_r_str_printf (page, RTL_NUMBER_OF (page), L"%" TEXT (PR_DOUBLE) L"%%", mem_info.page_file.percent_f);
	if (mem_info.system_cache.total_bytes)
		_r_format_bytesize64 (cache, RTL_NUMBER_OF (cache), mem_info.system_cache.used_bytes);
	if (snapshot.committed != MAXULONG)
		_r_str_printf (commit, RTL_NUMBER_OF (commit), L"%lu%%", snapshot.committed);
	if (tray_ready)
	{
		_r_tray_setinfoformat (
			hwnd,
			&GUID_TrayIcon,
			hicon,
			L"%s: %" TEXT (PR_DOUBLE) L"%%\r\n%s: %s\r\n%s: %s\r\n%s: %s",
			_r_locale_getstring (IDS_GROUP_1),
			mem_info.physical_memory.percent_f,
			_r_locale_getstring (IDS_GROUP_2),
			page,
			_r_locale_getstring (IDS_GROUP_3),
			cache,
			_r_locale_getstring (IDS_TRIGGER_COMMIT),
			commit
		);
	}

	if (show)
		_app_overviewupdate (hwnd, &snapshot);
}

VOID CALLBACK _app_timercallback (
	_In_ HWND hwnd,
	_In_ UINT msg,
	_In_ UINT_PTR id_event,
	_In_ ULONG time
)
{
	UNREFERENCED_PARAMETER (msg);
	UNREFERENCED_PARAMETER (time);

	if (id_event != UID)
		return;

	// The existing one-second timer also reaps workers. Never block the UI.
	if (_app_reapworker (&cleanup_thread))
	{
		_app_recordcleanup (cleanup_context.result, cleanup_context.triggers);
		_app_activityadd (&cleanup_context);
		_app_cleanbutton (hwnd);
		if (!shutdown_requested)
			_app_finishcleanup (hwnd, cleanup_context.src, cleanup_context.result, cleanup_context.buffer_region, FALSE);
		cleanup_in_progress = FALSE;
		icon_dirty = TRUE;
	}

	if (shutdown_requested)
	{
		if (!cleanup_in_progress)
			DestroyWindow (hwnd);
		return;
	}

	if (!tray_ready && tray_retries < TRAY_REGISTER_RETRIES)
	{
		++tray_retries;
		if (_app_trayregister (hwnd))
			icon_dirty = TRUE;
		else if (tray_retries == TRAY_REGISTER_RETRIES)
			_r_wnd_toggle (hwnd, TRUE);
	}

	_app_updateinfo (hwnd, TRUE);
}

VOID _app_iconredraw (
	_In_opt_ HWND hwnd
)
{
	icon_dirty = TRUE;
	previous_percent = MAXULONG;

	if (hwnd)
		_app_updateinfo (hwnd, FALSE);
}

VOID _app_hotkeyinit (
	_In_ HWND hwnd
)
{
	LONG hotkey;

	UnregisterHotKey (hwnd, UID);

	if (!_r_config_getboolean (L"HotkeyCleanEnable", FALSE, NULL))
		return;

	hotkey = _r_config_getlong (L"HotkeyClean", MAKEWORD (VK_F1, HOTKEYF_CONTROL), NULL);

	if (!hotkey)
		return;

	if (!RegisterHotKey (hwnd, UID, (HIBYTE (hotkey) & 2) | ((HIBYTE (hotkey) & 4) >> 2) | ((HIBYTE (hotkey) & 1) << 2), LOBYTE (hotkey)))
		_r_show_errormessage (hwnd, L"Could not register hotkey!", NULL, NtLastError (), ET_WINDOWS);
}

INT_PTR CALLBACK SettingsProc (
	_In_ HWND hwnd,
	_In_ UINT msg,
	_In_ WPARAM wparam,
	_In_ LPARAM lparam
)
{
	if (_app_exclusionsmessage (hwnd, msg, wparam))
		return FALSE;

	if (_app_activitymessage (hwnd, msg, wparam))
		return FALSE;

	switch (msg)
	{
		case RM_INITIALIZE:
		{
			INT dialog_id = (INT)wparam;

			switch (dialog_id)
			{
				case IDD_SETTINGS_GENERAL:
				{
					_r_button_setcheck (hwnd, IDC_ALWAYSONTOP_CHK, _r_config_getboolean (L"AlwaysOnTop", FALSE, NULL));
					_r_button_setcheck (hwnd, IDC_LOADONSTARTUP_CHK, _r_autorun_isenabled ());
					_r_button_setcheck (hwnd, IDC_STARTMINIMIZED_CHK, _r_config_getboolean (L"IsStartMinimized", FALSE, NULL));
					_r_button_setcheck (hwnd, IDC_REDUCTCONFIRMATION_CHK, _r_config_getboolean (L"IsShowReductConfirmation", TRUE, NULL));

					if (!_r_sys_iselevated ())
						_r_ctrl_enable (hwnd, IDC_SKIPUACWARNING_CHK, FALSE);

					_r_button_setcheck (hwnd, IDC_SKIPUACWARNING_CHK, _r_skipuac_isenabled ());
					_r_button_setcheck (hwnd, IDC_LOGRESULTS_CHK, _r_config_getboolean (L"LogCleanResults", FALSE, NULL));
					_r_button_setcheck (hwnd, IDC_USEDARKTHEME_CHK, _r_theme_isenabled ());

					_r_locale_enum (hwnd, IDC_LANGUAGE, 0);

					break;
				}

				case IDD_SETTINGS_MEMORY:
				{
					_app_initregions (hwnd);

					_r_button_setcheck (hwnd, IDC_ALLOWSTANDBYLISTCLEANUP_CHK, _r_config_getboolean (L"IsAllowStandbyListCleanup", FALSE, NULL));

					if (!_r_sys_iselevated ())
					{
						_r_ctrl_enable (hwnd, IDC_REGIONS, FALSE);
						_r_ctrl_enable (hwnd, IDC_ALLOWSTANDBYLISTCLEANUP_CHK, FALSE);
						_r_ctrl_enable (hwnd, IDC_AUTOREDUCTENABLE_CHK, FALSE);
						_r_ctrl_enable (hwnd, IDC_AUTOREDUCTINTERVALENABLE_CHK, FALSE);
						_r_ctrl_enable (hwnd, IDC_AUTOREDUCTCOMMITTED_CHK, FALSE);
						_r_ctrl_enable (hwnd, IDC_AUTOREDUCTSTANDBY_CHK, FALSE);
						_r_ctrl_enable (hwnd, IDC_AUTOREDUCTCOOLDOWN_CTRL, FALSE);
						_r_ctrl_enable (hwnd, IDC_AUTOREDUCTCOOLDOWN, FALSE);
						_r_ctrl_enable (hwnd, IDC_HOTKEY_CLEAN_CHK, FALSE);
						_r_ctrl_enable (hwnd, IDC_HOTKEY_CLEAN, FALSE);
					}

					_r_button_setcheck (hwnd, IDC_AUTOREDUCTENABLE_CHK, _r_config_getboolean (L"AutoreductEnable", FALSE, NULL));

					_r_updown_setrange (hwnd, IDC_AUTOREDUCTVALUE, 0, 100);

					_r_updown_setvalue (hwnd, IDC_AUTOREDUCTVALUE, _app_getlimitvalue ());

					_r_button_setcheck (hwnd, IDC_AUTOREDUCTINTERVALENABLE_CHK, _r_config_getboolean (L"AutoreductIntervalEnable", FALSE, NULL));

					_r_updown_setrange (hwnd, IDC_AUTOREDUCTINTERVALVALUE, 1, 1440);

					_r_updown_setvalue (hwnd, IDC_AUTOREDUCTINTERVALVALUE, _app_getintervalvalue ());

					_r_button_setcheck (hwnd, IDC_AUTOREDUCTCOMMITTED_CHK, _r_config_getboolean (L"AutoreductCommittedEnable", FALSE, NULL));
					_r_updown_setrange (hwnd, IDC_AUTOREDUCTCOMMITTEDVALUE, 10, 100);
					_r_updown_setvalue (hwnd, IDC_AUTOREDUCTCOMMITTEDVALUE, _app_getcommittedlimitvalue ());

					_r_button_setcheck (hwnd, IDC_AUTOREDUCTSTANDBY_CHK, _r_config_getboolean (L"AutoreductStandbyEnable", FALSE, NULL));
					_r_updown_setrange (hwnd, IDC_AUTOREDUCTSTANDBYVALUE, 10, 100);
					_r_updown_setvalue (hwnd, IDC_AUTOREDUCTSTANDBYVALUE, _app_getstandbylimitvalue ());

					_r_updown_setrange (hwnd, IDC_AUTOREDUCTCOOLDOWN, 5, 3600);
					_r_updown_setvalue (hwnd, IDC_AUTOREDUCTCOOLDOWN, _app_getcooldownvalue ());

					_r_button_setcheck (hwnd, IDC_HOTKEY_CLEAN_CHK, _r_config_getboolean (L"HotkeyCleanEnable", FALSE, NULL));

					if (!_r_button_ischecked (hwnd, IDC_HOTKEY_CLEAN_CHK))
						_r_ctrl_enable (hwnd, IDC_HOTKEY_CLEAN, FALSE);

					_r_hotkey_set (hwnd, IDC_HOTKEY_CLEAN, _r_config_getlong (L"HotkeyClean", MAKEWORD (VK_F1, HOTKEYF_CONTROL), NULL));

					_r_wnd_sendcommand (hwnd, IDC_AUTOREDUCTENABLE_CHK, 0);
					_r_wnd_sendcommand (hwnd, IDC_AUTOREDUCTINTERVALENABLE_CHK, 0);
					_r_wnd_sendcommand (hwnd, IDC_AUTOREDUCTCOMMITTED_CHK, 0);
					_r_wnd_sendcommand (hwnd, IDC_AUTOREDUCTSTANDBY_CHK, 0);
					_r_wnd_sendcommand (hwnd, IDC_HOTKEY_CLEAN_CHK, 0);

					break;
				}

				case IDD_SETTINGS_TRAY:
				{
					_r_updown_setrange (hwnd, IDC_TRAYLEVELWARNING, 0, 100);
					_r_updown_setvalue (hwnd, IDC_TRAYLEVELWARNING, _app_getwarningvalue ());

					_r_updown_setrange (hwnd, IDC_TRAYLEVELDANGER, 0, 100);
					_r_updown_setvalue (hwnd, IDC_TRAYLEVELDANGER, _app_getdangervalue ());

					_r_combobox_setcurrentitem (hwnd, IDC_TRAYACTIONSC, _r_config_getlong (L"TrayActionDc", 0, NULL));
					_r_combobox_setcurrentitem (hwnd, IDC_TRAYACTIONMC, _r_config_getlong (L"TrayActionMc", 1, NULL));

					_r_button_setcheck (hwnd, IDC_SHOW_CLEAN_RESULT_CHK, _r_config_getboolean (L"BalloonCleanResults", TRUE, NULL));
					_r_button_setcheck (hwnd, IDC_NOTIFICATIONSOUND_CHK, _r_config_getboolean (L"IsNotificationsSound", TRUE, NULL));

					_r_combobox_setcurrentitem (hwnd, IDC_TRAYMETRIC, _app_traymetric ());

					break;
				}
			}

			break;
		}

		case RM_LOCALIZE:
		{
			INT dialog_id = (INT)wparam;

			// localize titles
			_r_ctrl_setstringformat (hwnd, IDC_TITLE_1, L"%s:", _r_locale_getstring (IDS_TITLE_1));
			_r_ctrl_setstringformat (hwnd, IDC_TITLE_2, L"%s: (Language)", _r_locale_getstring (IDS_TITLE_2));
			_r_ctrl_setstringformat (hwnd, IDC_TITLE_3, L"%s:", _r_locale_getstring (IDS_TITLE_3));
			_r_ctrl_setstringformat (hwnd, IDC_TITLE_4, L"%s:", _r_locale_getstring (IDS_TITLE_4));
			_r_ctrl_setstringformat (hwnd, IDC_TITLE_5, L"%s:", _r_locale_getstring (IDS_TITLE_5));
			_r_ctrl_setstringformat (hwnd, IDC_TITLE_7, L"%s:", _r_locale_getstring (IDS_TITLE_7));
			_r_ctrl_setstringformat (hwnd, IDC_TITLE_8, L"%s:", _r_locale_getstring (IDS_TITLE_8));
			_r_ctrl_setstringformat (hwnd, IDC_TITLE_9, L"%s:", _r_locale_getstring (IDS_TITLE_9));

			switch (dialog_id)
			{
				case IDD_SETTINGS_GENERAL:
				{
					_r_ctrl_setstring (hwnd, IDC_ALWAYSONTOP_CHK, _r_locale_getstring (IDS_ALWAYSONTOP_CHK));
					_r_ctrl_setstring (hwnd, IDC_LOADONSTARTUP_CHK, _r_locale_getstring (IDS_LOADONSTARTUP_CHK));
					_r_ctrl_setstring (hwnd, IDC_STARTMINIMIZED_CHK, _r_locale_getstring (IDS_STARTMINIMIZED_CHK));
					_r_ctrl_setstring (hwnd, IDC_REDUCTCONFIRMATION_CHK, _r_locale_getstring (IDS_REDUCTCONFIRMATION_CHK));
					_r_ctrl_setstring (hwnd, IDC_SKIPUACWARNING_CHK, _r_locale_getstring (IDS_SKIPUACWARNING_CHK));
					_r_ctrl_setstring (hwnd, IDC_LOGRESULTS_CHK, _r_locale_getstring (IDS_LOGRESULTS_CHK));
					_r_ctrl_setstring (hwnd, IDC_USEDARKTHEME_CHK, _r_locale_getstring (IDS_USEDARKTHEME));
					_r_ctrl_setstring (hwnd, IDC_LANGUAGE_HINT, _r_locale_getstring (IDS_LANGUAGE_HINT));

					break;
				}

				case IDD_SETTINGS_MEMORY:
				{
					_app_localizeregions (hwnd);

					_r_ctrl_setstring (hwnd, IDC_ALLOWSTANDBYLISTCLEANUP_CHK, _r_locale_getstring (IDS_ALLOWSTANDBYLISTCLEANUP_CHK));
					_r_ctrl_setstring (hwnd, IDC_AUTOREDUCTENABLE_CHK, _r_locale_getstring (IDS_AUTOREDUCTENABLE_CHK));
					_r_ctrl_setstring (hwnd, IDC_AUTOREDUCTINTERVALENABLE_CHK, _r_locale_getstring (IDS_AUTOREDUCTINTERVALENABLE_CHK));
					_r_ctrl_setstring (hwnd, IDC_AUTOREDUCTCOMMITTED_CHK, _r_locale_getstring (IDS_AUTOREDUCTCOMMITTED_CHK));
					_r_ctrl_setstring (hwnd, IDC_AUTOREDUCTSTANDBY_CHK, _r_locale_getstring (IDS_AUTOREDUCTSTANDBY_CHK));
					_r_ctrl_setstring (hwnd, IDC_AUTOREDUCTCOOLDOWN_HINT, _r_locale_getstring (IDS_AUTOREDUCTCOOLDOWN_HINT));
					_r_ctrl_setstring (hwnd, IDC_HOTKEY_CLEAN_CHK, _r_locale_getstring (IDS_HOTKEY_CLEAN_CHK));

					break;
				}

				case IDD_SETTINGS_TRAY:
				{
					LPCWSTR string;

					_r_ctrl_setstring (hwnd, IDC_TRAYLEVELWARNING_HINT, _r_locale_getstring (IDS_TRAYLEVELWARNING_HINT));
					_r_ctrl_setstring (hwnd, IDC_TRAYLEVELDANGER_HINT, _r_locale_getstring (IDS_TRAYLEVELDANGER_HINT));

					_r_ctrl_setstring (hwnd, IDC_TRAYACTIONSC_HINT, _r_locale_getstring (IDS_TRAYACTIONSC_HINT));
					_r_ctrl_setstring (hwnd, IDC_TRAYACTIONMC_HINT, _r_locale_getstring (IDS_TRAYACTIONMC_HINT));

					_r_combobox_clear (hwnd, IDC_TRAYACTIONSC);
					_r_combobox_clear (hwnd, IDC_TRAYACTIONMC);

					for (INT i = 0; i < 3; i++)
					{
						string = _r_locale_getstring (IDS_TRAY_ACTION_1 + i);

						_r_combobox_insertitem (hwnd, IDC_TRAYACTIONSC, i, string, i);
						_r_combobox_insertitem (hwnd, IDC_TRAYACTIONMC, i, string, i);
					}

					_r_combobox_setcurrentitembylparam (hwnd, IDC_TRAYACTIONSC, _r_config_getlong (L"TrayActionDc", 0, NULL));
					_r_combobox_setcurrentitembylparam (hwnd, IDC_TRAYACTIONMC, _r_config_getlong (L"TrayActionMc", 1, NULL));

					_r_ctrl_setstring (hwnd, IDC_SHOW_CLEAN_RESULT_CHK, _r_locale_getstring (IDS_SHOW_CLEAN_RESULT_CHK));
					_r_ctrl_setstring (hwnd, IDC_NOTIFICATIONSOUND_CHK, _r_locale_getstring (IDS_NOTIFICATIONSOUND_CHK));

					_r_ctrl_setstring (hwnd, IDC_TRAYMETRIC_HINT, _r_locale_getstring (IDS_TRAYMETRIC_HINT));

					_r_combobox_clear (hwnd, IDC_TRAYMETRIC);
					_r_combobox_insertitem (hwnd, IDC_TRAYMETRIC, TRAY_METRIC_RAM, _r_locale_getstring (IDS_GROUP_1), TRAY_METRIC_RAM);
					_r_combobox_insertitem (hwnd, IDC_TRAYMETRIC, TRAY_METRIC_COMMIT, _r_locale_getstring (IDS_VIEW_COMMIT), TRAY_METRIC_COMMIT);
					_r_combobox_insertitem (hwnd, IDC_TRAYMETRIC, TRAY_METRIC_PAGEFILE, _r_locale_getstring (IDS_GROUP_2), TRAY_METRIC_PAGEFILE);
					_r_combobox_setcurrentitembylparam (hwnd, IDC_TRAYMETRIC, _app_traymetric ());

					break;
				}
			}

			break;
		}

		case WM_NOTIFY:
		{
			LPNMHDR nmlp = (LPNMHDR)lparam;

			switch (nmlp->code)
			{
				case NM_CUSTOMDRAW:
				{
					LPNMLVCUSTOMDRAW lpnmlv = (LPNMLVCUSTOMDRAW)lparam;
					COLORREF clr;

					switch (lpnmlv->nmcd.dwDrawStage)
					{
						case CDDS_PREPAINT:
						{
							SetWindowLongPtrW (hwnd, DWLP_MSGRESULT, CDRF_NOTIFYITEMDRAW);

							return CDRF_NOTIFYITEMDRAW;
						}

						case CDDS_ITEMPREPAINT:
						{
							LONG_PTR value = CDRF_DODEFAULT;

							if (lpnmlv->nmcd.hdr.idFrom == IDC_REGIONS)
							{
								if (lpnmlv->nmcd.lItemlParam == REDUCT_MODIFIEDFILECACHE && _app_regionsource (hwnd) == SOURCE_AUTO)
								{
									lpnmlv->clrText = _r_theme_isenabled () ? WND_GRAYTEXT_CLR : GetSysColor (COLOR_GRAYTEXT);
									value = CDRF_NEWFONT;
								}
								else if (_r_sys_isosversionlower (WINDOWS_8_1) && (lpnmlv->nmcd.lItemlParam & REDUCT_REGISTRYCACHE) == REDUCT_REGISTRYCACHE)
								{
									clr = _r_theme_isenabled () ? WND_GRAYTEXT_CLR : GetSysColor (COLOR_GRAYTEXT);

									lpnmlv->clrText = _r_dc_getcolorbrightness (clr);
									lpnmlv->clrTextBk = clr;

									value = CDRF_NEWFONT;
								}

								if (_r_sys_isosversionlower (WINDOWS_10) && (lpnmlv->nmcd.lItemlParam & REDUCT_COMBINEMEMORYLISTS) == REDUCT_COMBINEMEMORYLISTS)
								{
									clr = _r_theme_isenabled () ? WND_GRAYTEXT_CLR : GetSysColor (COLOR_GRAYTEXT);

									lpnmlv->clrText = _r_dc_getcolorbrightness (clr);
									lpnmlv->clrTextBk = clr;

									value = CDRF_NEWFONT;
								}
							}

							SetWindowLongPtrW (hwnd, DWLP_MSGRESULT, value);

							return value;
						}
					}

					break;
				}

				case LVN_ITEMCHANGED:
				{
					_app_regionchanged (hwnd, (LPNMLISTVIEW)lparam);
					break;
				}

				case LVN_GETINFOTIPW:
				{
					_app_regioninfotip (hwnd, (LPNMLVGETINFOTIPW)lparam);
					break;
				}
			}

			break;
		}

		case WM_VSCROLL:
		case WM_HSCROLL:
		{
			LONG value;
			INT ctrl_id;
			BOOLEAN is_stylechanged = FALSE;

			ctrl_id = GetDlgCtrlID ((HWND)lparam);

			if (ctrl_id == IDC_AUTOREDUCTVALUE)
			{
				value = _r_updown_getvalue (hwnd, ctrl_id);

				_r_config_setlong (L"AutoreductValue", value, NULL);
			}
			else if (ctrl_id == IDC_AUTOREDUCTINTERVALVALUE)
			{
				value = _r_updown_getvalue (hwnd, ctrl_id);

				_r_config_setlong (L"AutoreductIntervalValue", value, NULL);
			}
			else if (ctrl_id == IDC_TRAYLEVELWARNING)
			{
				value = _r_updown_getvalue (hwnd, ctrl_id);

				_r_config_setlong (L"TrayLevelWarning", value, NULL);

				is_stylechanged = TRUE;
			}
			else if (ctrl_id == IDC_TRAYLEVELDANGER)
			{
				value = _r_updown_getvalue (hwnd, ctrl_id);

				_r_config_setlong (L"TrayLevelDanger", value, NULL);

				is_stylechanged = TRUE;
			}
			else if (ctrl_id == IDC_AUTOREDUCTCOOLDOWN)
			{
				value = _r_calc_clamp (_r_updown_getvalue (hwnd, ctrl_id), 5, 3600);

				_r_config_setlong (L"AutoreductCooldown", value, NULL);
			}
			else if (ctrl_id == IDC_AUTOREDUCTCOMMITTEDVALUE)
			{
				value = _r_calc_clamp (_r_updown_getvalue (hwnd, ctrl_id), 10, 100);

				_r_config_setlong (L"AutoreductCommittedValue", value, NULL);
			}
			else if (ctrl_id == IDC_AUTOREDUCTSTANDBYVALUE)
			{
				value = _r_calc_clamp (_r_updown_getvalue (hwnd, ctrl_id), 10, 100);

				_r_config_setlong (L"AutoreductStandbyValue", value, NULL);
			}

			if (is_stylechanged)
			{
				_app_iconredraw (_r_app_gethwnd ());

				_r_listview_redraw (_r_app_gethwnd (), IDC_LISTVIEW);
			}

			break;
		}

		case WM_COMMAND:
		{
			INT ctrl_id = LOWORD (wparam);
			INT notify_code = HIWORD (wparam);

			switch (ctrl_id)
			{
				case IDC_REGIONS_MANUAL:
				case IDC_REGIONS_AUTO:
				case IDC_REGIONS_HOTKEY:
				{
					if (notify_code == BN_CLICKED)
						_app_refreshregions (hwnd);
					break;
				}

				case IDC_AUTOREDUCTVALUE_CTRL:
				{
					if (notify_code == EN_KILLFOCUS && GetWindowTextLengthW ((HWND)lparam) > 0)
					{
						LONG value = _r_calc_clamp (_r_updown_getvalue (hwnd, IDC_AUTOREDUCTVALUE), 0, 100);

						_r_config_setlong (L"AutoreductValue", value, NULL);
					}

					break;
				}

				case IDC_AUTOREDUCTINTERVALVALUE_CTRL:
				{
					if (notify_code == EN_KILLFOCUS && GetWindowTextLengthW ((HWND)lparam) > 0)
					{
						LONG value = _r_calc_clamp (_r_updown_getvalue (hwnd, IDC_AUTOREDUCTINTERVALVALUE), 1, 1440);

						_r_config_setlong (L"AutoreductIntervalValue", value, NULL);
					}

					break;
				}

				case IDC_TRAYLEVELWARNING_CTRL:
				case IDC_TRAYLEVELDANGER_CTRL:
				{
					if (notify_code == EN_KILLFOCUS && GetWindowTextLengthW ((HWND)lparam) > 0)
					{
						if (ctrl_id == IDC_TRAYLEVELWARNING_CTRL)
						{
							_r_config_setlong (L"TrayLevelWarning", _r_calc_clamp (_r_updown_getvalue (hwnd, IDC_TRAYLEVELWARNING), 0, 100), NULL);
						}
						else if (ctrl_id == IDC_TRAYLEVELDANGER_CTRL)
						{
							_r_config_setlong (L"TrayLevelDanger", _r_calc_clamp (_r_updown_getvalue (hwnd, IDC_TRAYLEVELDANGER), 0, 100), NULL);
						}

						_app_iconredraw (_r_app_gethwnd ());

						_r_listview_redraw (_r_app_gethwnd (), IDC_LISTVIEW);
					}

					break;
				}

				case IDC_ALWAYSONTOP_CHK:
				{
					BOOLEAN is_enable = _r_button_ischecked (hwnd, ctrl_id);

					_r_config_setboolean (L"AlwaysOnTop", is_enable, NULL);

					_r_wnd_top (_r_app_gethwnd (), is_enable);

					break;
				}

				case IDC_LOADONSTARTUP_CHK:
				{
					BOOLEAN is_enable = _r_button_ischecked (hwnd, ctrl_id);

					_r_autorun_enable (hwnd, is_enable);

					is_enable = _r_autorun_isenabled ();

					_r_button_setcheck (hwnd, ctrl_id, is_enable);

					break;
				}

				case IDC_STARTMINIMIZED_CHK:
				{
					BOOLEAN is_enable = _r_button_ischecked (hwnd, ctrl_id);

					_r_config_setboolean (L"IsStartMinimized", is_enable, NULL);

					break;
				}

				case IDC_REDUCTCONFIRMATION_CHK:
				{
					BOOLEAN is_enable = _r_button_ischecked (hwnd, ctrl_id);

					_r_config_setboolean (L"IsShowReductConfirmation", is_enable, NULL);

					break;
				}

				case IDC_SKIPUACWARNING_CHK:
				{
					BOOLEAN is_enable = _r_button_ischecked (hwnd, ctrl_id);

					_r_skipuac_enable (hwnd, is_enable);

					is_enable = _r_skipuac_isenabled ();

					_r_button_setcheck (hwnd, ctrl_id, is_enable);

					break;
				}

				case IDC_USEDARKTHEME_CHK:
				{
					BOOLEAN is_enable = _r_button_ischecked (hwnd, ctrl_id);
					HWND hsettings = _r_settings_getwindow ();

					_r_theme_enable (_r_app_gethwnd (), is_enable);

					if (hsettings)
						_r_theme_initialize (hsettings, is_enable);

					break;
				}

				case IDC_LANGUAGE:
				{
					if (notify_code == CBN_SELCHANGE)
						_r_locale_apply (hwnd, ctrl_id, 0);

					break;
				}

				case IDC_AUTOREDUCTENABLE_CHK:
				{
					HWND hbuddy;
					BOOLEAN is_ctrl_enabled = _r_ctrl_isenabled (hwnd, ctrl_id);
					BOOLEAN is_checked = _r_button_ischecked (hwnd, ctrl_id);
					BOOLEAN is_active = (is_ctrl_enabled && is_checked);

					hbuddy = _r_updown_getbuddy (hwnd, IDC_AUTOREDUCTVALUE);

					if (hbuddy)
						_r_ctrl_enable (hbuddy, 0, is_active);

					_r_ctrl_enable (hwnd, IDC_AUTOREDUCTVALUE, is_active);

					if (is_ctrl_enabled)
						_r_config_setboolean (L"AutoreductEnable", is_checked, NULL);

					break;
				}

				case IDC_AUTOREDUCTINTERVALENABLE_CHK:
				{
					HWND hbuddy;
					BOOLEAN is_ctrl_enabled = _r_ctrl_isenabled (hwnd, ctrl_id);
					BOOLEAN is_checked = _r_button_ischecked (hwnd, ctrl_id);
					BOOLEAN is_active = (is_ctrl_enabled && is_checked);

					hbuddy = _r_updown_getbuddy (hwnd, IDC_AUTOREDUCTINTERVALVALUE);

					if (hbuddy)
						_r_ctrl_enable (hbuddy, 0, is_active);

					_r_ctrl_enable (hwnd, IDC_AUTOREDUCTINTERVALVALUE, is_active);

					if (is_ctrl_enabled)
					{
						BOOLEAN was_enabled = _r_config_getboolean (L"AutoreductIntervalEnable", FALSE, NULL);

						_r_config_setboolean (L"AutoreductIntervalEnable", is_checked, NULL);

						if (is_checked && !was_enabled)
							_app_resetautoreductinterval ();
					}

					break;
				}

				case IDC_HOTKEY_CLEAN_CHK:
				{
					BOOLEAN is_ctrl_enabled = _r_ctrl_isenabled (hwnd, ctrl_id);
					BOOLEAN is_checked = _r_button_ischecked (hwnd, ctrl_id);
					BOOLEAN is_active = (is_ctrl_enabled && is_checked);

					_r_ctrl_enable (hwnd, IDC_HOTKEY_CLEAN, is_active);

					if (is_ctrl_enabled)
					{
						_r_config_setboolean (L"HotkeyCleanEnable", is_checked, NULL);

						_app_hotkeyinit (_r_app_gethwnd ());
					}

					break;
				}

				case IDC_HOTKEY_CLEAN:
				{
					if (!_r_button_ischecked (hwnd, IDC_HOTKEY_CLEAN_CHK))
						break;

					if (notify_code == EN_CHANGE)
					{
						_r_config_setlong (L"HotkeyClean", _r_hotkey_get (hwnd, ctrl_id), NULL);

						_app_hotkeyinit (_r_app_gethwnd ());
					}

					break;
				}

				case IDC_TRAYACTIONSC:
				{
					if (notify_code == CBN_SELCHANGE)
						_r_config_setlong (L"TrayActionDc", _r_combobox_getcurrentitem (hwnd, ctrl_id), NULL);

					break;
				}

				case IDC_TRAYACTIONMC:
				{
					if (notify_code == CBN_SELCHANGE)
						_r_config_setlong (L"TrayActionMc", _r_combobox_getcurrentitem (hwnd, ctrl_id), NULL);

					break;
				}

				case IDC_TRAYMETRIC:
				{
					if (notify_code == CBN_SELCHANGE)
					{
						_r_config_setulong (L"TrayMetric", _r_calc_clamp ((ULONG)_r_combobox_getcurrentitem (hwnd, ctrl_id), TRAY_METRIC_RAM, TRAY_METRIC_PAGEFILE), NULL);
						_app_iconredraw (_r_app_gethwnd ());
					}

					break;
				}

				case IDC_SHOW_CLEAN_RESULT_CHK:
				{
					_r_config_setboolean (L"BalloonCleanResults", _r_button_ischecked (hwnd, ctrl_id), NULL);
					break;
				}

				case IDC_NOTIFICATIONSOUND_CHK:
				{
					_r_config_setboolean (L"IsNotificationsSound", _r_button_ischecked (hwnd, ctrl_id), NULL);
					break;
				}

				case IDC_ALLOWSTANDBYLISTCLEANUP_CHK:
				{
					_r_config_setboolean (L"IsAllowStandbyListCleanup", _r_button_ischecked (hwnd, ctrl_id), NULL);
					break;
				}

				case IDC_LOGRESULTS_CHK:
				{
					_r_config_setboolean (L"LogCleanResults", _r_button_ischecked (hwnd, ctrl_id), NULL);
					break;
				}

				case IDC_AUTOREDUCTCOOLDOWN_CTRL:
				{
					if (notify_code == EN_KILLFOCUS && GetWindowTextLengthW ((HWND)lparam) > 0)
					{
						LONG value = _r_calc_clamp (_r_updown_getvalue (hwnd, IDC_AUTOREDUCTCOOLDOWN), 5, 3600);

						_r_config_setlong (L"AutoreductCooldown", value, NULL);
					}

					break;
				}

				case IDC_AUTOREDUCTCOMMITTEDVALUE_CTRL:
				{
					if (notify_code == EN_KILLFOCUS && GetWindowTextLengthW ((HWND)lparam) > 0)
					{
						LONG value = _r_calc_clamp (_r_updown_getvalue (hwnd, IDC_AUTOREDUCTCOMMITTEDVALUE), 10, 100);

						_r_config_setlong (L"AutoreductCommittedValue", value, NULL);
					}

					break;
				}

				case IDC_AUTOREDUCTSTANDBYVALUE_CTRL:
				{
					if (notify_code == EN_KILLFOCUS && GetWindowTextLengthW ((HWND)lparam) > 0)
					{
						LONG value = _r_calc_clamp (_r_updown_getvalue (hwnd, IDC_AUTOREDUCTSTANDBYVALUE), 10, 100);

						_r_config_setlong (L"AutoreductStandbyValue", value, NULL);
					}

					break;
				}

				case IDC_AUTOREDUCTCOMMITTED_CHK:
				{
					HWND hbuddy;
					BOOLEAN is_ctrl_enabled = _r_ctrl_isenabled (hwnd, ctrl_id);
					BOOLEAN is_checked = _r_button_ischecked (hwnd, ctrl_id);
					BOOLEAN is_active = (is_ctrl_enabled && is_checked);

					hbuddy = _r_updown_getbuddy (hwnd, IDC_AUTOREDUCTCOMMITTEDVALUE);

					if (hbuddy)
						_r_ctrl_enable (hbuddy, 0, is_active);

					_r_ctrl_enable (hwnd, IDC_AUTOREDUCTCOMMITTEDVALUE, is_active);

					if (is_ctrl_enabled)
						_r_config_setboolean (L"AutoreductCommittedEnable", is_checked, NULL);

					break;
				}

				case IDC_AUTOREDUCTSTANDBY_CHK:
				{
					HWND hbuddy;
					BOOLEAN is_ctrl_enabled = _r_ctrl_isenabled (hwnd, ctrl_id);
					BOOLEAN is_checked = _r_button_ischecked (hwnd, ctrl_id);
					BOOLEAN is_active = (is_ctrl_enabled && is_checked);

					hbuddy = _r_updown_getbuddy (hwnd, IDC_AUTOREDUCTSTANDBYVALUE);

					if (hbuddy)
						_r_ctrl_enable (hbuddy, 0, is_active);

					_r_ctrl_enable (hwnd, IDC_AUTOREDUCTSTANDBYVALUE, is_active);

					if (is_ctrl_enabled)
						_r_config_setboolean (L"AutoreductStandbyEnable", is_checked, NULL);

					break;
				}
			}

			break;
		}
	}

	return FALSE;
}

VOID _app_initialize (
	_In_opt_ HWND hwnd
)
{
	ULONG privileges[] = {
		SE_PROF_SINGLE_PROCESS_PRIVILEGE,
		SE_INCREASE_QUOTA_PRIVILEGE,
	};

	if (_r_sys_iselevated ())
	{
		NTSTATUS status = _r_sys_setprocessprivilege (hwnd, NtCurrentProcess (), privileges, RTL_NUMBER_OF (privileges), TRUE);
		if (status != STATUS_SUCCESS)
			_r_log (LOG_LEVEL_WARNING, NULL, L"NtAdjustPrivilegesToken", NULL, status);
	}
	else
	{
		if (hwnd)
			_r_button_setshield (hwnd, IDC_CLEAN, TRUE);
	}

	if (!hwnd)
		return;

	_r_button_setmargins (hwnd, IDC_CLEAN, _r_dc_getwindowdpi (hwnd));

	// configure listview
	_r_listview_setstyle (hwnd, IDC_LISTVIEW, LVS_EX_FULLROWSELECT | LVS_EX_INFOTIP | LVS_EX_LABELTIP | LVS_EX_DOUBLEBUFFER, TRUE);

	_r_listview_addcolumn (hwnd, IDC_LISTVIEW, 0, NULL, 10, LVCFMT_RIGHT);
	_r_listview_addcolumn (hwnd, IDC_LISTVIEW, 1, NULL, 10, LVCFMT_LEFT);

	// settings
	_r_settings_addpage (IDD_SETTINGS_GENERAL, IDS_SETTINGS_GENERAL);
	_r_settings_addpage (IDD_SETTINGS_MEMORY, IDS_SETTINGS_MEMORY);
	_r_settings_addpage (IDD_SETTINGS_ACTIVITY, IDS_ACTIVITY);
	_r_settings_addpage (IDD_SETTINGS_EXCLUSIONS, IDS_EXCLUSIONS);
	_r_settings_addpage (IDD_SETTINGS_TRAY, IDS_SETTINGS_TRAY);
}

INT_PTR CALLBACK DlgProc (
	_In_ HWND hwnd,
	_In_ UINT msg,
	_In_ WPARAM wparam,
	_In_ LPARAM lparam
)
{
	switch (msg)
	{
		case WM_INITDIALOG:
		{
			_r_app_sethwnd (hwnd); // HACK!!!

			_app_initialize (hwnd);
			previous_percent = MAXULONG;
			_app_resetautoreductinterval ();
			timer_ready = _r_sys_settimer (hwnd, UID, TIMER, &_app_timercallback) != 0;
			if (!timer_ready)
				_r_log (LOG_LEVEL_ERROR, NULL, L"SetTimer", NULL, GetLastError ());

			break;
		}

		case WM_DESTROY:
		{
			KillTimer (hwnd, UID);
			UnregisterHotKey (hwnd, UID);

			if (tray_ready)
				_r_tray_destroy (hwnd, &GUID_TrayIcon);
			tray_ready = FALSE;

			_app_icondestroy ();

			PostQuitMessage (0);

			break;
		}

		case RM_INITIALIZE:
		{
			_app_iconinit (_r_dc_gettaskbardpi ());

			tray_retries = 0;
			_app_trayregister (hwnd);

			_app_iconredraw (hwnd);

			break;
		}

		case RM_INITIALIZE_POST:
		{
			if (_r_sys_iselevated ())
				_app_hotkeyinit (hwnd);

			break;
		}

		case RM_TASKBARCREATED:
		{
			_app_iconinit (_r_dc_gettaskbardpi ());

			tray_retries = 0;
			_app_trayregister (hwnd);

			_app_iconredraw (hwnd);

			break;
		}

		case RM_LOCALIZE:
		{
			// localize menu
			HMENU hmenu;

			hmenu = GetMenu (hwnd);

			if (hmenu)
			{
				_r_menu_setitemtext (hmenu, 0, TRUE, _r_locale_getstring (IDS_FILE));
				_r_menu_setitemtext (hmenu, 1, TRUE, _r_locale_getstring (IDS_VIEW));
				_r_menu_setitemtext (hmenu, 2, TRUE, _r_locale_getstring (IDS_HELP));

				_r_menu_setitemtextformat (hmenu, IDM_SETTINGS, FALSE, L"%s...\tF2", _r_locale_getstring (IDS_SETTINGS));
				_r_menu_setitemtext (hmenu, IDM_EXIT, FALSE, _r_locale_getstring (IDS_EXIT));
				_r_menu_setitemtext (hmenu, IDM_WEBSITE, FALSE, _r_locale_getstring (IDS_WEBSITE));
				_r_menu_setitemtextformat (hmenu, IDM_ABOUT, FALSE, L"%s\tF1", _r_locale_getstring (IDS_ABOUT));
			}

			_app_overviewbuild (hwnd, 0);
			_app_updateinfo (hwnd, FALSE);
			_app_cleanbutton (hwnd);

			break;
		}

		case WM_DPICHANGED:
		{
			_app_iconinit (_r_dc_gettaskbardpi ());
			_app_iconredraw (hwnd);

			_app_overviewsize (hwnd);

			if (!_r_sys_iselevated ())
				_r_button_setmargins (hwnd, IDC_CLEAN, LOWORD (wparam));

			break;
		}

		case WM_PAINT:
		{
			PAINTSTRUCT ps;
			HDC hdc;

			hdc = BeginPaint (hwnd, &ps);

			if (!hdc)
				break;

			_r_dc_drawwindow (hdc, hwnd, TRUE);

			EndPaint (hwnd, &ps);

			break;
		}

		case WM_HOTKEY:
		{
			if (wparam == UID)
				_app_memoryclean (hwnd, SOURCE_HOTKEY, 0);

			break;
		}

		case WM_SHOWWINDOW:
		{
			if (wparam)
				PostMessageW (hwnd, WM_REFRESH_OVERVIEW, 0, 0);

			break;
		}

		case WM_REFRESH_OVERVIEW:
			_app_iconredraw (hwnd);
			break;

		case WM_NOTIFY:
		{
			LPNMHDR nmlp = (LPNMHDR)lparam;

			switch (nmlp->code)
			{
				case NM_CUSTOMDRAW:
				{
					LPNMLVCUSTOMDRAW lpnmlv = (LPNMLVCUSTOMDRAW)lparam;
					LONG_PTR result = CDRF_DODEFAULT;
					ULONG value;

					if (nmlp->idFrom != IDC_LISTVIEW)
						break;

					switch (lpnmlv->nmcd.dwDrawStage)
					{
						case CDDS_PREPAINT:
						{
							result = (CDRF_NOTIFYPOSTPAINT | CDRF_NOTIFYITEMDRAW);
							break;
						}

						case CDDS_ITEMPREPAINT:
						{
							value = (ULONG)lpnmlv->nmcd.lItemlParam;
							if (value > 100)
								break;

							if (value >= _app_getdangervalue ())
							{
								lpnmlv->clrText = TRAY_COLOR_DANGER;

								result = (CDRF_NOTIFYPOSTPAINT | CDRF_NEWFONT);
							}
							else if (value >= _app_getwarningvalue ())
							{
								lpnmlv->clrText = TRAY_COLOR_WARNING;

								result = (CDRF_NOTIFYPOSTPAINT | CDRF_NEWFONT);
							}

							break;
						}
					}

					SetWindowLongPtrW (hwnd, DWLP_MSGRESULT, result);

					return result;
				}
			}

			break;
		}

		case RM_TRAYICON:
		{
			switch (LOWORD (lparam))
			{
				case NIN_KEYSELECT:
				{
					if (GetForegroundWindow () != hwnd)
						_r_wnd_toggle (hwnd, TRUE);

					break;
				}

				case WM_LBUTTONUP:
				case WM_MBUTTONUP:
				{
					LONG action;

					if (LOWORD (lparam) == WM_MBUTTONUP)
					{
						action = _r_config_getlong (L"TrayActionMc", 1, NULL);
					}
					else
					{
						action = _r_config_getlong (L"TrayActionDc", 0, NULL);
					}

					switch (action)
					{
						case 1:
						{
							_app_memoryclean (hwnd, SOURCE_MANUAL, 0);
							break;
						}

						case 2:
						{
							_r_sys_createprocess (L"taskmgr.exe", NULL, NULL, FALSE);
							break;
						}

						default:
						{
							_r_wnd_toggle (hwnd, FALSE);
							break;
						}
					}

					SetForegroundWindow (hwnd);

					break;
				}

				case WM_CONTEXTMENU:
				{
					HMENU hmenu, hsubmenu;

					SetForegroundWindow (hwnd); // don't touch

					hmenu = LoadMenuW (_r_sys_getimagebase (), MAKEINTRESOURCE (IDM_TRAY));

					if (!hmenu)
						break;

					hsubmenu = GetSubMenu (hmenu, 0);

					if (!hsubmenu)
					{
						DestroyMenu (hmenu);
						break;
					}

					// localize
					_r_menu_setitemtext (hsubmenu, IDM_TRAY_SHOW, FALSE, _r_locale_getstring (IDS_TRAY_SHOW));
					_r_menu_setitemtextformat (hsubmenu, IDM_TRAY_CLEAN, FALSE, L"%s...", _r_locale_getstring (IDS_CLEAN));
					_r_menu_setitemtextformat (hsubmenu, IDM_TRAY_SETTINGS, FALSE, L"%s...", _r_locale_getstring (IDS_SETTINGS));
					_r_menu_setitemtext (hsubmenu, IDM_TRAY_EXIT, FALSE, _r_locale_getstring (IDS_EXIT));

					_r_menu_popup (hsubmenu, hwnd, NULL, TRUE);

					DestroyMenu (hmenu);

					break;
				}
			}

			break;
		}

		case WM_COMMAND:
		{
			INT ctrl_id = LOWORD (wparam);

			if (ctrl_id >= IDM_VIEW_RAM && ctrl_id <= IDM_VIEW_COMMIT)
			{
				_app_overviewbuild (hwnd, ctrl_id);
				_app_updateinfo (hwnd, FALSE);
				break;
			}

			switch (ctrl_id)
			{
				case IDM_SETTINGS:
				case IDM_TRAY_SETTINGS:
				{
					_r_settings_createwindow (hwnd, &SettingsProc, 0);
					break;
				}

				case IDM_EXIT:
				case IDM_TRAY_EXIT:
				{
					shutdown_requested = TRUE;
					if (!cleanup_in_progress)
						DestroyWindow (hwnd);
					break;
				}

				case IDCANCEL: // process Esc key
				case IDM_TRAY_SHOW:
				{
					_r_wnd_toggle (hwnd, FALSE);
					break;
				}

				case IDOK: // process Enter key
				case IDC_CLEAN:
				case IDM_TRAY_CLEAN:
				{
					if (_r_sys_iselevated ())
					{
						_app_memoryclean (hwnd, SOURCE_MANUAL, 0);
					}
					else
					{
						if (_r_app_runasadmin ())
						{
							DestroyWindow (hwnd);
						}
						else
						{
							_r_show_message (hwnd, MB_OK | MB_ICONSTOP, _r_locale_getstring (IDS_STATUS_NOPRIVILEGES), NULL);
						}
					}

					break;
				}

				case IDM_WEBSITE:
				{
					_r_shell_opendefault (APP_REPOSITORY);
					break;
				}

				case IDM_ABOUT:
				{
					_app_about (hwnd);
					break;
				}
			}

			break;
		}
	}

	return FALSE;
}

static BOOLEAN cmdline_handled = FALSE;
static CLEAN_OPTIONS clean_options;
static DWORD cmdline_result;

BOOLEAN NTAPI _app_parseargs (
	_In_ R_CMDLINE_INFO_CLASS type
)
{
	switch (type)
	{
		case CmdlineClean:
		{
			cmdline_handled = TRUE;
			if (!clean_options.clean)
			{
				cmdline_result = ERROR_INVALID_PARAMETER;
				return TRUE;
			}

			_app_initialize (NULL);
			cmdline_result = _app_memoryclean_ex (NULL, SOURCE_CMDLINE,
				clean_options.full ? REDUCT_MASK_ALL : REDUCT_MASK_DEFAULT, clean_options.silent, 0);

			return TRUE;
		}

		case CmdlineHelp:
		{
			cmdline_handled = TRUE;

			_r_show_message (NULL, MB_OK | MB_ICONINFORMATION, NULL, L"Available options for memreduct.exe:\r\n\r\n-status [-json] - print memory counters without cleanup\r\n-clean - clear default memory regions\r\n-clean:full - clear all memory regions\r\n-silent - no result dialog or UAC prompt; run elevated");

			return TRUE;
		}
	}

	return FALSE;
}

// The SDK's GUI relaunch exits immediately. A CLI caller needs the actual
// result of the elevated process, including partial failure.
static DWORD _app_elevatedcli (LPCWSTR arguments)
{
	SHELLEXECUTEINFOW execute = {0};
	DWORD code = ERROR_APP_INIT_FAILURE;

	execute.cbSize = sizeof (execute);
	execute.fMask = SEE_MASK_NOCLOSEPROCESS | SEE_MASK_NOASYNC | SEE_MASK_FLAG_NO_UI;
	execute.lpVerb = L"runas";
	execute.lpFile = _r_sys_getimagepath ();
	execute.lpParameters = arguments;
	execute.nShow = SW_SHOWNORMAL;
	HRESULT hr = CoInitializeEx (NULL, COINIT_APARTMENTTHREADED | COINIT_DISABLE_OLE1DDE);
	BOOL launched = ShellExecuteExW (&execute);
	DWORD error = launched ? ERROR_SUCCESS : GetLastError ();
	if (SUCCEEDED (hr))
		CoUninitialize ();
	if (!launched)
		return error == ERROR_CANCELLED ? ERROR_ACCESS_DENIED : ERROR_APP_INIT_FAILURE;
	if (!execute.hProcess)
		return ERROR_APP_INIT_FAILURE;
	if (WaitForSingleObject (execute.hProcess, INFINITE) == WAIT_OBJECT_0)
		GetExitCodeProcess (execute.hProcess, &code);
	CloseHandle (execute.hProcess);
	return code;
}

INT APIENTRY wWinMain (
	_In_ HINSTANCE hinst,
	_In_opt_ HINSTANCE prev_hinst,
	_In_ LPWSTR cmdline,
	_In_ INT show_cmd
)
{
	HWND hwnd;

	// routine may relaunch via Task Scheduler before invoking the CLI callback.
	INT count;
	LPWSTR *args = CommandLineToArgvW (GetCommandLineW (), &count);
	if (!args)
		return ERROR_INVALID_PARAMETER;
	cmdline_result = _app_parseclean (count, args, &clean_options);
	LocalFree (args);
	if (cmdline_result != ERROR_SUCCESS)
		return cmdline_result;
	if (clean_options.status)
		return _app_printstatus (clean_options.json);
	if (clean_options.clean && !_r_sys_iselevated ())
		return clean_options.silent ? ERROR_ACCESS_DENIED : _app_elevatedcli (cmdline);

	if (!_r_app_initialize (&_app_parseargs))
		return cmdline_handled ? cmdline_result : ERROR_APP_INIT_FAILURE;

	hwnd = _r_app_createwindow (hinst, MAKEINTRESOURCE (IDD_MAIN), MAKEINTRESOURCE (IDI_MAIN), &DlgProc);

	if (!hwnd)
		return ERROR_APP_INIT_FAILURE;

	return _r_wnd_message_callback (hwnd, MAKEINTRESOURCE (IDA_MAIN));
}
