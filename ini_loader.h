#pragma once
#include <windows.h>
#include <cwchar>
#include "dock_config.h"

inline void GetIniPath(wchar_t* outPath, size_t outCount) {
	if (!outPath || outCount == 0) return;
	outPath[0] = L'\0';
	
	wchar_t buf[MAX_PATH] = {};
	GetModuleFileNameW(nullptr, buf, MAX_PATH);
	
	wchar_t* lastSlash = nullptr;
	for (wchar_t* p = buf; *p; ++p) {
		if (*p == L'\\' || *p == L'/') lastSlash = p;
	}
	if (lastSlash) {
		*(lastSlash + 1) = L'\0';
		CopyStr(outPath, outCount, buf);
		wcscat_s(outPath, outCount, L"dock.ini");
	} else {
		CopyStr(outPath, outCount, L"dock.ini");
	}
}

inline void SaveDockItemsToIni(const DockItem* items, int itemCount, int pinnedCount) {
	wchar_t iniPath[MAX_PATH] = {};
	GetIniPath(iniPath, MAX_PATH);
	
	wchar_t tmpPath[MAX_PATH] = {};
	CopyStr(tmpPath, MAX_PATH, iniPath);
	wcscat_s(tmpPath, MAX_PATH, L".tmp");
	DeleteFileW(tmpPath);
	
	// Write UTF-16LE BOM so WritePrivateProfileStringW preserves Unicode characters
	HANDLE hTmp = CreateFileW(tmpPath, GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
	if (hTmp != INVALID_HANDLE_VALUE) {
		const WORD bom = 0xFEFF;
		DWORD written = 0;
		WriteFile(hTmp, &bom, sizeof(bom), &written, nullptr);
		CloseHandle(hTmp);
	}
	
	int saved = 0;
	wchar_t sec[32] = {};
	for (int i = 0; i < pinnedCount && i < itemCount; ++i) {
		const DockItem& it = items[i];
		if (it.isStartBtn || it.isTrashBtn || it.isTrayBtn || it.target[0] == L'\0') continue;
		
		swprintf(sec, 32, L"App%d", saved++);
		WritePrivateProfileStringW(sec, L"Label",  it.label,    tmpPath);
		WritePrivateProfileStringW(sec, L"Target", it.target,   tmpPath);
		WritePrivateProfileStringW(sec, L"Icon",   it.iconPath, tmpPath);
		WritePrivateProfileStringW(sec, L"Proc",   it.procName, tmpPath);
	}
	
	wchar_t countBuf[16] = {};
	swprintf(countBuf, 16, L"%d", saved);
	WritePrivateProfileStringW(L"General", L"Count", countBuf, tmpPath);
	// Flush Windows INI cache before moving the temp file
	WritePrivateProfileStringW(nullptr, nullptr, nullptr, tmpPath);
	
	if (GetFileAttributesW(iniPath) != INVALID_FILE_ATTRIBUTES) {
		wchar_t bakPath[MAX_PATH] = {};
		CopyStr(bakPath, MAX_PATH, iniPath);
		wcscat_s(bakPath, MAX_PATH, L".bak");
		CopyFileW(iniPath, bakPath, FALSE);
	}
	MoveFileExW(tmpPath, iniPath, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

inline void WriteDefaultIni(const wchar_t* iniPath) {
	WritePrivateProfileStringW(L"General", L"Count", L"4", iniPath);
	
	auto writeApp = [&](int idx, const wchar_t* label, const wchar_t* target,
						const wchar_t* icon, const wchar_t* proc) {
		wchar_t sec[32] = {};
		swprintf(sec, 32, L"App%d", idx);
		WritePrivateProfileStringW(sec, L"Label",  label,  iniPath);
		WritePrivateProfileStringW(sec, L"Target", target, iniPath);
		WritePrivateProfileStringW(sec, L"Icon",   icon,   iniPath);
		WritePrivateProfileStringW(sec, L"Proc",   proc,   iniPath);
	};
	
	writeApp(0, L"Terminal", L"wt.exe",       L"C:\\Windows\\System32\\cmd.exe",     L"windowsterminal.exe");
	writeApp(1, L"Notepad",  L"notepad.exe",  L"C:\\Windows\\System32\\notepad.exe", L"notepad.exe");
	writeApp(2, L"Calc",     L"calc.exe",     L"C:\\Windows\\System32\\calc.exe",    L"calculatorapp.exe");
	writeApp(3, L"Settings", L"ms-settings:", L"C:\\Windows\\System32\\control.exe", L"systemsettings.exe");
}

inline int LoadDockItemsFromIni(DockItem* outItems, int maxItems) {
	wchar_t iniPath[MAX_PATH] = {};
	GetIniPath(iniPath, MAX_PATH);
	
	wchar_t bakPath[MAX_PATH] = {};
	CopyStr(bakPath, MAX_PATH, iniPath);
	wcscat_s(bakPath, MAX_PATH, L".bak");
	
	if (GetFileAttributesW(iniPath) == INVALID_FILE_ATTRIBUTES) {
		if (GetFileAttributesW(bakPath) != INVALID_FILE_ATTRIBUTES) {
			CopyFileW(bakPath, iniPath, FALSE);
		} else {
			WriteDefaultIni(iniPath);
		}
	}
	
	int count = GetPrivateProfileIntW(L"General", L"Count", 0, iniPath);
	if (count <= 0 && GetFileAttributesW(bakPath) != INVALID_FILE_ATTRIBUTES) {
		CopyFileW(bakPath, iniPath, FALSE);
		WritePrivateProfileStringW(nullptr, nullptr, nullptr, iniPath);
		count = GetPrivateProfileIntW(L"General", L"Count", 0, iniPath);
	}
	if (count <= 0) return CreateDefaultDockItems(outItems, maxItems);
	
	int loaded = 0;
	wchar_t sec[32] = {};
	wchar_t buf[MAX_PATH] = {};
	
	for (int i = 0; i < count && loaded < maxItems; ++i) {
		swprintf(sec, 32, L"App%d", i);
		
		DockItem item;
		GetPrivateProfileStringW(sec, L"Label",  L"", buf, MAX_PATH, iniPath);
		CopyStr(item.label, 64, buf);
		GetPrivateProfileStringW(sec, L"Target", L"", buf, MAX_PATH, iniPath);
		CopyStr(item.target, MAX_PATH, buf);
		GetPrivateProfileStringW(sec, L"Icon",   L"", buf, MAX_PATH, iniPath);
		CopyStr(item.iconPath, MAX_PATH, buf);
		GetPrivateProfileStringW(sec, L"Proc",   L"", buf, MAX_PATH, iniPath);
		CopyStr(item.procName, 64, buf);
		
		item.color = {0.35f, 0.45f, 0.65f, 1.0f};
		if (item.target[0] != L'\0') {
			outItems[loaded++] = item;
		}
	}
	
	return (loaded == 0) ? CreateDefaultDockItems(outItems, maxItems) : loaded;
}
