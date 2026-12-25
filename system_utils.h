#pragma once
#include <windows.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <cwchar>
#include <cwctype>
#include "dock_config.h"

inline void EnableTransparentWindow(HWND hwnd) {
	MARGINS margins = { -1, -1, -1, -1 };
	DwmExtendFrameIntoClientArea(hwnd, &margins);
	
	DWORD cornerPref = 1; // DWMWCP_DONOTROUND
	DwmSetWindowAttribute(hwnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &cornerPref, sizeof(cornerPref));
}

inline void SetTaskbarVisibility(bool visible) {
	int cmd = visible ? SW_SHOW : SW_HIDE;
	HWND primary = FindWindowW(L"Shell_TrayWnd", nullptr);
	if (primary) ShowWindow(primary, cmd);
	
	HWND sec = nullptr;
	while ((sec = FindWindowExW(nullptr, sec, L"Shell_SecondaryTrayWnd", nullptr)) != nullptr) {
		ShowWindow(sec, cmd);
	}
}

// --- Windows Taskbar Auto-Hide State (Releases bottom gap cleanly) ---
static UINT g_origTaskbarState = 0;
static bool g_taskbarStateSaved = false;

inline void SetTaskbarAutoHide(bool enable) {
	HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr);
	if (!tray) return;
	
	APPBARDATA abd = {};
	abd.cbSize = sizeof(abd);
	abd.hWnd   = tray;
	
	if (!g_taskbarStateSaved) {
		g_origTaskbarState = (UINT)SHAppBarMessage(ABM_GETSTATE, &abd);
		g_taskbarStateSaved = true;
	}
	
	abd.lParam = enable ? ABS_AUTOHIDE : g_origTaskbarState;
	SHAppBarMessage(ABM_SETSTATE, &abd);
}

inline void SetFullBottomWorkArea(int topReservedH, int screenW, int screenH) {
	SetTaskbarAutoHide(true);
	RECT rc = { 0, topReservedH, screenW, screenH };
	SystemParametersInfoW(SPI_SETWORKAREA, 0, &rc, SPIF_SENDCHANGE);
}

inline void RestoreOriginalWorkArea() {
	if (g_taskbarStateSaved) {
		SetTaskbarAutoHide(false);
		g_taskbarStateSaved = false;
	}
}

// --- Windows Startup Toggle (HKCU\...\Run) ---
inline bool IsStartupEnabled() {
	HKEY hKey = nullptr;
	if (RegOpenKeyExW(HKEY_CURRENT_USER,
					  L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_READ, &hKey) != ERROR_SUCCESS) {
		return false;
	}
	DWORD size = 0;
	bool exists = (RegQueryValueExW(hKey, L"MiniMacDock", nullptr, nullptr, nullptr, &size) == ERROR_SUCCESS);
	RegCloseKey(hKey);
	return exists;
}

inline void SetStartupEnabled(bool enable) {
	HKEY hKey = nullptr;
	if (RegOpenKeyExW(HKEY_CURRENT_USER,
					  L"Software\\Microsoft\\Windows\\CurrentVersion\\Run", 0, KEY_SET_VALUE, &hKey) != ERROR_SUCCESS) {
		return;
	}
	if (enable) {
		wchar_t exePath[MAX_PATH] = {};
		GetModuleFileNameW(nullptr, exePath, MAX_PATH);
		wchar_t val[MAX_PATH + 4] = {};
		swprintf(val, MAX_PATH + 4, L"\"%s\"", exePath);
		RegSetValueExW(hKey, L"MiniMacDock", 0, REG_SZ,
					   reinterpret_cast<const BYTE*>(val),
					   (DWORD)((wcslen(val) + 1) * sizeof(wchar_t)));
	} else {
		RegDeleteValueW(hKey, L"MiniMacDock");
	}
	RegCloseKey(hKey);
}

// --- String Helpers (Zero STL) ---
inline void ToLowerInPlace(wchar_t* s) {
	if (!s) return;
	for (; *s; ++s) {
		*s = (wchar_t)towlower(*s);
	}
}

inline void ToLowerCopy(const wchar_t* src, wchar_t* dst, size_t dstCount) {
	CopyStr(dst, dstCount, src);
	ToLowerInPlace(dst);
}

inline const wchar_t* FileNameOnlyPtr(const wchar_t* full) {
	if (!full) return L"";
	const wchar_t* last = full;
	for (const wchar_t* p = full; *p; ++p) {
		if (*p == L'\\' || *p == L'/') last = p + 1;
	}
	return last;
}

inline void StripExtension(const wchar_t* name, wchar_t* out, size_t outCount) {
	CopyStr(out, outCount, name);
	wchar_t* dot = wcsrchr(out, L'.');
	if (dot) *dot = L'\0';
}

inline bool GetExePathFromHwnd(HWND hwnd, wchar_t* outPath, DWORD outCount) {
	if (!outPath || outCount == 0) return false;
	outPath[0] = L'\0';
	
	DWORD pid = 0;
	GetWindowThreadProcessId(hwnd, &pid);
	if (!pid) return false;
	
	HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
	if (!hProc) return false;
	
	DWORD len = outCount;
	BOOL ok = QueryFullProcessImageNameW(hProc, 0, outPath, &len);
	CloseHandle(hProc);
	return ok != FALSE;
}

inline bool IsAppWindowStillAlive(HWND hwnd) {
	if (!hwnd || !IsWindow(hwnd)) return false;
	
	DWORD pid = 0;
	GetWindowThreadProcessId(hwnd, &pid);
	if (!pid) return false;
	
	HANDLE hProc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
	if (!hProc) return false;
	
	DWORD exitCode = 0;
	bool alive = GetExitCodeProcess(hProc, &exitCode) && (exitCode == STILL_ACTIVE);
	CloseHandle(hProc);
	return alive;
}

struct EnumContext {
	HWND      dockHwnd;
	DockItem* items;
	int       itemCount;
	DockItem* newDynamic;
	int       newDynamicCount;
	int       maxDynamic;
};

struct BackgroundAppInfo {
	wchar_t label[64]    = {};
	wchar_t procName[64] = {};
	HWND    hwnd         = nullptr;
};

inline BackgroundAppInfo g_bgApps[MAX_DOCK_ITEMS];
inline int               g_bgAppCount = 0;

inline bool IsBackgroundOnlyExe(const wchar_t* exeLower) {
	return wcscmp(exeLower, L"shellexperiencehost.exe") == 0 ||
		   wcscmp(exeLower, L"applicationframehost.exe") == 0 ||
		   wcscmp(exeLower, L"xboxpcapp.exe") == 0 ||
		   wcscmp(exeLower, L"xboxapp.exe") == 0 ||
		   wcscmp(exeLower, L"xboxgamebar.exe") == 0 ||
		   wcscmp(exeLower, L"gamingservices.exe") == 0;
}

inline BOOL CALLBACK EnumRunningProc(HWND hwnd, LPARAM lParam) {
	auto* ctx = reinterpret_cast<EnumContext*>(lParam);
	if (!IsWindowVisible(hwnd) || hwnd == ctx->dockHwnd) return TRUE;
	if (GetWindow(hwnd, GW_OWNER) != nullptr) return TRUE;
	
	LONG exStyle = GetWindowLongW(hwnd, GWL_EXSTYLE);
	if (exStyle & WS_EX_TOOLWINDOW) return TRUE;
	if (GetWindowTextLengthW(hwnd) == 0) return TRUE;
	
	wchar_t fullPath[MAX_PATH] = {};
	if (!GetExePathFromHwnd(hwnd, fullPath, MAX_PATH) || fullPath[0] == L'\0') return TRUE;
	
	const wchar_t* fileOnly = FileNameOnlyPtr(fullPath);
	wchar_t exeLower[64]  = {};
	wchar_t baseLower[64] = {};
	ToLowerCopy(fileOnly, exeLower, 64);
	StripExtension(exeLower, baseLower, 64);
	
	if (wcscmp(exeLower, L"explorer.exe") == 0) {
		wchar_t cls[64] = {};
		GetClassNameW(hwnd, cls, 64);
		if (wcscmp(cls, L"CabinetWClass") != 0) return TRUE;
	}
	
	if (wcscmp(exeLower, L"textinputhost.exe") == 0 ||
		wcscmp(exeLower, L"shellexperiencehost.exe") == 0) {
		return TRUE;
	}
	
	DWORD cloaked = 0;
	DwmGetWindowAttribute(hwnd, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
	bool isBackground = (cloaked != 0) || IsBackgroundOnlyExe(exeLower);
	
	bool matched = false;
	for (int i = 0; i < ctx->itemCount; ++i) {
		DockItem& item = ctx->items[i];
		if (item.isStartBtn) continue;
		
		wchar_t pName[64]  = {};
		wchar_t tFile[64]  = {};
		wchar_t iLabel[64] = {};
		ToLowerCopy(item.procName, pName, 64);
		ToLowerCopy(FileNameOnlyPtr(item.target), tFile, 64);
		ToLowerCopy(item.label, iLabel, 64);
		
		bool isMatch =
		(pName[0] != L'\0' && wcscmp(pName, exeLower) == 0) ||
		(tFile[0] != L'\0' && wcscmp(tFile, exeLower) == 0) ||
		(baseLower[0] != L'\0' && wcsstr(iLabel, baseLower) != nullptr) ||
		(wcscmp(exeLower, L"msedge.exe") == 0 && wcsstr(iLabel, L"edge") != nullptr) ||
		(wcscmp(exeLower, L"chrome.exe") == 0 && wcsstr(iLabel, L"chrome") != nullptr);
		
		if (isMatch) {
			if (!item.isRunning) {
				item.isRunning = true;
				item.runningHwnd = hwnd;
			}
			if (item.procName[0] == L'\0') {
				CopyStr(item.procName, 64, exeLower);
			}
			matched = true;
			break;
		}
	}
	
	if (!matched) {
		if (isBackground) {
			if (g_bgAppCount < MAX_DOCK_ITEMS) {
				bool dupBg = false;
				for (int i = 0; i < g_bgAppCount; ++i) {
					if (_wcsicmp(g_bgApps[i].procName, exeLower) == 0) { dupBg = true; break; }
				}
				if (!dupBg) {
					BackgroundAppInfo& bg = g_bgApps[g_bgAppCount++];
					GetWindowTextW(hwnd, bg.label, 64);
					if (bg.label[0] == L'\0') StripExtension(fileOnly, bg.label, 64);
					CopyStr(bg.procName, 64, exeLower);
					bg.hwnd = hwnd;
				}
			}
			return TRUE;
		}
		if (ctx->newDynamicCount < ctx->maxDynamic) {
			for (int i = 0; i < ctx->newDynamicCount; ++i) {
				if (_wcsicmp(ctx->newDynamic[i].procName, exeLower) == 0) return TRUE;
			}
			DockItem& dyn = ctx->newDynamic[ctx->newDynamicCount++];
			dyn = DockItem();
			StripExtension(fileOnly, dyn.label, 64);
			CopyStr(dyn.target,   MAX_PATH, fullPath);
			CopyStr(dyn.iconPath, MAX_PATH, fullPath);
			CopyStr(dyn.procName, 64,       exeLower);
			dyn.color       = {0.35f, 0.45f, 0.65f, 1.0f};
			dyn.runningHwnd = hwnd;
			dyn.isRunning   = true;
		}
	}
	return TRUE;
}

inline bool RefreshRunningApps(HWND dockHwnd, DockItem* items, int& itemCount, int maxItems, int pinnedCount) {
	bool changed = false;
	g_bgAppCount = 0;
	
	for (int i = 0; i < pinnedCount && i < itemCount; ++i) {
		if (items[i].isRunning && !IsAppWindowStillAlive(items[i].runningHwnd)) {
			items[i].isRunning = false;
			items[i].runningHwnd = nullptr;
			changed = true;
		}
	}
	
	for (int i = pinnedCount; i < itemCount; ) {
		if (!IsAppWindowStillAlive(items[i].runningHwnd)) {
			if (items[i].icon) {
				items[i].icon->Release();
				items[i].icon = nullptr;
			}
			for (int j = i; j < itemCount - 1; ++j) {
				items[j] = items[j + 1];
			}
			--itemCount;
			changed = true;
		} else {
			++i;
		}
	}
	
	DockItem dynamicItems[MAX_DOCK_ITEMS];
	EnumContext ctx = { dockHwnd, items, itemCount, dynamicItems, 0, maxItems - itemCount };
	EnumWindows(EnumRunningProc, reinterpret_cast<LPARAM>(&ctx));
	
	for (int i = 0; i < ctx.newDynamicCount && itemCount < maxItems; ++i) {
		items[itemCount++] = dynamicItems[i];
		changed = true;
	}
	
	return changed;
}
