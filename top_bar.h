#pragma once
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <d2d1.h>
#include <dwrite.h>
#include <dwmapi.h>
#include <cwchar>
#include <cwctype>
#include "dock_config.h"
#include "system_utils.h"
#include "calendar_popup.h"

class TopBar {
public:
	static constexpr int BAR_H = 28;
	HWND hwnd = nullptr;
	HWND dockHwnd = nullptr;
	bool appBarRegistered = false;
	CalendarPopup          calendar;
	ID2D1Factory*          d2dFactory = nullptr;
	ID2D1HwndRenderTarget* rt         = nullptr;
	IDWriteFactory*        dwFactory  = nullptr;
	IDWriteTextFormat*     fontBold   = nullptr;
	IDWriteTextFormat*     fontRight  = nullptr;
	wchar_t                activeApp[64] = L"Desktop";
	
	// CPU delta tracking
	ULONGLONG prevIdle  = 0;
	ULONGLONG prevTotal = 0;
	int       cpuPct    = 0;
	
	static ULONGLONG FileTimeToU64(const FILETIME& ft) {
		return (((ULONGLONG)ft.dwHighDateTime) << 32) | ft.dwLowDateTime;
	}
	
	int GetCpuPercent() {
		FILETIME idleFT, kernelFT, userFT;
		if (!GetSystemTimes(&idleFT, &kernelFT, &userFT)) return cpuPct;
		
		ULONGLONG idle  = FileTimeToU64(idleFT);
		ULONGLONG total = FileTimeToU64(kernelFT) + FileTimeToU64(userFT);
		
		if (prevTotal > 0 && total > prevTotal) {
			ULONGLONG dIdle  = idle - prevIdle;
			ULONGLONG dTotal = total - prevTotal;
			ULONGLONG used   = (dTotal > dIdle) ? (dTotal - dIdle) : 0;
			cpuPct = (int)((used * 100) / dTotal);
			if (cpuPct < 0) cpuPct = 0;
			if (cpuPct > 100) cpuPct = 100;
		}
		prevIdle  = idle;
		prevTotal = total;
		return cpuPct;
	}
	
	static int GetRamPercent() {
		MEMORYSTATUSEX ms = {};
		ms.dwLength = sizeof(ms);
		if (GlobalMemoryStatusEx(&ms)) {
			return (int)ms.dwMemoryLoad;
		}
		return 0;
	}
	
	static void AppendStr(wchar_t* buf, int& idx, const wchar_t* s) {
		while (*s) buf[idx++] = *s++;
	}
	
	static void AppendInt(wchar_t* buf, int& idx, int val) {
		if (val < 0) val = 0;
		if (val >= 100) {
			buf[idx++] = L'1'; buf[idx++] = L'0'; buf[idx++] = L'0';
		} else {
			if (val >= 10) buf[idx++] = L'0' + (val / 10);
			buf[idx++] = L'0' + (val % 10);
		}
	}
	
	void RegisterAppBar(int screenW) {
		if (!hwnd || appBarRegistered) return;
		
		APPBARDATA abd = {};
		abd.cbSize = sizeof(abd);
		abd.hWnd   = hwnd;
		abd.uCallbackMessage = WM_USER + 101;
		if (SHAppBarMessage(ABM_NEW, &abd)) {
			abd.uEdge = ABE_TOP;
			abd.rc.left   = 0;
			abd.rc.top    = 0;
			abd.rc.right  = screenW;
			abd.rc.bottom = BAR_H;
			SHAppBarMessage(ABM_QUERYPOS, &abd);
			abd.rc.bottom = abd.rc.top + BAR_H;
			SHAppBarMessage(ABM_SETPOS, &abd);
			MoveWindow(hwnd, abd.rc.left, abd.rc.top,
					   abd.rc.right - abd.rc.left, BAR_H, TRUE);
			appBarRegistered = true;
		}
	}
	
	void UnregisterAppBar() {
		if (!hwnd || !appBarRegistered) return;
		APPBARDATA abd = {};
		abd.cbSize = sizeof(abd);
		abd.hWnd   = hwnd;
		SHAppBarMessage(ABM_REMOVE, &abd);
		appBarRegistered = false;
	}
	
	bool Init(HINSTANCE hInst, int screenW, HWND mainDockHwnd) {
		dockHwnd = mainDockHwnd;
		
		WNDCLASSW wc = {};
		wc.lpfnWndProc   = BarWndProc;
		wc.hInstance     = hInst;
		wc.lpszClassName = L"MiniMacTopBar";
		wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
		RegisterClassW(&wc);
		
		hwnd = CreateWindowExW(
							   WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
							   wc.lpszClassName, L"MiniMacTopBar",
							   WS_POPUP,
							   0, 0, screenW, BAR_H,
							   nullptr, nullptr, hInst, this
							   );
		if (!hwnd) return false;
		
		SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
		
		MARGINS margins = { -1, -1, -1, -1 };
		DwmExtendFrameIntoClientArea(hwnd, &margins);
		DWORD cornerPref = 1; // DWMWCP_DONOTROUND
		DwmSetWindowAttribute(hwnd, 33, &cornerPref, sizeof(cornerPref));
		DWORD darkMode = 1;   // Force dark smoked Acrylic even in Windows Light Mode
		DwmSetWindowAttribute(hwnd, 20, &darkMode, sizeof(darkMode));
		DWORD backdrop = 3;   // DWMSBT_TRANSIENTWINDOW (Acrylic liquid blur)
		DwmSetWindowAttribute(hwnd, 38, &backdrop, sizeof(backdrop));
		
		D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2dFactory);
		RECT rc; GetClientRect(hwnd, &rc);
		D2D1_RENDER_TARGET_PROPERTIES rtProps = D2D1::RenderTargetProperties(
																			 D2D1_RENDER_TARGET_TYPE_DEFAULT,
																			 D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)
																			 );
		d2dFactory->CreateHwndRenderTarget(
										   rtProps,
										   D2D1::HwndRenderTargetProperties(hwnd, D2D1::SizeU(rc.right, rc.bottom)),
										   &rt
										   );
		
		DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)&dwFactory);
		dwFactory->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
									DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12.5f, L"en-us", &fontBold);
		fontBold->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
		
		dwFactory->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_MEDIUM,
									DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12.0f, L"en-us", &fontRight);
		fontRight->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_TRAILING);
		fontRight->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
		
		RegisterAppBar(screenW);
		calendar.Init(hInst);
		
		ShowWindow(hwnd, SW_SHOWNOACTIVATE);
		Update(dockHwnd);
		return true;
	}
	
	void Update(HWND mainDockHwnd) {
		if (!rt) return;
		
		HWND fg = GetForegroundWindow();
		if (fg && fg != hwnd && fg != mainDockHwnd && fg != calendar.hwnd) {
			wchar_t path[MAX_PATH] = {};
			if (GetExePathFromHwnd(fg, path, MAX_PATH) && path[0] != L'\0') {
				wchar_t name[64] = {};
				StripExtension(FileNameOnlyPtr(path), name, 64);
				if (name[0] != L'\0') {
					name[0] = (wchar_t)towupper(name[0]);
					CopyStr(activeApp, 64, name);
				}
			}
		}
		
		// Format clock: HH:MM AM/PM
		SYSTEMTIME st;
		GetLocalTime(&st);
		int hr12 = st.wHour % 12;
		if (hr12 == 0) hr12 = 12;
		
		wchar_t timeBuf[16] = {};
		timeBuf[0] = L'0' + (hr12 / 10);
		timeBuf[1] = L'0' + (hr12 % 10);
		timeBuf[2] = L':';
		timeBuf[3] = L'0' + (st.wMinute / 10);
		timeBuf[4] = L'0' + (st.wMinute % 10);
		timeBuf[5] = L' ';
		timeBuf[6] = (st.wHour >= 12) ? L'P' : L'A';
		timeBuf[7] = L'M';
		timeBuf[8] = L'\0';
		
		// Build right status string: CPU XX%   RAM XX%   BAT% ⚡   HH:MM AM/PM
		int cpu = GetCpuPercent();
		int ram = GetRamPercent();
		wchar_t rightText[128] = {};
		int idx = 0;
		
		AppendStr(rightText, idx, L"CPU ");
		AppendInt(rightText, idx, cpu);
		AppendStr(rightText, idx, L"%   RAM ");
		AppendInt(rightText, idx, ram);
		AppendStr(rightText, idx, L"%   ");
		
		SYSTEM_POWER_STATUS sps = {};
		if (GetSystemPowerStatus(&sps) && sps.BatteryLifePercent <= 100 && sps.BatteryFlag != 128) {
			AppendInt(rightText, idx, (int)sps.BatteryLifePercent);
			rightText[idx++] = L'%';
			if (sps.ACLineStatus == 1) {
				AppendStr(rightText, idx, L" \x26A1");
			}
			AppendStr(rightText, idx, L"   ");
		}
		
		AppendStr(rightText, idx, timeBuf);
		rightText[idx] = L'\0';
		
		rt->BeginDraw();
		// Deeper smoked glass tint so white text stays crisp over bright windows
		rt->Clear(D2D1::ColorF(0.05f, 0.06f, 0.09f, 0.78f));
		
		D2D1_SIZE_F sz = rt->GetSize();
		ID2D1SolidColorBrush* brush = nullptr;
		rt->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.92f), &brush);
		
		// Subtle bottom rim highlight
		brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.16f));
		rt->DrawLine(D2D1::Point2F(0, sz.height - 0.5f), D2D1::Point2F(sz.width, sz.height - 0.5f), brush, 1.0f);
		
		brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.94f));
		rt->DrawText(activeApp, (UINT32)wcslen(activeApp), fontBold,
					 D2D1::RectF(16.0f, 0.0f, 320.0f, sz.height), brush);
		
		rt->DrawText(rightText, (UINT32)wcslen(rightText), fontRight,
					 D2D1::RectF(sz.width - 420.0f, 0.0f, sz.width - 16.0f, sz.height), brush);
		
		brush->Release();
		rt->EndDraw();
	}
	
	void Cleanup() {
		calendar.Cleanup();
		UnregisterAppBar();
		if (fontRight)  { fontRight->Release();  fontRight = nullptr; }
		if (fontBold)   { fontBold->Release();   fontBold = nullptr; }
		if (dwFactory)  { dwFactory->Release();  dwFactory = nullptr; }
		if (rt)         { rt->Release();         rt = nullptr; }
		if (d2dFactory) { d2dFactory->Release(); d2dFactory = nullptr; }
		if (hwnd)       { DestroyWindow(hwnd);   hwnd = nullptr; }
	}
	
	static LRESULT CALLBACK BarWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
		auto* self = reinterpret_cast<TopBar*>(GetWindowLongPtrW(h, GWLP_USERDATA));
		switch (msg) {
		case WM_MOUSEACTIVATE:
			return MA_NOACTIVATE;
			
			case WM_LBUTTONDOWN: {
				RECT rc; GetClientRect(h, &rc);
				int x = GET_X_LPARAM(lp);
				if (self) {
					if (x >= rc.right - 90) {
						self->calendar.Toggle(rc.right, BAR_H);
					} else if (x >= rc.right - 320) {
						self->calendar.Hide();
						INPUT in[4] = {};
						in[0].type = INPUT_KEYBOARD; in[0].ki.wVk = VK_LWIN;
						in[1].type = INPUT_KEYBOARD; in[1].ki.wVk = 'A';
						in[2].type = INPUT_KEYBOARD; in[2].ki.wVk = 'A';     in[2].ki.dwFlags = KEYEVENTF_KEYUP;
						in[3].type = INPUT_KEYBOARD; in[3].ki.wVk = VK_LWIN; in[3].ki.dwFlags = KEYEVENTF_KEYUP;
						SendInput(4, in, sizeof(INPUT));
					}
				}
				return 0;
			}
			
			case WM_RBUTTONUP: {
				POINT pt; GetCursorPos(&pt);
				HMENU hMenu = CreatePopupMenu();
				AppendMenuW(hMenu, MF_STRING, ID_MENU_TASKMGR, L"Task Manager");
				AppendMenuW(hMenu, MF_SEPARATOR, 0, nullptr);
				AppendMenuW(hMenu, MF_STRING, ID_MENU_QUIT,    L"Quit & Restore Taskbar");
				SetForegroundWindow(h);
				TrackPopupMenu(hMenu, TPM_TOPALIGN | TPM_LEFTALIGN | TPM_RIGHTBUTTON, pt.x, pt.y, 0, h, nullptr);
				DestroyMenu(hMenu);
				return 0;
			}
			
		case WM_COMMAND:
			if (LOWORD(wp) == ID_MENU_TASKMGR) {
				ShellExecuteW(nullptr, L"open", L"taskmgr.exe", nullptr, nullptr, SW_SHOWNORMAL);
			} else if (LOWORD(wp) == ID_MENU_QUIT && self && self->dockHwnd) {
				DestroyWindow(self->dockHwnd);
			}
			return 0;
		}
		return DefWindowProcW(h, msg, wp, lp);
	}
};
