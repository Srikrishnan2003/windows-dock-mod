#pragma once
#include <windows.h>
#include <shlobj.h>
#include <cwchar>
#include "dock_config.h"
#include "system_utils.h"

inline bool GetTaskbarPinnedDir(wchar_t* outDir, size_t outCount) {
	if (!outDir || outCount == 0) return false;
	outDir[0] = L'\0';
	
	wchar_t appData[MAX_PATH] = {};
	DWORD len = GetEnvironmentVariableW(L"APPDATA", appData, MAX_PATH);
	if (len == 0 || len >= MAX_PATH) return false;
	
	swprintf(outDir, outCount,
			 L"%s\\Microsoft\\Internet Explorer\\Quick Launch\\User Pinned\\TaskBar",
			 appData);
	return true;
}

inline int LoadTaskbarPinnedItems(DockItem* outItems, int maxItems) {
	if (!outItems || maxItems <= 0) return 0;
	
	wchar_t dir[MAX_PATH] = {};
	if (!GetTaskbarPinnedDir(dir, MAX_PATH)) return 0;
	
	wchar_t pattern[MAX_PATH] = {};
	swprintf(pattern, MAX_PATH, L"%s\\*.lnk", dir);
	
	WIN32_FIND_DATAW fd = {};
	HANDLE hFind = FindFirstFileW(pattern, &fd);
	if (hFind == INVALID_HANDLE_VALUE) return 0;
	
	int loaded = 0;
	do {
		if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) continue;
		
		DockItem& item = outItems[loaded];
		item = DockItem();
		
		wchar_t fullPath[MAX_PATH] = {};
		swprintf(fullPath, MAX_PATH, L"%s\\%s", dir, fd.cFileName);
		
		// Strip ".lnk" (case-insensitive) for the hover tooltip label
		wchar_t label[64] = {};
		CopyStr(label, 64, fd.cFileName);
		size_t len = wcslen(label);
		if (len > 4 && _wcsicmp(label + len - 4, L".lnk") == 0) {
			label[len - 4] = L'\0';
		}
		
		CopyStr(item.label,    64,       label);
		CopyStr(item.target,   MAX_PATH, fullPath); // ShellExecuteW launches .lnk files directly
		CopyStr(item.iconPath, MAX_PATH, fullPath); // SHGetFileInfoW extracts the shortcut's icon
		item.procName[0] = L'\0';
		item.color       = {0.35f, 0.45f, 0.65f, 1.0f};
		++loaded;
	} while (loaded < maxItems && FindNextFileW(hFind, &fd));
	
	FindClose(hFind);
	return loaded;
}
