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

HICON _app_iconcreate (
	_In_opt_ ULONG percent
)
{
	R_MEMORY_OBJECT physical;
	WCHAR icon_text[0x08];
	ICONINFO ii = {0};
	R_STRINGREF sr;
	HGDIOBJ prev_bmp, prev_font;
	HICON hicon_new;
	COLORREF bg_color, text_color;
	INT prev_mode;
	BOOLEAN has_danger;

	if (!config.hdc || !config.hdc_mask || !config.hbitmap || !config.hbitmap_mask)
		return NULL;

	text_color = TRAY_COLOR_TEXT;
	bg_color = TRAY_COLOR_BG;

	if (percent == MAXULONG)
	{
		if (!_app_physical (&physical))
			return NULL;
		percent = physical.percent;
	}

	has_danger = (percent >= _app_getdangervalue ());

	if (has_danger)
	{
		bg_color = TRAY_COLOR_DANGER;
	}
	else if (percent >= _app_getwarningvalue ())
	{
		bg_color = TRAY_COLOR_WARNING;
		text_color = RGB (30, 25, 16);
	}

	// set tray text
	_r_str_fromulong (icon_text, RTL_NUMBER_OF (icon_text), percent);

	_r_obj_initializestringref (&sr, icon_text);

	// draw main device context
	prev_bmp = SelectObject (config.hdc, config.hbitmap);
	prev_font = SelectObject (config.hdc, percent >= 100 && config.hfont_three ? config.hfont_three : config.hfont);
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
