#define WIN32_LEAN_AND_MEAN

#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <dwmapi.h>
#include <cmath>
#include <cwchar>
#include "dock_config.h"
#include "system_utils.h"
#include "renderer.h"
#include "ini_loader.h"
#include "taskbar_loader.h"
#include "top_bar.h"

// --- Timer IDs ---
constexpr UINT_PTR TIMER_ANIM = 1;
constexpr UINT_PTR TIMER_INIT = 2;

// --- App State (Zero STL) ---
static DockRenderer g_renderer;
static TopBar       g_topBar;
static DockItem     g_items[MAX_DOCK_ITEMS];
static int          g_itemCount       = 0;
static int          g_pinnedCount     = 0;
static HWND         g_hwnd            = nullptr;
static float        g_mouseX          = -1000.0f;
static bool         g_hovering        = false;
static bool         g_autoHideEnabled = true;
static float        g_hideOffset      = 0.0f;
static int          g_frameCount      = 0;
static int          g_screenW         = 1920;
static int          g_screenH         = 1080;
static int          g_contextIdx      = -1;
static int          g_dragIdx         = -1;
static float        g_dragStartX      = 0.0f;
static bool         g_isDragging      = false;

static void ToggleAppWindow(const DockItem& item) {
	if (_wcsicmp(item.label, L"Settings") == 0 ||
		wcsstr(item.target, L"ms-settings:") != nullptr) {
		HWND target = item.runningHwnd;
		if (target && IsWindow(target)) {
			HWND root = GetAncestor(target, GA_ROOTOWNER);
			if (!root) root = target;
			
			DWORD cloaked = 0;
			DwmGetWindowAttribute(root, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
			bool isMinimized = (IsIconic(root) != FALSE) || (cloaked != 0) || (!IsWindowVisible(root));
			
			// If Settings is currently in front, minimize it cleanly
			if (GetForegroundWindow() == root && !isMinimized) {
				PostMessageW(root, WM_SYSCOMMAND, SC_MINIMIZE, 0);
				return;
			}
		}
		// Otherwise, use ms-settings: to reliably launch or un-cloak/restore it
		ShellExecuteW(nullptr, L"open", L"ms-settings:", nullptr, nullptr, SW_SHOWNORMAL);
		return;
	}
	
	HWND target = item.runningHwnd;
	if (!target || !IsWindow(target)) return;
	
	HWND root = GetAncestor(target, GA_ROOTOWNER);
	if (!root) root = target;
	
	// Check if UWP window is cloaked (hidden by Windows instead of classic IsIconic)
	DWORD cloaked = 0;
	DwmGetWindowAttribute(root, DWMWA_CLOAKED, &cloaked, sizeof(cloaked));
	
	HWND fg = GetForegroundWindow();
	bool isMinimized = (IsIconic(root) != FALSE) || (cloaked != 0) || (!IsWindowVisible(root));
	
	if (fg == root && !isMinimized) {
		PostMessageW(root, WM_SYSCOMMAND, SC_MINIMIZE, 0);
	} else {
		if (isMinimized) {
			ShowWindow(root, SW_RESTORE);
			PostMessageW(root, WM_SYSCOMMAND, SC_RESTORE, 0);
		}
		SetForegroundWindow(root);
		SwitchToThisWindow(root, TRUE);
	}
}

static bool IsRecycleBinFull() {
	SHQUERYRBINFO rbi = {};
	rbi.cbSize = sizeof(rbi);
	if (SUCCEEDED(SHQueryRecycleBinW(nullptr, &rbi))) {
		return rbi.i64NumItems > 0;
	}
	return false;
}

static DockItem CreateTrayItem() {
	DockItem t = {};
	CopyStr(t.label, 64, L"Background Apps");
	t.isTrayBtn    = true;
	t.currentScale = 1.0f;
	t.hitSize      = BASE_ICON;
	return t;
}

static DockItem CreateTrashItem() {
	DockItem t = {};
	CopyStr(t.label, 64, L"Recycle Bin");
	CopyStr(t.target, MAX_PATH, L"shell:RecycleBinFolder");
	t.isTrashBtn   = true;
	t.trashFull    = IsRecycleBinFull();
	t.currentScale = 1.0f;
	t.hitSize      = BASE_ICON;
	return t;
}

static void RefreshTrashState() {
	for (int i = 0; i < g_pinnedCount; ++i) {
		if (g_items[i].isTrashBtn) {
			g_items[i].trashFull = IsRecycleBinFull();
			break;
		}
	}
}

static void LoadMergedPinnedItems() {
	g_itemCount = 0;
	g_items[g_itemCount++] = CreateStartItem();
	
	DockItem iniItems[MAX_DOCK_ITEMS];
	int iniCount = LoadDockItemsFromIni(iniItems, MAX_DOCK_ITEMS - g_itemCount - 1);
	
	if (iniCount > 0) {
		// dock.ini exists: use it as the exact source of truth forever
		for (int i = 0; i < iniCount && g_itemCount < MAX_DOCK_ITEMS - 1; ++i) {
			g_items[g_itemCount++] = iniItems[i];
		}
	} else {
		// First run (no dock.ini yet): seed from Windows taskbar once, then lock it in
		DockItem tbItems[MAX_DOCK_ITEMS];
		int tbCount = LoadTaskbarPinnedItems(tbItems, MAX_DOCK_ITEMS - g_itemCount - 1);
		for (int i = 0; i < tbCount && g_itemCount < MAX_DOCK_ITEMS - 1; ++i) {
			bool dup = false;
			for (int j = 0; j < g_itemCount; ++j) {
				if (_wcsicmp(g_items[j].label, tbItems[i].label) == 0) {
					dup = true;
					break;
				}
			}
			if (!dup) g_items[g_itemCount++] = tbItems[i];
		}
		if (g_itemCount < MAX_DOCK_ITEMS) {
			g_items[g_itemCount++] = CreateTrashItem();
		}
		if (g_itemCount < MAX_DOCK_ITEMS) {
			g_items[g_itemCount++] = CreateTrayItem();
		}
		g_pinnedCount = g_itemCount;
		SaveDockItemsToIni(g_items, g_itemCount, g_pinnedCount);
		return;
	}
	
	if (g_itemCount < MAX_DOCK_ITEMS) {
		g_items[g_itemCount++] = CreateTrashItem();
	}
	if (g_itemCount < MAX_DOCK_ITEMS) {
		g_items[g_itemCount++] = CreateTrayItem();
	}
	g_pinnedCount = g_itemCount;
}

static int FindItemAtX(float x) {
	for (int i = 0; i < g_itemCount; ++i) {
		if (std::fabs(x - g_items[i].centerX) <= g_items[i].hitSize * 0.5f) {
			return i;
		}
	}
	return -1;
}

static void SyncRunningAndIcons(HWND hwnd) {
	if (RefreshRunningApps(hwnd, g_items, g_itemCount, MAX_DOCK_ITEMS, g_pinnedCount)) {
		for (int i = g_pinnedCount; i < g_itemCount; ++i) {
			if (!g_items[i].icon && !g_items[i].isStartBtn && !g_items[i].isTrashBtn) {
				g_items[i].icon = g_renderer.LoadIconBitmap(g_items[i].iconPath);
			}
		}
	}
}

static void TogglePinItem(int idx) {
	if (idx < 0 || idx >= g_itemCount) return;
	if (g_items[idx].isStartBtn || g_items[idx].isTrashBtn || g_items[idx].isTrayBtn) return;
	
	if (idx < g_pinnedCount) {
		DockItem removed = g_items[idx];
		for (int i = idx; i < g_itemCount - 1; ++i) g_items[i] = g_items[i + 1];
		--g_itemCount;
		--g_pinnedCount;
		SaveDockItemsToIni(g_items, g_itemCount, g_pinnedCount);
		if (removed.isRunning && removed.runningHwnd && IsWindow(removed.runningHwnd)) {
			g_items[g_itemCount++] = removed;
		} else if (removed.icon) {
			removed.icon->Release();
		}
	} else {
		DockItem pinned = g_items[idx];
		if (pinned.target[0] == L'\0' && pinned.procName[0] != L'\0') {
			CopyStr(pinned.target, MAX_PATH, pinned.procName);
		}
		int insertPos = g_pinnedCount;
		while (insertPos > 0 && (g_items[insertPos - 1].isTrashBtn || g_items[insertPos - 1].isTrayBtn)) {
			insertPos--;
		}
		for (int i = idx; i > insertPos; --i) g_items[i] = g_items[i - 1];
		g_items[insertPos] = pinned;
		++g_pinnedCount;
		SaveDockItemsToIni(g_items, g_itemCount, g_pinnedCount);
	}
}

static bool ShouldHideDock() {
	if (!g_autoHideEnabled || g_hovering) return false;
	
	// Keep dock visible when cursor is at the very bottom edge (trigger zone)
	POINT pt;
	GetCursorPos(&pt);
	if (pt.y >= g_screenH - 6 &&
		pt.x >= (g_screenW - WIN_W) / 2 &&
		pt.x <= (g_screenW + WIN_W) / 2) {
		return false;
	}
	
	HWND fg = GetForegroundWindow();
	if (!fg || fg == g_hwnd || fg == g_topBar.hwnd) return false;
	if (IsIconic(fg)) return false;
	
	// Skip desktop / shell windows
	wchar_t cls[64];
	GetClassNameW(fg, cls, 64);
	if (wcscmp(cls, L"Progman") == 0 || wcscmp(cls, L"WorkerW") == 0) {
		return false;
	}
	
	// Hide if maximized OR if the window's bottom edge crosses the dock threshold
	if (IsZoomed(fg)) return true;
	
	RECT fgRect = {};
	if (GetWindowRect(fg, &fgRect)) {
		const int thresholdY = g_screenH - (int)(DOCK_H + 18.0f);
		if (fgRect.bottom > thresholdY) {
			return true;
		}
	}
	return false;
}

static void UpdateAutoHidePosition() {
	float targetOffset = ShouldHideDock() ? (WIN_H - 4.0f) : 0.0f;
	float prevOffset = g_hideOffset;
	g_hideOffset += (targetOffset - g_hideOffset) * 0.22f;
	
	if (std::fabs(g_hideOffset - targetOffset) < 0.5f) {
		g_hideOffset = targetOffset;
	}
	if (std::fabs(g_hideOffset - prevOffset) > 0.1f) {
		int newY = (g_screenH - (int)WIN_H) + (int)g_hideOffset;
		SetWindowPos(g_hwnd, HWND_TOPMOST, (g_screenW - WIN_W) / 2, newY, WIN_W, (int)WIN_H,
					 SWP_NOACTIVATE | SWP_NOSIZE);
	}
}

static void ShowAppContextMenu(HWND hwnd, int itemIdx) {
	g_contextIdx = itemIdx;
	POINT pt;
	GetCursorPos(&pt);
	
	const DockItem& item = g_items[itemIdx];
	HMENU hMenu = CreatePopupMenu();
	
	AppendMenuW(hMenu, MF_STRING, ID_MENU_OPEN,
				item.isRunning ? L"Focus / Restore" : L"Open");
	
	bool isPinned = (itemIdx < g_pinnedCount);
	AppendMenuW(hMenu, MF_STRING, ID_MENU_PIN,
				isPinned ? L"Unpin from Dock" : L"Pin to Dock");
	
	if (item.isRunning && item.runningHwnd && IsWindow(item.runningHwnd)) {
		AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
		AppendMenuW(hMenu, MF_STRING, ID_MENU_CLOSE, L"Close Window");
	}
	
	SetForegroundWindow(hwnd);
	TrackPopupMenu(hMenu, TPM_BOTTOMALIGN | TPM_LEFTALIGN | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
	DestroyMenu(hMenu);
}

static void ShowDockContextMenu(HWND hwnd) {
	g_contextIdx = -1;
	POINT pt;
	GetCursorPos(&pt);
	
	HMENU hMenu = CreatePopupMenu();
	AppendMenuW(hMenu, MF_STRING | (g_autoHideEnabled ? MF_CHECKED : MF_UNCHECKED),
				ID_MENU_AUTOHIDE, L"Auto-Hide on Threshold");
	AppendMenuW(hMenu, MF_STRING | (IsStartupEnabled() ? MF_CHECKED : MF_UNCHECKED),
				ID_MENU_STARTUP,  L"Launch on Windows Startup");
	AppendMenuW(hMenu, MF_STRING, ID_MENU_REFRESH, L"Refresh Running Apps");
	AppendMenuW(hMenu, MF_STRING, ID_MENU_RELOAD,  L"Reload Apps");
	AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
	AppendMenuW(hMenu, MF_STRING, ID_MENU_QUIT,    L"Quit & Restore Taskbar");
	
	SetForegroundWindow(hwnd);
	TrackPopupMenu(hMenu, TPM_BOTTOMALIGN | TPM_LEFTALIGN | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
	DestroyMenu(hMenu);
}

#include <dwmapi.h>
static HWND       g_thumbHwnd     = nullptr;
static HTHUMBNAIL g_thumbs[4]     = {};
static HWND       g_thumbSrcs[4]  = {};
static RECT       g_thumbRects[4] = {};
static int        g_thumbCount    = 0;
static HWND       g_thumbPrimary  = nullptr;

static LRESULT CALLBACK ThumbWndProc(HWND h, UINT m, WPARAM w, LPARAM l) {
	if (m == WM_LBUTTONDOWN) {
		int x = (short)LOWORD(l), y = (short)HIWORD(l);
		for (int i = 0; i < g_thumbCount; ++i) {
			if (x >= g_thumbRects[i].left && x <= g_thumbRects[i].right &&
				y >= g_thumbRects[i].top  && y <= g_thumbRects[i].bottom) {
				HWND target = g_thumbSrcs[i];
				if (target && IsWindow(target)) {
					if (IsIconic(target)) ShowWindow(target, SW_RESTORE);
					SetForegroundWindow(target);
				}
				break;
			}
		}
		return 0;
	}
	return DefWindowProcW(h, m, w, l);
}

static void ClearThumbnails() {
	for (int i = 0; i < 4; ++i) {
		if (g_thumbs[i]) { DwmUnregisterThumbnail(g_thumbs[i]); g_thumbs[i] = nullptr; }
		g_thumbSrcs[i] = nullptr;
	}
	g_thumbCount   = 0;
	g_thumbPrimary = nullptr;
	if (g_thumbHwnd) ShowWindow(g_thumbHwnd, SW_HIDE);
}

static void UpdateHoverThumbnail(HWND dockHwnd, int hoverIdx) {
	HWND target = (hoverIdx >= 0 && g_items[hoverIdx].isRunning && g_items[hoverIdx].runningHwnd &&
				   IsWindow(g_items[hoverIdx].runningHwnd) && !g_isDragging)
		? g_items[hoverIdx].runningHwnd : nullptr;
	if (!target) { ClearThumbnails(); return; }
	if (!g_thumbHwnd) {
		WNDCLASSEXW wc = { sizeof(wc) };
		wc.lpfnWndProc   = ThumbWndProc;
		wc.hInstance     = GetModuleHandleW(nullptr);
		wc.lpszClassName = L"MiniMacThumbPreview";
		wc.hbrBackground = (HBRUSH)GetStockObject(BLACK_BRUSH);
		RegisterClassExW(&wc);
		g_thumbHwnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
			wc.lpszClassName, L"", WS_POPUP, 0, 0, 200, 120, nullptr, nullptr, wc.hInstance, nullptr);
		if (g_thumbHwnd) {
			DWORD corner = 2; // DWMWCP_ROUND
			COLORREF border = RGB(90, 95, 110);
			DwmSetWindowAttribute(g_thumbHwnd, 33 /*DWMWA_WINDOW_CORNER_PREFERENCE*/, &corner, sizeof(corner));
			DwmSetWindowAttribute(g_thumbHwnd, 34 /*DWMWA_BORDER_COLOR*/, &border, sizeof(border));
		}
	}
	if (!g_thumbHwnd) return;
	if (g_thumbPrimary != target) {
		ClearThumbnails();
		g_thumbPrimary = target;
		struct EnumCtx {
			wchar_t exe[MAX_PATH]; HWND list[4]; int count;
			static BOOL CALLBACK EnumProc(HWND hw, LPARAM lp) {
				auto* c = reinterpret_cast<EnumCtx*>(lp);
				if (c->count >= 4) return FALSE;
				if (!IsWindowVisible(hw) || GetWindowTextLengthW(hw) == 0) return TRUE;
				if (GetWindowLongW(hw, GWL_EXSTYLE) & WS_EX_TOOLWINDOW) return TRUE;
				DWORD p = 0; GetWindowThreadProcessId(hw, &p);
				HANDLE h = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, p);
				if (h) {
					wchar_t path[MAX_PATH] = {}; DWORD sz = MAX_PATH;
					if (QueryFullProcessImageNameW(h, 0, path, &sz) && _wcsicmp(path, c->exe) == 0) {
						c->list[c->count++] = hw;
					}
					CloseHandle(h);
				}
				return TRUE;
			}
		} ctx = {};
		DWORD pid = 0; GetWindowThreadProcessId(target, &pid);
		HANDLE hp = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
		if (hp) { DWORD sz = MAX_PATH; QueryFullProcessImageNameW(hp, 0, ctx.exe, &sz); CloseHandle(hp); }
		EnumWindows(EnumCtx::EnumProc, reinterpret_cast<LPARAM>(&ctx));
		if (ctx.count == 0) { ctx.list[0] = target; ctx.count = 1; }
		int pad = 6, curX = pad, maxH = 0;
		for (int i = 0; i < ctx.count; ++i) {
			if (SUCCEEDED(DwmRegisterThumbnail(g_thumbHwnd, ctx.list[i], &g_thumbs[g_thumbCount])) && g_thumbs[g_thumbCount]) {
				SIZE srcSz = { 180, 110 };
				DwmQueryThumbnailSourceSize(g_thumbs[g_thumbCount], &srcSz);
				if (srcSz.cx <= 0 || srcSz.cy <= 0) { srcSz.cx = 180; srcSz.cy = 110; }
				float scale = (180.0f / srcSz.cx < 110.0f / srcSz.cy) ? (180.0f / srcSz.cx) : (110.0f / srcSz.cy);
				int w = (int)(srcSz.cx * scale); if (w < 60) w = 60;
				int h = (int)(srcSz.cy * scale); if (h < 40) h = 40;
				RECT dst = { curX, pad, curX + w, pad + h };
				DWM_THUMBNAIL_PROPERTIES props = {};
				props.dwFlags = DWM_TNP_VISIBLE | DWM_TNP_RECTDESTINATION | DWM_TNP_OPACITY;
				props.fVisible = TRUE; props.opacity = 255; props.rcDestination = dst;
				DwmUpdateThumbnailProperties(g_thumbs[g_thumbCount], &props);
				g_thumbSrcs[g_thumbCount]  = ctx.list[i];
				g_thumbRects[g_thumbCount] = dst;
				g_thumbCount++;
				curX += w + pad;
				if (h + pad * 2 > maxH) maxH = h + pad * 2;
			}
		}
		if (g_thumbCount == 0) { ShowWindow(g_thumbHwnd, SW_HIDE); return; }
		RECT drc = {}; GetWindowRect(dockHwnd, &drc);
		int x = drc.left + (int)g_items[hoverIdx].centerX - curX / 2;
		int y = drc.top - maxH - 8;
		int sw = GetSystemMetrics(SM_CXSCREEN);
		if (x < 4) x = 4;
		if (x + curX > sw - 4) x = sw - curX - 4;
		if (y < 4) y = 4;
		SetWindowPos(g_thumbHwnd, HWND_TOPMOST, x, y, curX, maxH, SWP_NOACTIVATE);
		ShowWindow(g_thumbHwnd, SW_SHOWNOACTIVATE);
	}
}

LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
	switch (msg) {
	case WM_CREATE:
		DragAcceptFiles(hwnd, TRUE);
		LoadMergedPinnedItems();
		g_renderer.Init(hwnd);
		EnableTransparentWindow(hwnd);
		SetTaskbarVisibility(false);
		SetTimer(hwnd, TIMER_ANIM, 16, nullptr);
		SetTimer(hwnd, TIMER_INIT, 50, nullptr); // Defer heavy icon loading until after first paint
		return 0;
		
	case WM_MOUSEACTIVATE:
		return MA_NOACTIVATE;
		
		case WM_NCHITTEST: {
			POINT pt = { GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam) };
			ScreenToClient(hwnd, &pt);
			const D2D1_RECT_F& r = g_renderer.lastPillRect;
			if (pt.x >= r.left && pt.x <= r.right &&
				pt.y >= r.top && pt.y <= r.bottom) {
				return HTCLIENT;
			}
			return HTTRANSPARENT;
		}
		
		case WM_DROPFILES: {
			HDROP hDrop = reinterpret_cast<HDROP>(wParam);
			POINT pt;
			if (DragQueryPoint(hDrop, &pt)) {
				int idx = FindItemAtX((float)pt.x);
				if (idx >= 0 && !g_items[idx].isStartBtn && !g_items[idx].isTrashBtn && g_items[idx].target[0] != L'\0') {
					wchar_t filePath[MAX_PATH] = {};
					wchar_t param[MAX_PATH + 4] = {};
					UINT count = DragQueryFileW(hDrop, 0xFFFFFFFF, nullptr, 0);
					for (UINT i = 0; i < count; ++i) {
						if (DragQueryFileW(hDrop, i, filePath, MAX_PATH)) {
							swprintf(param, MAX_PATH + 4, L"\"%ls\"", filePath);
							ShellExecuteW(nullptr, L"open", g_items[idx].target,
										  param, nullptr, SW_SHOWNORMAL);
						}
					}
				}
			}
			DragFinish(hDrop);
			return 0;
		}
		
		case WM_MOUSEMOVE: {
			float mx = (float)GET_X_LPARAM(lParam);
			g_mouseX = mx;
			if (!g_hovering) {
				g_hovering = true;
				TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
				TrackMouseEvent(&tme);
			}
			if (g_dragIdx >= 0 && (wParam & MK_LBUTTON)) {
				if (!g_isDragging && std::fabs(mx - g_dragStartX) > 6.0f) {
					g_isDragging = true;
				}
				if (g_isDragging) {
					int maxDragIdx = (g_pinnedCount > 0 && g_items[g_pinnedCount - 1].isTrashBtn)
					? (g_pinnedCount - 2)
					: (g_pinnedCount - 1);
					int target = g_dragIdx;
					if (g_dragIdx > 1 && mx < g_items[g_dragIdx - 1].centerX) {
						target = g_dragIdx - 1;
					} else if (g_dragIdx < maxDragIdx && mx > g_items[g_dragIdx + 1].centerX) {
						target = g_dragIdx + 1;
					}
					if (target != g_dragIdx) {
						DockItem tmp       = g_items[g_dragIdx];
						g_items[g_dragIdx] = g_items[target];
						g_items[target]    = tmp;
						g_dragIdx = target;
					}
				}
			}
			UpdateHoverThumbnail(hwnd, FindItemAtX(mx));
			return 0;
		}
		
	case WM_MOUSELEAVE:
		g_hovering = false;
		UpdateHoverThumbnail(hwnd, -1);
		return 0;
		
		case WM_LBUTTONDOWN: {
			float x = (float)GET_X_LPARAM(lParam);
			int idx = FindItemAtX(x);
			if (idx >= 0) {
				if (!g_items[idx].isStartBtn && !g_items[idx].isTrashBtn && !g_items[idx].isTrayBtn && idx < g_pinnedCount) {
					g_dragIdx    = idx;
					g_dragStartX = x;
					g_isDragging = false;
					SetCapture(hwnd);
				} else {
					DockItem& item = g_items[idx];
					if (item.isStartBtn) {
						HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr);
						if (tray) {
							PostMessageW(tray, WM_SYSCOMMAND, SC_TASKLIST, 0);
						} else {
							keybd_event(VK_LWIN, 0, 0, 0);
							keybd_event(VK_LWIN, 0, KEYEVENTF_KEYUP, 0);
						}
					} else if (item.isTrayBtn) {
						HWND overflow = FindWindowW(L"TopLevelWindowForOverflowXamlIsland", nullptr);
						if (!overflow || !IsWindowVisible(overflow)) {
							overflow = FindWindowW(L"NotifyIconOverflowWindow", nullptr);
						}
						if (overflow && IsWindowVisible(overflow)) {
							PostMessageW(overflow, WM_CLOSE, 0, 0);
						} else {
							INPUT in[6] = {};
							in[0].type = INPUT_KEYBOARD; in[0].ki.wVk = VK_LWIN;
							in[1].type = INPUT_KEYBOARD; in[1].ki.wVk = 'B';
							in[2].type = INPUT_KEYBOARD; in[2].ki.wVk = 'B';       in[2].ki.dwFlags = KEYEVENTF_KEYUP;
							in[3].type = INPUT_KEYBOARD; in[3].ki.wVk = VK_LWIN;   in[3].ki.dwFlags = KEYEVENTF_KEYUP;
							in[4].type = INPUT_KEYBOARD; in[4].ki.wVk = VK_RETURN;
							in[5].type = INPUT_KEYBOARD; in[5].ki.wVk = VK_RETURN; in[5].ki.dwFlags = KEYEVENTF_KEYUP;
							SendInput(6, in, sizeof(INPUT));
						}
					} else if (item.isTrashBtn) {
						item.bounceTime = 0.65f;
						ShellExecuteW(nullptr, L"open", L"shell:RecycleBinFolder", nullptr, nullptr, SW_SHOWNORMAL);
					} else if (item.isRunning && item.runningHwnd && IsWindow(item.runningHwnd)) {
						ToggleAppWindow(item);
					}
				}
			}
			return 0;
		}
		
		case WM_LBUTTONUP: {
			if (g_dragIdx >= 0) {
				ReleaseCapture();
				if (g_isDragging) {
					SaveDockItemsToIni(g_items, g_itemCount, g_pinnedCount);
				} else {
					DockItem& item = g_items[g_dragIdx];
					if (item.isRunning && item.runningHwnd && IsWindow(item.runningHwnd)) {
						ToggleAppWindow(item);
					} else {
						item.bounceTime = 0.65f;
						ShellExecuteW(nullptr, L"open", item.target, nullptr, nullptr, SW_SHOWNORMAL);
					}
				}
				g_dragIdx    = -1;
				g_isDragging = false;
			}
			return 0;
		}
		
		case WM_RBUTTONUP: {
			int idx = FindItemAtX((float)GET_X_LPARAM(lParam));
			if (idx >= 0 && g_items[idx].isTrashBtn) {
				POINT pt; GetCursorPos(&pt);
				HMENU hMenu = CreatePopupMenu();
				AppendMenuW(hMenu, MF_STRING, ID_MENU_OPEN, L"Open Recycle Bin");
				if (g_items[idx].trashFull) {
					AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
					AppendMenuW(hMenu, MF_STRING, ID_MENU_EMPTY_TRASH, L"Empty Recycle Bin");
				}
				g_contextIdx = idx;
				SetForegroundWindow(hwnd);
				TrackPopupMenu(hMenu, TPM_BOTTOMALIGN | TPM_LEFTALIGN | TPM_RIGHTBUTTON, pt.x, pt.y, 0, hwnd, nullptr);
				DestroyMenu(hMenu);
			} else if (idx >= 0 && !g_items[idx].isStartBtn) {
				ShowAppContextMenu(hwnd, idx);
			} else {
				ShowDockContextMenu(hwnd);
			}
			return 0;
		}
		
	case WM_COMMAND:
		switch (LOWORD(wParam)) {
		case ID_MENU_OPEN:
			if (g_contextIdx >= 0 && g_contextIdx < g_itemCount) {
				DockItem& item = g_items[g_contextIdx];
				if (item.isRunning && item.runningHwnd && IsWindow(item.runningHwnd)) {
					ToggleAppWindow(item);
				} else {
					item.bounceTime = 0.65f;
					ShellExecuteW(nullptr, L"open", item.target, nullptr, nullptr, SW_SHOWNORMAL);
				}
			}
			g_contextIdx = -1;
			break;
			
		case ID_MENU_EMPTY_TRASH:
			SHEmptyRecycleBinW(hwnd, nullptr, 0);
			RefreshTrashState();
			g_contextIdx = -1;
			break;
			
		case ID_MENU_CLOSE:
			if (g_contextIdx >= 0 && g_contextIdx < g_itemCount) {
				HWND target = g_items[g_contextIdx].runningHwnd;
				if (target && IsWindow(target)) {
					PostMessageW(target, WM_CLOSE, 0, 0);
				}
			}
			g_contextIdx = -1;
			break;
			
		case ID_MENU_PIN:
			TogglePinItem(g_contextIdx);
			g_contextIdx = -1;
			break;
			
		case ID_MENU_AUTOHIDE:
			g_autoHideEnabled = !g_autoHideEnabled;
			break;
			
		case ID_MENU_STARTUP:
			SetStartupEnabled(!IsStartupEnabled());
			break;
			
		case ID_MENU_REFRESH:
			SyncRunningAndIcons(hwnd);
			RefreshTrashState();
			break;
			
		case ID_MENU_RELOAD:
			for (int i = 0; i < g_itemCount; ++i) {
				if (g_items[i].icon) { g_items[i].icon->Release(); g_items[i].icon = nullptr; }
			}
			LoadMergedPinnedItems();
			g_renderer.LoadAllIcons(g_items, g_itemCount);
			SyncRunningAndIcons(hwnd);
			break;
			
		case ID_MENU_QUIT:
			DestroyWindow(hwnd);
			break;
		}
		if (LOWORD(wParam) >= 2000 && LOWORD(wParam) < 2000 + g_bgAppCount) {
			HWND target = g_bgApps[LOWORD(wParam) - 2000].hwnd;
			if (target && IsWindow(target)) {
				ShowWindow(target, SW_RESTORE);
				SetForegroundWindow(target);
				SwitchToThisWindow(target, TRUE);
			}
		}
		return 0;
		
	case WM_KEYDOWN:
		if (wParam == VK_ESCAPE) DestroyWindow(hwnd);
		return 0;
		
		case WM_TIMER: {
			if (wParam == TIMER_INIT) {
				KillTimer(hwnd, TIMER_INIT);
				g_renderer.LoadAllIcons(g_items, g_itemCount);
				SyncRunningAndIcons(hwnd);
				return 0;
			}
			
			// Keep Windows auto-hide taskbar suppressed if Explorer tries to pop it back up
			HWND tray = FindWindowW(L"Shell_TrayWnd", nullptr);
			if (tray && IsWindowVisible(tray)) {
				SetTaskbarVisibility(false);
			}
			
			if (++g_frameCount % 10 == 0) {
				SyncRunningAndIcons(hwnd);
				RefreshTrashState();
				g_topBar.Update(hwnd);
			}
			UpdateAutoHidePosition();
			g_renderer.UpdateLayout(g_items, g_itemCount, g_pinnedCount, g_mouseX, g_hovering);
			g_renderer.Render(g_items, g_itemCount, g_pinnedCount, g_mouseX, g_hovering);
			return 0;
		}
		
	case WM_DESTROY:
		UpdateHoverThumbnail(hwnd, -1);
		if (g_thumbHwnd) { DestroyWindow(g_thumbHwnd); g_thumbHwnd = nullptr; }
		KillTimer(hwnd, TIMER_ANIM);
		KillTimer(hwnd, TIMER_INIT);
		SetTaskbarVisibility(true);
		RestoreOriginalWorkArea();
		g_topBar.Cleanup();
		g_renderer.Cleanup(g_items, g_itemCount);
		PostQuitMessage(0);
		return 0;
	}
	return DefWindowProcW(hwnd, msg, wParam, lParam);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int) {
	// Prevent duplicate background instances
	HANDLE hMutex = CreateMutexW(nullptr, TRUE, L"MiniMacDock_SingleInstance");
	if (GetLastError() == ERROR_ALREADY_EXISTS) {
		if (hMutex) CloseHandle(hMutex);
		return 0;
	}
	
	WNDCLASSW wc = {};
	wc.lpfnWndProc = WndProc;
	wc.hInstance = hInst;
	wc.lpszClassName = L"MiniMacDock";
	wc.hCursor = LoadCursorW(nullptr, MAKEINTRESOURCEW(32512));
	RegisterClassW(&wc);
	
	g_screenW = GetSystemMetrics(SM_CXSCREEN);
	g_screenH = GetSystemMetrics(SM_CYSCREEN);
	
	g_hwnd = CreateWindowExW(
							 WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
							 wc.lpszClassName, L"MiniMacDock",
							 WS_POPUP,
							 (g_screenW - WIN_W) / 2, g_screenH - (int)WIN_H,
							 WIN_W, (int)WIN_H,
							 nullptr, nullptr, hInst, nullptr
							 );
	
	ShowWindow(g_hwnd, SW_SHOWNOACTIVATE);
	g_topBar.Init(hInst, g_screenW, g_hwnd);
	
	// Call AFTER g_topBar.Init so ABM_SETPOS doesn't overwrite the bottom work area
	SetFullBottomWorkArea(TopBar::BAR_H, g_screenW, g_screenH);
	
	MSG msg;
	while (GetMessageW(&msg, nullptr, 0, 0)) {
		TranslateMessage(&msg);
		DispatchMessageW(&msg);
	}
	
	if (hMutex) {
		ReleaseMutex(hMutex);
		CloseHandle(hMutex);
	}
	return 0;
}
