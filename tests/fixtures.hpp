#pragma once
#include <filesystem>
#include <fstream>
#include <vector>
#include <algorithm>
#include <string>
#include <windows.h>
#include "check.hpp"

// Opt-in test artifact. Only the three synthetic practice windows and the
// settings panel created by win_app_tests on a private desktop are eligible.
inline void snapshot(HWND w,DWORD testPid,const wchar_t* name) {
    wchar_t folder[1024]{};
    DWORD size=GetEnvironmentVariableW(L"PAPERPEEK_FIXTURES",folder,1024);
    if(!size || size>=1024) return;
    DWORD pid{};
    GetWindowThreadProcessId(w,&pid);
    CHECK(pid==testPid);
    RECT area{};
    GetClientRect(w,&area);
    BITMAPINFO bi{};
    auto& h=bi.bmiHeader;
    h.biWidth=area.right;
    h.biHeight=-area.bottom;
    h.biSize=sizeof(h);
    h.biPlanes=1;
    h.biBitCount=32;
    h.biCompression=BI_RGB;
    h.biSizeImage=area.right*area.bottom*4;
    auto dc=CreateCompatibleDC(nullptr);
    void* data=nullptr;
    auto image=CreateDIBSection(dc,&bi,DIB_RGB_COLORS,&data,nullptr,0);
    CHECK(dc && image && data);
    auto old=SelectObject(dc,image);
    CHECK(PrintWindow(w,dc,PW_CLIENTONLY));
    GdiFlush();
    std::ofstream out(std::filesystem::path(folder)/name,std::ios::binary);
    BITMAPFILEHEADER header{};
    header.bfType=0x4d42;
    header.bfOffBits=sizeof(header)+sizeof(h);
    header.bfSize=header.bfOffBits+h.biSizeImage;
    out.write(reinterpret_cast<const char*>(&header),sizeof(header));
    out.write(reinterpret_cast<const char*>(&h),sizeof(h));
    out.write(reinterpret_cast<const char*>(data),h.biSizeImage);
    out.close();
    CHECK(out.good());
    SelectObject(dc,old);
    DeleteObject(image);
    DeleteDC(dc);
}
