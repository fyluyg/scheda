//********************************************************************
/// Copyright (C) 2026   scheda authors
/// SPDX-License-Identifier: MIT
/// \file        gdi_print.cpp
/// \brief       Native Windows print channel (see gdi_print.hpp).
///
///              Pipeline: PrintDlg (printer DC) -> per page:
///              sc_report_export_png_string (engine rasterises at a DPI
///              matched to the printer, capped for memory) -> WIC decodes
///              the PNG in memory to 32bpp BGRA -> StretchDIBits blits it
///              into the printable area of the page -> EndPage. The job
///              carries every engine page; nothing browser-side is
///              involved, so no URL/date header or footer appears.
///
///              Windows-only translation unit: POSIX builds print through
///              sc_report_print (CUPS) in handle_print instead.
///
/// \version     v0.1.0
/// \author      fylu
/// \date        2026-12-18
///
///-------------------------------------------------------------------
/// Change History:
/// \<Date> |       \<Version>      |       \<Author>       |       \<Description>
///-------------------------------------------------------------------
/// 2026-12-18 | 0.1.0 | fylu | Initial version
//********************************************************************
#include "designer/gdi_print.hpp"

#ifdef _WIN32

// NOMINMAX keeps the min/max macros out of windows.h so they cannot
// corrupt the std::min/std::max call sites below (C2589 otherwise).
#ifndef NOMINMAX
#define NOMINMAX
#endif

#include <windows.h>
#include <commdlg.h>  // PrintDlgW / PRINTDLGW
#include <objbase.h>  // CoInitializeEx / CreateStreamOnHGlobal
#include <wincodec.h> // WIC PNG decode

#include <algorithm>
#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

namespace scheda_designer {

namespace {

/// Render page `page` (0-based) to 32bpp BGRA pixels via the engine's
/// PNG exporter and WIC. `pixels` is top-down, `width * height * 4`
/// bytes. Returns false on failure (`error` set).
bool page_to_bgra(sc_report_t report, int page, int dpi,
                  std::vector<unsigned char> &pixels, int &width,
                  int &height, std::string &error)
{
    const char *buf = nullptr;
    std::size_t len = 0;
    if (sc_report_export_png_string(report, page, dpi, &buf, &len) != SC_OK)
    {
        error = sc_report_last_error(report);
        return false;
    }

    // Wrap the PNG bytes in a COM stream; WIC decodes from it directly
    // (no temp file). The stream owns the HGLOBAL (fDeleteOnRelease).
    HGLOBAL hmem = GlobalAlloc(GMEM_MOVEABLE, len);
    if (hmem == nullptr)
    {
        error = "out of memory";
        return false;
    }
    void *dst = GlobalLock(hmem);
    std::memcpy(dst, buf, len);
    GlobalUnlock(hmem);

    IStream *stream = nullptr;
    HRESULT hr = CreateStreamOnHGlobal(hmem, TRUE, &stream);
    if (FAILED(hr))
    {
        GlobalFree(hmem);
        error = "cannot create image stream";
        return false;
    }

    IWICImagingFactory *factory = nullptr;
    IWICBitmapDecoder *decoder = nullptr;
    IWICBitmapFrameDecode *frame = nullptr;
    IWICBitmapSource *src = nullptr;
    bool ok = false;
    do
    {
        hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr,
                              CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(&factory));
        if (FAILED(hr))
        {
            error = "WIC imaging factory unavailable";
            break;
        }
        hr = factory->CreateDecoderFromStream(
            stream, nullptr, WICDecodeMetadataCacheOnDemand, &decoder);
        if (FAILED(hr))
        {
            error = "PNG decode failed (page " + std::to_string(page + 1) +
                    ")";
            break;
        }
        hr = decoder->GetFrame(0, &frame);
        if (FAILED(hr))
        {
            error = "PNG frame decode failed (page " +
                    std::to_string(page + 1) + ")";
            break;
        }
        // Force 32bpp BGRA with a predictable stride (width*4, top-down):
        // exactly what StretchDIBits wants via a negative biHeight.
        hr = WICConvertBitmapSource(GUID_WICPixelFormat32bppBGRA, frame,
                                    &src);
        if (FAILED(hr))
        {
            error = "PNG conversion failed (page " +
                    std::to_string(page + 1) + ")";
            break;
        }
        UINT w = 0;
        UINT h = 0;
        src->GetSize(&w, &h);
        if (w == 0 || h == 0)
        {
            error = "empty page bitmap";
            break;
        }
        pixels.resize(static_cast<std::size_t>(w) * h * 4);
        hr = src->CopyPixels(nullptr, w * 4,
                             static_cast<UINT>(pixels.size()),
                             pixels.data());
        if (FAILED(hr))
        {
            error = "PNG pixel copy failed (page " +
                    std::to_string(page + 1) + ")";
            break;
        }
        width = static_cast<int>(w);
        height = static_cast<int>(h);
        ok = true;
    } while (false);

    if (src != nullptr)
        src->Release();
    if (frame != nullptr)
        frame->Release();
    if (decoder != nullptr)
        decoder->Release();
    if (factory != nullptr)
        factory->Release();
    stream->Release(); // frees the HGLOBAL
    return ok;
}

} // namespace

int print_report_gdi(sc_report_t report, std::string &error)
{
    // WIC (CoCreateInstance) needs a COM apartment on this thread; the
    // designer's serve loop runs on the process main thread, which has
    // no other COM use. Uninitialize only when this call initialised it.
    const HRESULT coin = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(coin) && coin != RPC_E_CHANGED_MODE)
    {
        error = "COM initialisation failed";
        return -1;
    }
    const bool must_uninit = coin == S_OK;

    const int pages = sc_report_page_count(report);
    if (pages <= 0)
    {
        if (must_uninit)
            CoUninitialize();
        error = "report has no pages";
        return -1;
    }

    // Page size drives the printed area (fall back to A4 when the
    // engine reports nothing usable).
    double page_w_pt = 595.0;
    double page_h_pt = 842.0;
    {
        sc_page_t p0 = sc_report_page(report, 0);
        double w = 0.0;
        double h = 0.0;
        if (p0 != nullptr && sc_page_size(p0, &w, &h) == SC_OK &&
            w > 0.0 && h > 0.0)
        {
            page_w_pt = w;
            page_h_pt = h;
        }
    }

    PRINTDLGW pd{};
    pd.lStructSize = sizeof(pd);
    pd.Flags = PD_RETURNDC | PD_ALLPAGES | PD_NOSELECTION |
               PD_NOPAGENUMS | PD_HIDEPRINTTOFILE |
               PD_USEDEVMODECOPIESANDCOLLATE;
    pd.nMinPage = 1;
    pd.nMaxPage = static_cast<WORD>(pages > 0xFFFF ? 0xFFFF : pages);
    if (!PrintDlgW(&pd))
    {
        const DWORD dlg_err = CommDlgExtendedError();
        if (must_uninit)
            CoUninitialize();
        if (dlg_err == 0)
            return 1; // user cancelled
        error = "print dialog failed (code " + std::to_string(dlg_err) +
                ")";
        return -1;
    }
    HDC dc = pd.hDC;
    if (dc == nullptr)
    {
        if (must_uninit)
            CoUninitialize();
        error = "no printer DC";
        return -1;
    }

    int result = -1;
    // Rasterise at the printer's own resolution, capped at 300 dpi so a
    // 1200 dpi laser does not demand ~500 MB per page. Text stays crisp
    // on typical 300 dpi printers.
    int dpi = GetDeviceCaps(dc, LOGPIXELSX);
    const int dpi_y = GetDeviceCaps(dc, LOGPIXELSY);
    if (dpi_y > 0 && dpi_y < dpi)
        dpi = dpi_y;
    if (dpi <= 0)
        dpi = 300;
    dpi = std::min(dpi, 300);

    // Fit the engine page (in points) into the printer's printable area,
    // preserving aspect ratio and centring the result.
    const int dev_x = GetDeviceCaps(dc, LOGPIXELSX);
    const int dev_y = GetDeviceCaps(dc, LOGPIXELSY);
    const int want_w = MulDiv(static_cast<int>(page_w_pt + 0.5), dev_x, 72);
    const int want_h = MulDiv(static_cast<int>(page_h_pt + 0.5), dev_y, 72);
    const int off_x = GetDeviceCaps(dc, PHYSICALOFFSETX);
    const int off_y = GetDeviceCaps(dc, PHYSICALOFFSETY);
    int marg_w = GetDeviceCaps(dc, PHYSICALWIDTH) - 2 * off_x;
    int marg_h = GetDeviceCaps(dc, PHYSICALHEIGHT) - 2 * off_y;
    if (marg_w <= 0)
        marg_w = GetDeviceCaps(dc, PHYSICALWIDTH);
    if (marg_h <= 0)
        marg_h = GetDeviceCaps(dc, PHYSICALHEIGHT);
    const double scale =
        std::min(static_cast<double>(marg_w) / want_w,
                 static_cast<double>(marg_h) / want_h);
    const int blit_w = static_cast<int>(want_w * scale);
    const int blit_h = static_cast<int>(want_h * scale);
    const int blit_x = off_x + (marg_w - blit_w) / 2;
    const int blit_y = off_y + (marg_h - blit_h) / 2;

    DOCINFOW di{};
    di.cbSize = sizeof(di);
    di.lpszDocName = L"scheda report";
    if (StartDocW(dc, &di) <= 0)
    {
        error = "StartDoc failed";
        goto done;
    }

    for (int i = 0; i < pages; ++i)
    {
        std::vector<unsigned char> pixels;
        int w = 0;
        int h = 0;
        if (!page_to_bgra(report, i, dpi, pixels, w, h, error))
        {
            AbortDoc(dc);
            goto done;
        }

        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = w;
        bmi.bmiHeader.biHeight = -h; // top-down (WIC order)
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;

        if (StartPage(dc) <= 0)
        {
            AbortDoc(dc);
            error = "StartPage failed (page " + std::to_string(i + 1) +
                    ")";
            goto done;
        }
        SetStretchBltMode(dc, HALFTONE);
        StretchDIBits(dc, blit_x, blit_y, blit_w, blit_h, 0, 0, w, h,
                      pixels.data(), &bmi, DIB_RGB_COLORS, SRCCOPY);
        if (EndPage(dc) <= 0)
        {
            AbortDoc(dc);
            error = "EndPage failed (page " + std::to_string(i + 1) + ")";
            goto done;
        }
    }
    if (EndDoc(dc) <= 0)
    {
        error = "EndDoc failed";
        goto done;
    }
    result = 0;

done:
    DeleteDC(dc);
    // PrintDlg allocates the DEVMODE/DEVNAMES blocks on the caller's
    // behalf; they survive the DC and must be released explicitly.
    if (pd.hDevMode != nullptr)
        GlobalFree(pd.hDevMode);
    if (pd.hDevNames != nullptr)
        GlobalFree(pd.hDevNames);
    if (must_uninit)
        CoUninitialize();
    return result;
}

} // namespace scheda_designer

#endif // _WIN32
