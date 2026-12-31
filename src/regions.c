#include "regions.h"

static const struct
{
	ULONG flag;
	UINT label;
	UINT tip;
	LPCWSTR suffix;
} regions[] = {
	{REDUCT_WORKINGSET, IDS_MEMREGION_WORKINGSET, IDS_TIP_WORKINGSET, L""},
	{REDUCT_SYSTEMFILECACHE, IDS_MEMREGION_SYSTEMFILECACHE, IDS_TIP_SYSTEMFILECACHE, L""},
	{REDUCT_MODIFIEDFILECACHE, IDS_MEMREGION_MODIFIEDFILECACHE, IDS_TIP_MODIFIEDFILECACHE, L""},
	{REDUCT_MODIFIEDLIST, IDS_MEMREGION_MODIFIEDLIST, IDS_TIP_MODIFIEDLIST, L"*"},
	{REDUCT_STANDBYLIST, IDS_MEMREGION_STANDBYLIST, IDS_TIP_STANDBYLIST, L"*"},
	{REDUCT_STANDBYPRIORITY0LIST, IDS_MEMREGION_STANDBYLISTPRIORITY0, IDS_TIP_STANDBYLISTPRIORITY0, L""},
	{REDUCT_REGISTRYCACHE, IDS_MEMREGION_REGISTRYCACHE, IDS_TIP_REGISTRYCACHE, L" (win8.1+)"},
	{REDUCT_COMBINEMEMORYLISTS, IDS_MEMREGION_COMBINEMEMORYLISTS, IDS_TIP_COMBINEMEMORYLISTS, L" (win10+)"}
};

static ULONG _app_readregions (CLEANUP_SOURCE_ENUM source, PBOOLEAN inherited)
{
	LPCWSTR key = _app_regionkey (source);
	// Use a single out-of-range sentinel: routine caches the first default.
	ULONG saved = key ? _r_config_getulong (key, MAXULONG, NULL) : REDUCT_MASK_DEFAULT;
	*inherited = saved == MAXULONG;
	if (*inherited)
		saved = _r_config_getulong (L"ReductMask2", REDUCT_MASK_DEFAULT, NULL);
	return saved & (source == SOURCE_AUTO ? REDUCT_MASK_AUTO : REDUCT_MASK_ALL);
}

ULONG _app_regionmask (CLEANUP_SOURCE_ENUM source)
{
	BOOLEAN inherited;
	return _app_readregions (source, &inherited);
}

ULONG _app_autoregions (PBOOLEAN inherited)
{
	return _app_readregions (SOURCE_AUTO, inherited);
}

VOID _app_saveregions (CLEANUP_SOURCE_ENUM source, ULONG mask)
{
	LPCWSTR key = _app_regionkey (source);
	if (key)
		_r_config_setulong (key, mask & (source == SOURCE_AUTO ? REDUCT_MASK_AUTO : REDUCT_MASK_ALL), NULL);
}

CLEANUP_SOURCE_ENUM _app_regionsource (HWND hwnd)
{
	if (_r_button_ischecked (hwnd, IDC_REGIONS_AUTO))
		return SOURCE_AUTO;
	if (_r_button_ischecked (hwnd, IDC_REGIONS_HOTKEY))
		return SOURCE_HOTKEY;
	return SOURCE_MANUAL;
}

VOID _app_describeregions (ULONG mask, LPWSTR text, ULONG count)
{
	text[0] = UNICODE_NULL;
	for (ULONG i = 0; i < RTL_NUMBER_OF (regions); ++i)
	{
		if (mask & regions[i].flag)
			_r_str_appendformat (text, count, L"%s- %s%s", text[0] ? L"\r\n" : L"",
				_r_locale_getstring (regions[i].label), regions[i].suffix);
	}
}

VOID _app_refreshregions (HWND hwnd)
{
	CLEANUP_SOURCE_ENUM source = _app_regionsource (hwnd);
	ULONG mask = _app_regionmask (source);
	// ListView sends synchronous LVN_ITEMCHANGED while applying the saved mask.
	_r_wnd_setcontext (hwnd, IDC_REGIONS, INVALID_HANDLE_VALUE);
	for (INT i = 0; i < (INT)RTL_NUMBER_OF (regions); ++i)
	{
		if (regions[i].flag == REDUCT_MODIFIEDFILECACHE)
			_r_listview_setitem (hwnd, IDC_REGIONS, i, 0, _r_locale_getstring (
				source == SOURCE_AUTO ? IDS_VOLUME_MANUAL : regions[i].label), I_DEFAULT, I_DEFAULT, I_DEFAULT);
		_r_listview_setitemcheck (hwnd, IDC_REGIONS, i, (mask & regions[i].flag) != 0);
	}
	_r_wnd_removecontext (hwnd, IDC_REGIONS);
}

VOID _app_initregions (HWND hwnd)
{
	CheckRadioButton (hwnd, IDC_REGIONS_MANUAL, IDC_REGIONS_HOTKEY, IDC_REGIONS_MANUAL);
	_r_wnd_setcontext (hwnd, IDC_REGIONS, INVALID_HANDLE_VALUE);
	_r_listview_setstyle (hwnd, IDC_REGIONS, LVS_EX_CHECKBOXES | LVS_EX_FULLROWSELECT |
		LVS_EX_INFOTIP | LVS_EX_LABELTIP | LVS_EX_DOUBLEBUFFER, FALSE);
	_r_listview_deleteallcolumns (hwnd, IDC_REGIONS);
	_r_listview_deleteallitems (hwnd, IDC_REGIONS);
	_r_listview_addcolumn (hwnd, IDC_REGIONS, 0, NULL, 10, LVCFMT_LEFT);
	for (INT i = 0; i < (INT)RTL_NUMBER_OF (regions); ++i)
		_r_listview_additem (hwnd, IDC_REGIONS, i, _r_locale_getstring (regions[i].label),
			I_DEFAULT, I_DEFAULT, regions[i].flag);
	_r_listview_setcolumn (hwnd, IDC_REGIONS, 0, NULL, -100);
	_r_wnd_removecontext (hwnd, IDC_REGIONS);
	_app_refreshregions (hwnd);
}

VOID _app_regionchanged (HWND hwnd, const NMLISTVIEW *change)
{
	UINT image = change->uNewState & LVIS_STATEIMAGEMASK;
	if (change->hdr.idFrom != IDC_REGIONS || _r_wnd_getcontext (hwnd, IDC_REGIONS) ||
		!(change->uChanged & LVIF_STATE) || image == (change->uOldState & LVIS_STATEIMAGEMASK) ||
		(image != INDEXTOSTATEIMAGEMASK (1) && image != INDEXTOSTATEIMAGEMASK (2)))
		return;

	ULONG flag = (ULONG)change->lParam;
	BOOLEAN checked = image == INDEXTOSTATEIMAGEMASK (2);
	CLEANUP_SOURCE_ENUM source = _app_regionsource (hwnd);
	ULONG mask = _app_regionmask (source);
	if ((source == SOURCE_AUTO && flag == REDUCT_MODIFIEDFILECACHE) ||
		(flag == REDUCT_REGISTRYCACHE && _r_sys_isosversionlower (WINDOWS_8_1)) ||
		(flag == REDUCT_COMBINEMEMORYLISTS && _r_sys_isosversionlower (WINDOWS_10)) ||
		(checked && (flag & REDUCT_MASK_FREEZES) &&
			!_r_show_confirmmessage (hwnd, _r_locale_getstring (IDS_QUESTION_WARNING), NULL, L"IsShowWarningConfirmation", FALSE)))
	{
		_app_refreshregions (hwnd);
		return;
	}
	_app_saveregions (source, checked ? mask | flag : mask & ~flag);
}

VOID _app_regioninfotip (HWND hwnd, LPNMLVGETINFOTIPW tip)
{
	UNREFERENCED_PARAMETER (hwnd);

	if (!tip || tip->hdr.idFrom != IDC_REGIONS || !tip->pszText || tip->cchTextMax <= 0)
		return;

	if (tip->iItem >= 0 && tip->iItem < (INT)RTL_NUMBER_OF (regions))
		_r_str_copy (tip->pszText, tip->cchTextMax, _r_locale_getstring (regions[tip->iItem].tip));
}

VOID _app_localizeregions (HWND hwnd)
{
	WCHAR buffer[0x100];
	_r_ctrl_setstring (hwnd, IDC_REGIONS_MANUAL, _r_locale_getstring (IDS_REGIONS_MANUAL));
	_r_ctrl_setstring (hwnd, IDC_REGIONS_AUTO, _r_locale_getstring (IDS_REGIONS_AUTO));
	_r_ctrl_setstring (hwnd, IDC_REGIONS_HOTKEY, _r_locale_getstring (IDS_REGIONS_HOTKEY));
	for (INT i = 0; i < (INT)RTL_NUMBER_OF (regions); ++i)
	{
		_r_str_printf (buffer, RTL_NUMBER_OF (buffer), L"%s%s", _r_locale_getstring (regions[i].label), regions[i].suffix);
		_r_listview_setitem (hwnd, IDC_REGIONS, i, 0, buffer, I_DEFAULT, I_DEFAULT, I_DEFAULT);
	}
	_app_refreshregions (hwnd);
}
