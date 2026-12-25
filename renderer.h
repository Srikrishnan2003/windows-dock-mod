#pragma once
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <shellapi.h>
#include <commoncontrols.h>
#include <commctrl.h>
#include <wincodec.h>
#include <cwchar>
#include <cmath>
#include "dock_config.h"

class DockRenderer {
public:
	ID2D1Factory*          d2dFactory = nullptr;
	ID2D1HwndRenderTarget* rt         = nullptr;
	IDWriteFactory*        dwFactory  = nullptr;
	IDWriteTextFormat*     font       = nullptr;
	IDWriteTextFormat*     labelFont  = nullptr;
	IWICImagingFactory*    wicFactory = nullptr;
	D2D1_RECT_F            lastPillRect = { 0, 0, 0, 0 };
	
	bool Init(HWND hwnd) {
		CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
		CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&wicFactory));
		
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
									DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 20.0f, L"en-us", &font);
		font->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
		font->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
		
		dwFactory->CreateTextFormat(L"Segoe UI", nullptr, DWRITE_FONT_WEIGHT_MEDIUM,
									DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12.0f, L"en-us", &labelFont);
		labelFont->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
		labelFont->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
		
		return rt != nullptr;
	}
	
	ID2D1Bitmap* LoadIconBitmap(const wchar_t* path) {
		if (!wicFactory || !rt || !path || path[0] == L'\0') return nullptr;
		
		SHFILEINFOW sfi = {};
		if (!SHGetFileInfoW(path, 0, &sfi, sizeof(sfi), SHGFI_SYSICONINDEX)) {
			return nullptr;
		}
		
		HICON hIcon = nullptr;
		IImageList* imgList = nullptr;
		
		if (SUCCEEDED(SHGetImageList(SHIL_JUMBO, IID_PPV_ARGS(&imgList)))) {
			imgList->GetIcon(sfi.iIcon, ILD_TRANSPARENT, &hIcon);
			imgList->Release();
		}
		if (!hIcon && SUCCEEDED(SHGetImageList(SHIL_EXTRALARGE, IID_PPV_ARGS(&imgList)))) {
			imgList->GetIcon(sfi.iIcon, ILD_TRANSPARENT, &hIcon);
			imgList->Release();
		}
		if (!hIcon) return nullptr;
		
		ID2D1Bitmap* d2dBitmap = nullptr;
		IWICBitmap* wicBitmap = nullptr;
		IWICFormatConverter* converter = nullptr;
		
		if (SUCCEEDED(wicFactory->CreateBitmapFromHICON(hIcon, &wicBitmap))) {
			if (SUCCEEDED(wicFactory->CreateFormatConverter(&converter))) {
				if (SUCCEEDED(converter->Initialize(
													wicBitmap, GUID_WICPixelFormat32bppPBGRA,
													WICBitmapDitherTypeNone, nullptr, 0.0, WICBitmapPaletteTypeCustom))) {
					rt->CreateBitmapFromWicBitmap(converter, nullptr, &d2dBitmap);
				}
				converter->Release();
			}
			wicBitmap->Release();
		}
		
		DestroyIcon(hIcon);
		return d2dBitmap;
	}
	
	void LoadAllIcons(DockItem* items, int itemCount) {
		for (int i = 0; i < itemCount; ++i) {
			DockItem& item = items[i];
			if (item.isStartBtn || item.isTrashBtn || item.isTrayBtn) continue;
			if (item.icon) { item.icon->Release(); item.icon = nullptr; }
			const wchar_t* path = (item.iconPath[0] == L'\0') ? item.target : item.iconPath;
			item.icon = LoadIconBitmap(path);
		}
	}
	
	void UpdateLayout(DockItem* items, int itemCount, int pinnedCount, float mouseX, bool hovering) {
		if (!rt || itemCount <= 0) return;
		D2D1_SIZE_F size = rt->GetSize();
		const bool hasSep = (pinnedCount > 0 && itemCount > pinnedCount);
		const float sepSpace = hasSep ? 16.0f : 0.0f;
		
		float totalWidth = 0.0f;
		for (int i = 0; i < itemCount; ++i) {
			DockItem& item = items[i];
			float targetScale = 1.0f;
			if (hovering) {
				float dist = std::fabs(mouseX - item.centerX);
				float influence = std::exp(-(dist * dist) / (2.0f * MAG_SIGMA * MAG_SIGMA));
				targetScale = 1.0f + (MAX_SCALE - 1.0f) * influence;
			}
			item.currentScale += (targetScale - item.currentScale) * 0.28f;
			item.hitSize = BASE_ICON * item.currentScale;
			
			if (item.bounceTime > 0.0f) {
				item.bounceTime -= 0.016f;
				if (item.bounceTime < 0.0f) item.bounceTime = 0.0f;
			}
			
			totalWidth += item.hitSize + ICON_GAP;
		}
		totalWidth = totalWidth - ICON_GAP + sepSpace;
		
		float startX = (size.width - totalWidth) * 0.5f;
		for (int i = 0; i < itemCount; ++i) {
			if (hasSep && i == pinnedCount) startX += sepSpace;
			items[i].centerX = startX + items[i].hitSize * 0.5f;
			startX += items[i].hitSize + ICON_GAP;
		}
	}
	
	void Render(const DockItem* items, int itemCount, int pinnedCount, float mouseX, bool hovering) {
		if (!rt) return;
		rt->BeginDraw();
		rt->Clear(D2D1::ColorF(0, 0, 0, 0));
		
		D2D1_SIZE_F size = rt->GetSize();
		float dockBottom = size.height - 10.0f;
		float dockTop = dockBottom - DOCK_H;
		
		const bool hasSep = (pinnedCount > 0 && itemCount > pinnedCount);
		const float sepSpace = hasSep ? 16.0f : 0.0f;
		
		float contentW = 0.0f;
		for (int i = 0; i < itemCount; ++i) contentW += items[i].hitSize + ICON_GAP;
		if (itemCount > 0) contentW -= ICON_GAP;
		contentW += sepSpace;
		
		float pillW = contentW + DOCK_PAD_X * 2.0f;
		float pillLeft = (size.width - pillW) * 0.5f;
		lastPillRect = D2D1::RectF(pillLeft, dockTop, pillLeft + pillW, dockBottom);
		
		ID2D1SolidColorBrush* brush = nullptr;
		rt->CreateSolidColorBrush(D2D1::ColorF(0.08f, 0.08f, 0.10f, 0.72f), &brush);
		
		D2D1_ROUNDED_RECT pill = D2D1::RoundedRect(lastPillRect, 22.0f, 22.0f);
		rt->FillRoundedRectangle(pill, brush);
		
		brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.25f));
		rt->DrawRoundedRectangle(pill, brush, 1.0f);
		
		int hoveredIdx = -1;
		float bestDist = 1e9f;
		
		for (int i = 0; i < itemCount; ++i) {
			const DockItem& item = items[i];
			float s = item.hitSize;
			float x = item.centerX - s * 0.5f;
			float y = dockBottom - 16.0f - s;
			
			// Vertical divider between pinned apps and running dynamic apps
			if (hasSep && i == pinnedCount) {
				float sepX = x - (ICON_GAP * 0.5f) - (sepSpace * 0.5f);
				brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.28f));
				rt->DrawLine(D2D1::Point2F(sepX, dockTop + 14.0f),
							 D2D1::Point2F(sepX, dockBottom - 14.0f), brush, 1.0f);
			}
			
			if (item.bounceTime > 0.0f) {
				float progress = item.bounceTime / 0.65f; // 1.0 -> 0.0
				float bounce = std::fabs(std::sin(progress * 3.14159265f * 2.0f)) * progress;
				y -= bounce * 18.0f;
			}
			
			if (hovering) {
				float d = std::fabs(mouseX - item.centerX);
				if (d < s * 0.6f && d < bestDist) {
					bestDist = d;
					hoveredIdx = i;
				}
			}
			
			if (item.isStartBtn) {
				float pad = s * 0.14f;
				float gap = s * 0.06f;
				float tile = (s - pad * 2.0f - gap) * 0.5f;
				float r = s * 0.06f;
				float lx = x + pad;
				float ty = y + pad;
				
				brush->SetColor(D2D1::ColorF(0.08f, 0.60f, 0.98f, 1.0f));
				rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(lx, ty, lx + tile, ty + tile), r, r), brush);
				rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(lx + tile + gap, ty, lx + tile * 2 + gap, ty + tile), r, r), brush);
				rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(lx, ty + tile + gap, lx + tile, ty + tile * 2 + gap), r, r), brush);
				rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(lx + tile + gap, ty + tile + gap, lx + tile * 2 + gap, ty + tile * 2 + gap), r, r), brush);
			} else if (item.isTrayBtn) {
				// Subtle rounded tile background with up-chevron (^) for system tray / background apps
				brush->SetColor(D2D1::ColorF(0.18f, 0.18f, 0.22f, 0.85f));
				rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x + s * 0.08f, y + s * 0.08f, x + s * 0.92f, y + s * 0.92f), s * 0.22f, s * 0.22f), brush);
				
				float cx = x + s * 0.5f;
				float cy = y + s * 0.52f;
				float arm = s * 0.18f;
				brush->SetColor(D2D1::ColorF(0.88f, 0.90f, 0.95f, 0.95f));
				rt->DrawLine(D2D1::Point2F(cx - arm, cy + arm * 0.45f), D2D1::Point2F(cx, cy - arm * 0.55f), brush, s * 0.065f);
				rt->DrawLine(D2D1::Point2F(cx, cy - arm * 0.55f), D2D1::Point2F(cx + arm, cy + arm * 0.45f), brush, s * 0.065f);
			} else if (item.isTrashBtn) {
				float cx = x + s * 0.5f;
				float cy = y + s * 0.5f;
				float bw = s * 0.44f;
				float bh = s * 0.48f;
				float left = cx - bw * 0.5f;
				float top  = cy - bh * 0.35f;
				
				// Subtle rounded tile background
				brush->SetColor(D2D1::ColorF(0.18f, 0.18f, 0.22f, 0.85f));
				rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x + s * 0.08f, y + s * 0.08f, x + s * 0.92f, y + s * 0.92f), s * 0.22f, s * 0.22f), brush);
				
				// Lid & handle
				brush->SetColor(item.trashFull ? D2D1::ColorF(0.95f, 0.45f, 0.45f, 0.95f) : D2D1::ColorF(0.85f, 0.85f, 0.90f, 0.90f));
				rt->FillRectangle(D2D1::RectF(left - s * 0.04f, top - s * 0.08f, left + bw + s * 0.04f, top - s * 0.03f), brush);
				rt->FillRectangle(D2D1::RectF(cx - bw * 0.22f, top - s * 0.14f, cx + bw * 0.22f, top - s * 0.08f), brush);
				
				// Bin body (tinted fill if full, outlined if empty)
				D2D1_ROUNDED_RECT body = D2D1::RoundedRect(D2D1::RectF(left, top, left + bw, top + bh), s * 0.04f, s * 0.04f);
				if (item.trashFull) {
					brush->SetColor(D2D1::ColorF(0.95f, 0.45f, 0.45f, 0.35f));
					rt->FillRoundedRectangle(body, brush);
				}
				brush->SetColor(D2D1::ColorF(0.90f, 0.90f, 0.95f, 0.90f));
				rt->DrawRoundedRectangle(body, brush, 1.5f);
				
				// Vertical slat lines
				float sl1 = left + bw * 0.33f;
				float sl2 = left + bw * 0.67f;
				rt->DrawLine(D2D1::Point2F(sl1, top + bh * 0.22f), D2D1::Point2F(sl1, top + bh * 0.82f), brush, 1.2f);
				rt->DrawLine(D2D1::Point2F(sl2, top + bh * 0.22f), D2D1::Point2F(sl2, top + bh * 0.82f), brush, 1.2f);
			} else if (item.icon) {
				rt->DrawBitmap(item.icon, D2D1::RectF(x, y, x + s, y + s), 1.0f, D2D1_BITMAP_INTERPOLATION_MODE_LINEAR);
			} else {
				brush->SetColor(item.color);
				rt->FillRoundedRectangle(D2D1::RoundedRect(D2D1::RectF(x, y, x + s, y + s), s * 0.24f, s * 0.24f), brush);
				brush->SetColor(D2D1::ColorF(1, 1, 1, 0.95f));
				rt->DrawText(item.label, 1, font, D2D1::RectF(x, y, x + s, y + s), brush);
			}
			
			if (item.isRunning) {
				brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.88f));
				rt->FillEllipse(D2D1::Ellipse(D2D1::Point2F(item.centerX, dockBottom - 7.5f), 2.5f, 2.5f), brush);
			}
		}
		
		if (hoveredIdx >= 0) {
			const DockItem& item = items[hoveredIdx];
			float s = item.hitSize;
			float tipW = 104.0f, tipH = 24.0f;
			float tipLeft = item.centerX - tipW * 0.5f;
			float tipBottom = (dockBottom - 16.0f - s) - 8.0f;
			float tipTop = tipBottom - tipH;
			
			D2D1_ROUNDED_RECT tipRect = D2D1::RoundedRect(
														  D2D1::RectF(tipLeft, tipTop, tipLeft + tipW, tipBottom), 8.0f, 8.0f
														  );
			brush->SetColor(D2D1::ColorF(0.10f, 0.10f, 0.12f, 0.85f));
			rt->FillRoundedRectangle(tipRect, brush);
			brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.22f));
			rt->DrawRoundedRectangle(tipRect, brush, 0.8f);
			brush->SetColor(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.95f));
			rt->DrawText(item.label, (UINT32)wcslen(item.label), labelFont,
						 D2D1::RectF(tipLeft, tipTop, tipLeft + tipW, tipBottom), brush);
		}
		
		brush->Release();
		rt->EndDraw();
	}
	
	void Cleanup(DockItem* items, int itemCount) {
		for (int i = 0; i < itemCount; ++i) {
			if (items[i].icon) { items[i].icon->Release(); items[i].icon = nullptr; }
		}
		if (labelFont)  { labelFont->Release();  labelFont = nullptr; }
		if (font)       { font->Release();       font = nullptr; }
		if (dwFactory)  { dwFactory->Release();  dwFactory = nullptr; }
		if (rt)         { rt->Release();         rt = nullptr; }
		if (d2dFactory) { d2dFactory->Release(); d2dFactory = nullptr; }
		if (wicFactory) { wicFactory->Release(); wicFactory = nullptr; }
		CoUninitialize();
	}
};
