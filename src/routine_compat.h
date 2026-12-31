// Compatibility shim between memreduct (2025-2026) and public henrypp/routine SDK (v3.0)
#pragma once

#include "rapp.h"

#ifndef MAXULONG
#define MAXULONG 0xFFFFFFFFUL
#endif

// Config functions (public routine uses _ex suffix for section_name parameter)
#define _r_config_getboolean(key_name, def_value, section_name) _r_config_getboolean_ex((key_name), (def_value), (section_name))
#define _r_config_getlong(key_name, def_value, section_name) _r_config_getlong_ex((key_name), (def_value), (section_name))
#define _r_config_getulong(key_name, def_value, section_name) _r_config_getulong_ex((key_name), (def_value), (section_name))
#define _r_config_setboolean(key_name, value, section_name) _r_config_setboolean_ex((key_name), (value), (section_name))
#define _r_config_setlong(key_name, value, section_name) _r_config_setlong_ex((key_name), (value), (section_name))
#define _r_config_setlong64(key_name, value, section_name) _r_config_setlong64_ex((key_name), (value), (section_name))
#define _r_config_setulong(key_name, value, section_name) _r_config_setulong_ex((key_name), (value), (section_name))

// Button / window control helpers renamed in private routine
#define _r_button_ischecked _r_ctrl_isbuttonchecked
#define _r_button_setcheck _r_ctrl_checkbutton
#define _r_button_setmargins _r_ctrl_setbuttonmargins

FORCEINLINE VOID _r_button_setshield (
	_In_ HWND hwnd,
	_In_opt_ INT ctrl_id,
	_In_ BOOLEAN is_enable
)
{
	_r_wnd_sendmessage (hwnd, ctrl_id, BCM_SETSHIELD, 0, is_enable);
}

FORCEINLINE LRESULT _r_wnd_sendcommand (
	_In_ HWND hwnd,
	_In_ INT ctrl_id,
	_In_ WORD notify_code
)
{
	return SendMessageW (hwnd, WM_COMMAND, MAKEWPARAM (ctrl_id, notify_code), 0);
}

// Log and error message parameter order swapped in private routine (description before error_code)
FORCEINLINE VOID _r_log_compat (
	_In_ R_LOG_LEVEL log_level,
	_In_opt_ LPCGUID tray_guid,
	_In_ LPCWSTR title,
	_In_opt_ LPCWSTR description,
	_In_ LONG error_code
)
{
	(_r_log) (log_level, tray_guid, title, error_code, description);
}
#define _r_log(log_level, tray_guid, title, description, error_code) _r_log_compat((log_level), (tray_guid), (title), (description), (error_code))

FORCEINLINE NTSTATUS _r_show_errormessage_compat (
	_In_opt_ HWND hwnd,
	_In_opt_ LPCWSTR title,
	_In_opt_ LPCWSTR description,
	_In_ LONG error_code,
	_In_ R_ERROR_TYPE type
)
{
	return (_r_show_errormessage) (hwnd, title, error_code, description, type);
}
#define _r_show_errormessage(hwnd, title, description, error_code, type) _r_show_errormessage_compat((hwnd), (title), (description), (error_code), (type))

// _r_sys_setprocessprivilege added hwnd as 1st arg in private routine
#define _r_sys_setprocessprivilege(hwnd, hprocess, privileges, count, is_enable) (_r_sys_setprocessprivilege)((hprocess), (privileges), (count), (is_enable))

// _r_sys_settimer wrapper
FORCEINLINE UINT_PTR _r_sys_settimer (
	_In_opt_ HWND hwnd,
	_In_ UINT_PTR event_id,
	_In_ UINT elapse,
	_In_opt_ TIMERPROC timer_proc
)
{
	return SetTimer (hwnd, event_id, elapse, timer_proc);
}

// Standard Windows Memory List Information structure (not defined in public routine/ntapi.h)
#ifndef _SYSTEM_MEMORY_LIST_INFORMATION_DEFINED
#define _SYSTEM_MEMORY_LIST_INFORMATION_DEFINED
typedef struct _SYSTEM_MEMORY_LIST_INFORMATION
{
	ULONG_PTR ZeroPageCount;
	ULONG_PTR FreePageCount;
	ULONG_PTR ModifiedPageCount;
	ULONG_PTR ModifiedNoWritePageCount;
	ULONG_PTR BadPageCount;
	ULONG_PTR PageCountByPriority[8];
	ULONG_PTR RepurposedPagesByPriority[8];
	ULONG_PTR ModifiedPageCountPageFile;
} SYSTEM_MEMORY_LIST_INFORMATION, *PSYSTEM_MEMORY_LIST_INFORMATION;
#endif

// Standard Windows Mount Manager definitions (from WDK mountmgr.h)
#ifndef MOUNTMGR_DEVICE_NAME
#define MOUNTMGR_DEVICE_NAME L"\\Device\\MountPointManager"
#endif

#ifndef MOUNTMGRCONTROLTYPE
#define MOUNTMGRCONTROLTYPE 0x0000006D
#endif

#ifndef IOCTL_MOUNTMGR_QUERY_POINTS
#define IOCTL_MOUNTMGR_QUERY_POINTS CTL_CODE(MOUNTMGRCONTROLTYPE, 2, METHOD_BUFFERED, FILE_ANY_ACCESS)
#endif

#ifndef MOUNTMGR_IS_VOLUME_NAME
typedef struct _MOUNTMGR_MOUNT_POINT
{
	ULONG SymbolicLinkNameOffset;
	USHORT SymbolicLinkNameLength;
	USHORT Reserved1;
	ULONG UniqueIdOffset;
	USHORT UniqueIdLength;
	USHORT Reserved2;
	ULONG DeviceNameOffset;
	USHORT DeviceNameLength;
	USHORT Reserved3;
} MOUNTMGR_MOUNT_POINT, *PMOUNTMGR_MOUNT_POINT;

typedef struct _MOUNTMGR_MOUNT_POINTS
{
	ULONG Size;
	ULONG NumberOfMountPoints;
	MOUNTMGR_MOUNT_POINT MountPoints[1];
} MOUNTMGR_MOUNT_POINTS, *PMOUNTMGR_MOUNT_POINTS;

#define MOUNTMGR_IS_VOLUME_NAME(s) ( \
	((s)->Length == 96 || ((s)->Length == 98 && (s)->Buffer[48] == L'\\')) && \
	(s)->Buffer[0] == L'\\' && \
	((s)->Buffer[1] == L'?' || (s)->Buffer[1] == L'\\') && \
	(s)->Buffer[2] == L'?' && \
	(s)->Buffer[3] == L'\\' && \
	(s)->Buffer[4] == L'V' && \
	(s)->Buffer[5] == L'o' && \
	(s)->Buffer[6] == L'l' && \
	(s)->Buffer[7] == L'u' && \
	(s)->Buffer[8] == L'm' && \
	(s)->Buffer[9] == L'e' && \
	(s)->Buffer[10] == L'{' && \
	(s)->Buffer[19] == L'-' && \
	(s)->Buffer[24] == L'-' && \
	(s)->Buffer[29] == L'-' && \
	(s)->Buffer[34] == L'-' && \
	(s)->Buffer[47] == L'}' \
)
#endif

FORCEINLINE NTSTATUS _r_fs_getvolumemountpoints (
	_Out_ PMOUNTMGR_MOUNT_POINTS *out_buffer,
	_In_ HANDLE hdevice
)
{
	MOUNTMGR_MOUNT_POINT input = {0};
	IO_STATUS_BLOCK isb = {0};
	PMOUNTMGR_MOUNT_POINTS buffer = NULL;
	ULONG buffer_size = 0x1000;
	NTSTATUS status;

	*out_buffer = NULL;

	for (ULONG i = 0; i < 8; i++)
	{
		buffer = (PMOUNTMGR_MOUNT_POINTS)_r_mem_allocate (buffer_size);

		status = NtDeviceIoControlFile (
			hdevice,
			NULL,
			NULL,
			NULL,
			&isb,
			IOCTL_MOUNTMGR_QUERY_POINTS,
			&input,
			sizeof (input),
			buffer,
			buffer_size
		);

		if (status == STATUS_BUFFER_OVERFLOW && buffer->Size > buffer_size)
		{
			buffer_size = buffer->Size;
			_r_mem_free (buffer);
			buffer = NULL;
			continue;
		}

		if (NT_SUCCESS (status))
		{
			*out_buffer = buffer;
			return status;
		}

		_r_mem_free (buffer);
		return status;
	}

	return STATUS_BUFFER_TOO_SMALL;
}
