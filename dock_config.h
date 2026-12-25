#pragma once
#include <windows.h>
#include <d2d1.h>
#include <cwchar>

// --- Layout & Animation Constants ---
constexpr int   WIN_W          = 960;
constexpr float WIN_H          = 148.0f;
constexpr float BASE_ICON      = 48.0f;
constexpr float MAX_SCALE      = 1.48f;
constexpr float ICON_GAP       = 14.0f;
constexpr float DOCK_PAD_X     = 24.0f;
constexpr float DOCK_H         = 74.0f;
constexpr float MAG_SIGMA      = 68.0f;
constexpr int   MAX_DOCK_ITEMS = 64;

// --- Menu IDs ---
enum MenuID {
	ID_MENU_AUTOHIDE = 1001,
	ID_MENU_REFRESH  = 1002,
	ID_MENU_QUIT     = 1003,
	ID_MENU_RELOAD   = 1004,
	ID_MENU_PIN      = 1005,
	ID_MENU_STARTUP  = 1006,
	ID_MENU_TASKMGR  = 1007,
	ID_MENU_OPEN     = 1008,
	ID_MENU_CLOSE    = 1009
};
constexpr int ID_MENU_EMPTY_TRASH = 109;

// --- Dock Item Model (Zero STL) ---
struct DockItem {
	wchar_t      label[64]          = {};
	wchar_t      target[MAX_PATH]   = {};
	wchar_t      iconPath[MAX_PATH] = {};
	wchar_t      procName[64]       = {};
	D2D1_COLOR_F color              = {0.35f, 0.45f, 0.65f, 1.0f};
	ID2D1Bitmap* icon               = nullptr;
	HWND         runningHwnd        = nullptr;
	bool         isRunning          = false;
	bool         isStartBtn         = false;
	float        currentScale       = 1.0f;
	float        centerX            = 0.0f;
	float        hitSize            = BASE_ICON;
	float 		 bounceTime 		= 0.0f; // > 0.0f while bouncing after launch
	bool 		 isTrashBtn 		= false;
	bool 		 trashFull  		= false;
	bool 		 isTrayBtn  		= false;
};

inline void CopyStr(wchar_t* dst, size_t dstCount, const wchar_t* src) {
	if (!dst || dstCount == 0) return;
	if (!src) { dst[0] = L'\0'; return; }
	wcsncpy(dst, src, dstCount - 1);
	dst[dstCount - 1] = L'\0';
}

inline DockItem CreateStartItem() {
	DockItem start;
	CopyStr(start.label, 64, L"Start");
	start.isStartBtn = true;
	start.color      = {0.0f, 0.47f, 0.84f, 1.0f};
	return start;
}

inline int CreateDefaultDockItems(DockItem* outItems, int maxItems) {
	struct DefaultDef {
		const wchar_t* label;
		const wchar_t* target;
		const wchar_t* iconPath;
		const wchar_t* procName;
		D2D1_COLOR_F   color;
	};
	
	static const DefaultDef defs[] = {
		{ L"Terminal", L"wt.exe",       L"C:\\Windows\\System32\\cmd.exe",     L"windowsterminal.exe", {0.18f, 0.18f, 0.22f, 1.0f} },
		{ L"Notepad",  L"notepad.exe",  L"C:\\Windows\\System32\\notepad.exe", L"notepad.exe",         {0.95f, 0.72f, 0.20f, 1.0f} },
		{ L"Calc",     L"calc.exe",     L"C:\\Windows\\System32\\calc.exe",    L"calculatorapp.exe",   {0.25f, 0.78f, 0.48f, 1.0f} },
		{ L"Settings", L"ms-settings:", L"C:\\Windows\\System32\\control.exe", L"systemsettings.exe",  {0.55f, 0.58f, 0.65f, 1.0f} }
	};
	
	int count = (int)(sizeof(defs) / sizeof(defs[0]));
	if (count > maxItems) count = maxItems;
	
	for (int i = 0; i < count; ++i) {
		DockItem item;
		CopyStr(item.label,    64,       defs[i].label);
		CopyStr(item.target,   MAX_PATH, defs[i].target);
		CopyStr(item.iconPath, MAX_PATH, defs[i].iconPath);
		CopyStr(item.procName, 64,       defs[i].procName);
		item.color = defs[i].color;
		outItems[i] = item;
	}
	return count;
}
