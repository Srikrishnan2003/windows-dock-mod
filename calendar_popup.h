#pragma once
#include <windows.h>
#include <windowsx.h>
#include <d2d1.h>
#include <dwrite.h>
#include <dwmapi.h>
#include <cwchar>

class CalendarPopup {
public:
	static constexpr int PANEL_W = 280;
	static constexpr int PANEL_H = 264;
	
	HWND hwnd = nullptr;
	ID2D1Factory*          d2dFactory = nullptr;
	ID2D1HwndRenderTarget* rt         = nullptr;
	IDWriteFactory*        dwFactory  = nullptr;
	IDWriteTextFormat*     fontHeader = nullptr;
	IDWriteTextFormat*     fontDay    = nullptr;
	
	bool isVisible = false;
	int  viewYear  = 2026;
	int  viewMonth = 1; // 1..12
	int  todayY = 0, todayM = 0, todayD = 0;
	
	static bool IsLeap(int y) {
		return (y % 4 == 0 && y % 100 != 0) || (y % 400 == 0);
	}
	
	static int DaysInMonth(int y, int m) {
		static const int d[12] = { 31,28,31,30,31,30,31,31,30,31,30,31 };
		if (m == 2 && IsLeap(y)) return 29;
		return d[m - 1];
	}
	
	// Zeller-style day of week: 0=Sun, 1=Mon, ..., 6=Sat
	static int FirstDayOfMonth(int y, int m) {
		if (m < 3) { m += 12; y -= 1; }
		int q = 1;
		int k = y % 100;
		int j = y / 100;
		int h = (q + (13 * (m + 1)) / 5 + k + k / 4 + j / 4 + 5 * j) % 7;
		return (h + 6) % 7;
	}
	
	static void DrawGlassCard(ID2D1HwndRenderTarget* rt, const D2D1_RECT_F& r, float radius) {
		ID2D1SolidColorBrush* br = nullptr;
		// Deeper smoked glass tint for crisp readability over white windows
		rt->CreateSolidColorBrush(D2D1::ColorF(0.05f, 0.06f, 0.09f, 0.76f), &br);
		D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(r, radius, radius);
		rt->FillRoundedRectangle(rr, br);
		
		// Softer specular diagonal sheen
		ID2D1GradientStopCollection* stops = nullptr;
		D2D1_GRADIENT_STOP gs[2] = {
			{ 0.0f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.09f) },
			{ 1.0f, D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.00f) }
		};
		if (SUCCEEDED(rt->CreateGradientStopCollection(gs, 2, &stops))) {
			ID2D1LinearGradientBrush* lg = nullptr;
			if (SUCCEEDED(rt->CreateLinearGradientBrush(
														D2D1::LinearGradientBrushProperties(D2D1::Point2F(r.left, r.top), D2D1::Point2F(r.right, r.bottom)),
														stops, &lg))) {
				rt->FillRoundedRectangle(rr, lg);
				lg->Release();
			}
			stops->Release();
		}
		
		// Clean outer border + subtle top rim
		br->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.14f));
		rt->DrawRoundedRectangle(rr, br, 1.0f);
		br->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.26f));
		rt->DrawLine(D2D1::Point2F(r.left + radius, r.top + 0.8f),
					 D2D1::Point2F(r.right - radius, r.top + 0.8f), br, 1.0f);
		br->Release();
	}
	
	bool Init(HINSTANCE hInst) {
		WNDCLASSW wc = {};
		wc.lpfnWndProc   = CalWndProc;
		wc.hInstance     = hInst;
		wc.lpszClassName = L"MiniMacCalendar";
		wc.hCursor       = LoadCursorW(nullptr, IDC_ARROW);
		RegisterClassW(&wc);
		
		hwnd = CreateWindowExW(
							   WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
							   wc.lpszClassName, L"Calendar",
							   WS_POPUP, 0, 0, PANEL_W, PANEL_H,
							   nullptr, nullptr, hInst, this
							   );
		if (!hwnd) return false;
		SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
		
		MARGINS m = { -1, -1, -1, -1 };
		DwmExtendFrameIntoClientArea(hwnd, &m);
		DWORD cornerPref = 2; // DWMWCP_ROUND
		DwmSetWindowAttribute(hwnd, 33, &cornerPref, sizeof(cornerPref));
		DWORD darkMode = 1;   // Force dark smoked Acrylic even in Windows Light Mode
		DwmSetWindowAttribute(hwnd, 20, &darkMode, sizeof(darkMode));
		DWORD backdrop = 3;   // DWMSBT_TRANSIENTWINDOW (Acrylic liquid blur)
		DwmSetWindowAttribute(hwnd, 38, &backdrop, sizeof(backdrop));
		
		D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2dFactory);
		D2D1_RENDER_TARGET_PROPERTIES rtProps = D2D1::RenderTargetProperties(
																			 D2D1_RENDER_TARGET_TYPE_DEFAULT,
																			 D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED)
																			 );
		d2dFactory->CreateHwndRenderTarget(
										   rtProps, D2D1::HwndRenderTargetProperties(hwnd, D2D1::SizeU(PANEL_W, PANEL_H)), &rt
										   );
		
		DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)&dwFactory);
		dwFactory->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
									DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 13.0f, L"en-us", &fontHeader);
		fontHeader->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
		fontHeader->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
		
		dwFactory->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_MEDIUM,
									DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 11.5f, L"en-us", &fontDay);
		fontDay->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
		fontDay->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
		
		return true;
	}
	
	void Toggle(int screenW, int topBarH) {
		if (isVisible) { Hide(); return; }
		SYSTEMTIME st; GetLocalTime(&st);
		todayY = viewYear  = st.wYear;
		todayM = viewMonth = st.wMonth;
		todayD = st.wDay;
		
		int x = screenW - PANEL_W - 12;
		int y = topBarH + 6;
		SetWindowPos(hwnd, HWND_TOPMOST, x, y, PANEL_W, PANEL_H, SWP_SHOWWINDOW);
		SetForegroundWindow(hwnd);
		isVisible = true;
		Render();
	}
	
	void Hide() {
		if (!hwnd) return;
		ShowWindow(hwnd, SW_HIDE);
		isVisible = false;
	}
	
	void Render() {
		if (!rt || !isVisible) return;
		rt->BeginDraw();
		rt->Clear(D2D1::ColorF(0, 0, 0, 0));
		
		DrawGlassCard(rt, D2D1::RectF(1.0f, 1.0f, PANEL_W - 1.0f, PANEL_H - 1.0f), 16.0f);
		
		ID2D1SolidColorBrush* br = nullptr;
		rt->CreateSolidColorBrush(D2D1::ColorF(1, 1, 1, 0.95f), &br);
		
		static const wchar_t* months[12] = {
			L"January", L"February", L"March", L"April", L"May", L"June",
			L"July", L"August", L"September", L"October", L"November", L"December"
		};
		wchar_t title[32] = {};
		int ti = 0;
		const wchar_t* mName = months[viewMonth - 1];
		while (*mName) title[ti++] = *mName++;
		title[ti++] = L' ';
		title[ti++] = L'0' + (viewYear / 1000);
		title[ti++] = L'0' + ((viewYear / 100) % 10);
		title[ti++] = L'0' + ((viewYear / 10) % 10);
		title[ti++] = L'0' + (viewYear % 10);
		title[ti]   = L'\0';
		
		// Prev / Next month buttons
		D2D1_RECT_F prevR = D2D1::RectF(14.0f, 14.0f, 42.0f, 38.0f);
		D2D1_RECT_F nextR = D2D1::RectF(PANEL_W - 42.0f, 14.0f, PANEL_W - 14.0f, 38.0f);
		br->SetColor(D2D1::ColorF(1, 1, 1, 0.12f));
		rt->FillRoundedRectangle(D2D1::RoundedRect(prevR, 7.0f, 7.0f), br);
		rt->FillRoundedRectangle(D2D1::RoundedRect(nextR, 7.0f, 7.0f), br);
		br->SetColor(D2D1::ColorF(1, 1, 1, 0.95f));
		rt->DrawText(L"\x2039", 1, fontHeader, prevR, br);
		rt->DrawText(L"\x203A", 1, fontHeader, nextR, br);
		rt->DrawText(title, (UINT32)wcslen(title), fontHeader, D2D1::RectF(44.0f, 12.0f, PANEL_W - 44.0f, 40.0f), br);
		
		// Weekday headers
		const wchar_t* wdays[7] = { L"Su", L"Mo", L"Tu", L"We", L"Th", L"Fr", L"Sa" };
		float cellW = (PANEL_W - 24.0f) / 7.0f;
		br->SetColor(D2D1::ColorF(1, 1, 1, 0.55f));
		for (int c = 0; c < 7; ++c) {
			D2D1_RECT_F cr = D2D1::RectF(12.0f + c * cellW, 48.0f, 12.0f + (c + 1) * cellW, 70.0f);
			rt->DrawText(wdays[c], 2, fontDay, cr, br);
		}
		
		// Days grid
		int first = FirstDayOfMonth(viewYear, viewMonth);
		int days  = DaysInMonth(viewYear, viewMonth);
		for (int d = 1; d <= days; ++d) {
			int slot = first + (d - 1);
			int row = slot / 7;
			int col = slot % 7;
			float cx = 12.0f + col * cellW;
			float cy = 74.0f + row * 29.0f;
			D2D1_RECT_F dr = D2D1::RectF(cx + 3.0f, cy + 1.0f, cx + cellW - 3.0f, cy + 27.0f);
			
			bool isToday = (viewYear == todayY && viewMonth == todayM && d == todayD);
			if (isToday) {
				br->SetColor(D2D1::ColorF(0.14f, 0.58f, 1.0f, 0.90f));
				rt->FillRoundedRectangle(D2D1::RoundedRect(dr, 8.0f, 8.0f), br);
			}
			wchar_t dbuf[4] = {};
			int di = 0;
			if (d >= 10) dbuf[di++] = L'0' + (d / 10);
			dbuf[di++] = L'0' + (d % 10);
			dbuf[di] = L'\0';
			br->SetColor(D2D1::ColorF(1, 1, 1, isToday ? 1.0f : 0.88f));
			rt->DrawText(dbuf, (UINT32)di, fontDay, dr, br);
		}
		
		br->Release();
		rt->EndDraw();
	}
	
	void Cleanup() {
		if (fontDay)    { fontDay->Release();    fontDay = nullptr; }
		if (fontHeader) { fontHeader->Release(); fontHeader = nullptr; }
		if (dwFactory)  { dwFactory->Release();  dwFactory = nullptr; }
		if (rt)         { rt->Release();         rt = nullptr; }
		if (d2dFactory) { d2dFactory->Release(); d2dFactory = nullptr; }
		if (hwnd)       { DestroyWindow(hwnd);   hwnd = nullptr; }
	}
	
	static LRESULT CALLBACK CalWndProc(HWND h, UINT msg, WPARAM wp, LPARAM lp) {
		auto* self = reinterpret_cast<CalendarPopup*>(GetWindowLongPtrW(h, GWLP_USERDATA));
		if (!self) return DefWindowProcW(h, msg, wp, lp);
		switch (msg) {
		case WM_ACTIVATE:
			if (LOWORD(wp) == WA_INACTIVE) self->Hide();
			return 0;
			case WM_LBUTTONDOWN: {
				int x = GET_X_LPARAM(lp), y = GET_Y_LPARAM(lp);
				if (y >= 14 && y <= 38) {
					if (x >= 14 && x <= 42) {
						if (--self->viewMonth < 1) { self->viewMonth = 12; --self->viewYear; }
						self->Render();
					} else if (x >= PANEL_W - 42 && x <= PANEL_W - 14) {
						if (++self->viewMonth > 12) { self->viewMonth = 1; ++self->viewYear; }
						self->Render();
					}
				}
				return 0;
			}
		}
		return DefWindowProcW(h, msg, wp, lp);
	}
};
