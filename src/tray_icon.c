// Mem Reduct
// Copyright (c) 2011-2027 Henry++

#include "main.h"

#include "tray_icon.h"
#include "memory_info.h"

static STATIC_DATA config;

ULONG _app_getdangervalue ()
{
	return _r_calc_clamp (_r_config_getulong (L"TrayLevelDanger", DEFAULT_DANGER_LEVEL, NULL), 0, 100);
}

ULONG _app_getwarningvalue ()
{
	return _r_calc_clamp (_r_config_getulong (L"TrayLevelWarning", DEFAULT_WARNING_LEVEL, NULL), 0, 100);
}

ULONG _app_traymetric (void)
{
	return _r_calc_clamp (_r_config_getulong (L"TrayMetric", TRAY_METRIC_RAM, NULL), TRAY_METRIC_RAM, TRAY_METRIC_PAGEFILE);
}

ULONG _app_trayvalue (const APP_MEMORY_SNAPSHOT *snapshot)
{
	if (!snapshot)
		return MAXULONG;

	switch (_app_traymetric ())
	{
		case TRAY_METRIC_COMMIT:
			return snapshot->committed;

		case TRAY_METRIC_PAGEFILE:
			if (!snapshot->pagefile_valid || !snapshot->memory.page_file.total_bytes)
				return MAXULONG;
			return snapshot->memory.page_file.percent;

		default:
			return snapshot->memory.physical_memory.percent;
	}
}

static COLORREF _app_contrasttext (COLORREF bg_clr)
{
	ULONG luma = (299UL * GetRValue (bg_clr) + 587UL * GetGValue (bg_clr) + 114UL * GetBValue (bg_clr)) / 1000UL;
	return luma > 170UL ? TRAY_COLOR_BLACK : TRAY_COLOR_TEXT;
}

static VOID _app_fontinit (
	_Out_ PLOGFONT logfont,
	_In_ LONG dpi_value
)
{
	RtlZeroMemory (logfont, sizeof (LOGFONT));

	_r_str_copy (logfont->lfFaceName, LF_FACESIZE, L"Segoe UI");

	logfont->lfHeight = _r_dc_fontsizetoheight (8, dpi_value);
	logfont->lfWeight = FW_SEMIBOLD;
	logfont->lfCharSet = DEFAULT_CHARSET;
	logfont->lfQuality = CLEARTYPE_QUALITY;
}

static VOID _app_drawbackground (
	_In_ HDC hdc,
	_In_ COLORREF bg_clr,
	_In_ COLORREF pen_clr,
	_In_ COLORREF brush_clr,
	_In_ LPCRECT rect
)
{
	HGDIOBJ prev_brush, prev_pen;
	COLORREF prev_clr;

	prev_brush = SelectObject (hdc, GetStockObject (DC_BRUSH));
	prev_pen = SelectObject (hdc, GetStockObject (DC_PEN));

	prev_clr = SetBkColor (hdc, bg_clr);

	SetDCPenColor (hdc, pen_clr);
	SetDCBrushColor (hdc, brush_clr);

	_r_dc_fillrect (hdc, rect, bg_clr);
	Rectangle (hdc, rect->left, rect->top, rect->right, rect->bottom);

	SelectObject (hdc, prev_brush);
	SelectObject (hdc, prev_pen);

	SetBkColor (hdc, prev_clr);
}

HICON _app_iconcreate_ex (
	_In_opt_ ULONG percent,
	_In_ BOOLEAN is_cleaning
)
{
	WCHAR icon_text[0x08];
	ICONINFO ii = {0};
	R_STRINGREF sr;
	HGDIOBJ prev_bmp, prev_font;
	HICON hicon_new;
	COLORREF bg_color, text_color;
	INT prev_mode;
	BOOLEAN compact_font = FALSE;

	if (!config.hdc || !config.hdc_mask || !config.hbitmap || !config.hbitmap_mask)
		return NULL;

	if (is_cleaning)
	{
		bg_color = TRAY_COLOR_CLEANING;
		_r_str_copy (icon_text, RTL_NUMBER_OF (icon_text), L"...");
	}
	else if (percent == MAXULONG)
	{
		bg_color = TRAY_COLOR_BG;
		_r_str_copy (icon_text, RTL_NUMBER_OF (icon_text), L"-");
	}
	else
	{
		bg_color = TRAY_COLOR_BG;

		if (percent >= _app_getdangervalue ())
			bg_color = TRAY_COLOR_DANGER;
		else if (percent >= _app_getwarningvalue ())
			bg_color = TRAY_COLOR_WARNING;

		_r_str_fromulong (icon_text, RTL_NUMBER_OF (icon_text), percent);
		compact_font = percent >= 100;
	}

	text_color = _app_contrasttext (bg_color);
	_r_obj_initializestringref (&sr, icon_text);

	// draw main device context
	prev_bmp = SelectObject (config.hdc, config.hbitmap);
	prev_font = SelectObject (config.hdc, compact_font && config.hfont_three ? config.hfont_three : config.hfont);
	prev_mode = SetBkMode (config.hdc, TRANSPARENT);

	_app_drawbackground (config.hdc, bg_color, bg_color, bg_color, &config.icon_size);

	_r_dc_drawtext (NULL, config.hdc, &sr, &config.icon_size, 0, 0, DT_VCENTER | DT_CENTER | DT_SINGLELINE | DT_NOCLIP | DT_NOPREFIX, text_color);

	SetBkMode (config.hdc, prev_mode);

	SelectObject (config.hdc, prev_font);
	SelectObject (config.hdc, prev_bmp);

	// draw opaque 1-bit mask (black = show color pixel)
	prev_bmp = SelectObject (config.hdc_mask, config.hbitmap_mask);
	_r_dc_fillrect (config.hdc_mask, &config.icon_size, TRAY_COLOR_BLACK);
	SelectObject (config.hdc_mask, prev_bmp);

	// create icon
	ii.hbmMask = config.hbitmap_mask;
	ii.hbmColor = config.hbitmap;
	ii.fIcon = TRUE;

	hicon_new = CreateIconIndirect (&ii);
	if (!hicon_new)
		return NULL;

	if (config.hicon)
		DestroyIcon (config.hicon);

	config.hicon = hicon_new;

	return config.hicon;
}

HICON _app_iconcreate (
	_In_opt_ ULONG percent
)
{
	if (percent == MAXULONG)
	{
		R_MEMORY_OBJECT physical;
		if (!_app_physical (&physical))
			return NULL;
		percent = physical.percent;
	}

	return _app_iconcreate_ex (percent, FALSE);
}

BOOLEAN _app_trayadd (
	_In_ HWND hwnd,
	_In_ HICON hicon,
	_In_opt_ LPCWSTR tooltip
)
{
	NOTIFYICONDATAW nid = {0};

	if (!hwnd)
		return FALSE;

	nid.cbSize = sizeof (nid);
	nid.hWnd = hwnd;
	nid.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP | NIF_GUID | NIF_SHOWTIP;
	nid.uCallbackMessage = RM_TRAYICON;
	nid.hIcon = hicon;
	nid.guidItem = GUID_TrayIcon;

	if (tooltip)
		_r_str_copy (nid.szTip, RTL_NUMBER_OF (nid.szTip), tooltip);

	if (!Shell_NotifyIconW (NIM_ADD, &nid))
		return FALSE;

	nid.uVersion = NOTIFYICON_VERSION_4;
	Shell_NotifyIconW (NIM_SETVERSION, &nid);

	return TRUE;
}

VOID _app_icondestroy ()
{
	if (config.hicon)
	{
		DestroyIcon (config.hicon);
		config.hicon = NULL;
	}

	SAFE_DELETE_OBJECT (config.hbitmap_mask);
	SAFE_DELETE_OBJECT (config.hbitmap);
	SAFE_DELETE_OBJECT (config.hfont);
	SAFE_DELETE_OBJECT (config.hfont_three);

	SAFE_DELETE_DC (config.hdc_mask);
	SAFE_DELETE_DC (config.hdc);
}

VOID _app_iconinit (
	_In_ LONG dpi_value
)
{
	LOGFONT logfont;
	PVOID bits = NULL;
	HDC hdc;

	SAFE_DELETE_OBJECT (config.hbitmap_mask);
	SAFE_DELETE_OBJECT (config.hbitmap);
	SAFE_DELETE_OBJECT (config.hfont);
	SAFE_DELETE_OBJECT (config.hfont_three);

	SAFE_DELETE_DC (config.hdc_mask);
	SAFE_DELETE_DC (config.hdc);

	// init font
	_app_fontinit (&logfont, dpi_value);

	config.hfont = CreateFontIndirectW (&logfont);

	// init rect
	SetRect (&config.icon_size, 0, 0, _r_dc_getsystemmetrics (SM_CXSMICON, dpi_value), _r_dc_getsystemmetrics (SM_CYSMICON, dpi_value));

	// init dc
	hdc = GetDC (NULL);

	if (!hdc)
		return;

	config.hdc = CreateCompatibleDC (hdc);
	config.hdc_mask = CreateCompatibleDC (hdc);

	// Fit all three digits in the actual small-icon width at each DPI.
	if (config.hdc && config.hfont)
	{
		SIZE extent;
		HGDIOBJ previous = SelectObject (config.hdc, config.hfont);
		if (GetTextExtentPoint32W (config.hdc, L"100", 3, &extent) && extent.cx > config.icon_size.right)
		{
			logfont.lfHeight = -max (1, abs (logfont.lfHeight) * (config.icon_size.right - 1) / extent.cx);
			config.hfont_three = CreateFontIndirectW (&logfont);
		}
		SelectObject (config.hdc, previous);
	}

	// init bitmap
	config.hbitmap = _r_dc_createbitmap (hdc, config.icon_size.right, config.icon_size.bottom, &bits);
	config.hbitmap_mask = CreateBitmap (config.icon_size.right, config.icon_size.bottom, 1, 1, NULL);

	ReleaseDC (NULL, hdc);
}
