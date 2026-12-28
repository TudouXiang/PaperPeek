#pragma once
#include <filesystem>
#include <fstream>
#include <vector>
#include <algorithm>
#include <string>
#include <windows.h>
#include "check.hpp"
#include "fold.hpp"

struct Pixels {
    std::filesystem::path folder;
    BITMAPINFOHEADER header{};
    std::vector<uint32_t> colors;
    void save(const wchar_t* name) const {
        std::ofstream out(folder/name,std::ios::binary);
        BITMAPFILEHEADER bf{};
        bf.bfType=0x4d42;
        bf.bfOffBits=sizeof(bf)+sizeof(header);
        bf.bfSize=bf.bfOffBits+header.biSizeImage;
        out.write(reinterpret_cast<const char*>(&bf),sizeof(bf));
        out.write(reinterpret_cast<const char*>(&header),sizeof(header));
        out.write(reinterpret_cast<const char*>(colors.data()),header.biSizeImage);
        out.close();
        CHECK(out.good());
    }
};

// Opt-in test artifact. Only the three synthetic practice windows and the
// settings panel created by win_app_tests on a private desktop are eligible.
inline Pixels snapshot(HWND w,DWORD testPid,const wchar_t* name) {
    wchar_t folder[1024]{};
    DWORD size=GetEnvironmentVariableW(L"PAPERPEEK_FIXTURES",folder,1024);
    if(!size || size>=1024) return {};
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
    auto pixels=static_cast<uint32_t*>(data);
    Pixels capture{folder,h,{pixels,pixels+h.biSizeImage/4}};
    SelectObject(dc,old);
    DeleteObject(image);
    DeleteDC(dc);
    capture.save(name);
    return capture;
}

// A reproducible illustration from private test fixtures, never desktop
// pixels. Live composition is exercised independently by windows.live.
inline void illustrate(Pixels top,const Pixels& under,POINT origin,const peek::Fold& f,
                       const wchar_t* name) {
    if(top.colors.empty()) return;
    CHECK(top.header.biWidth==under.header.biWidth && top.header.biHeight==under.header.biHeight);
    int width=top.header.biWidth;
    std::vector<uint32_t> paper(top.colors.size());
    f.raster({int(origin.x),int(origin.y),width,-int(top.header.biHeight)},paper.data(),width);
    for(size_t i=0;i<paper.size();++i) {
        peek::Point p{origin.x+double(i%width)+0.5,origin.y+double(i/width)+0.5};
        auto base=f.revealed(p)?under.colors[i]:top.colors[i];
        unsigned alpha=255-(paper[i]>>24);
        uint32_t color=paper[i]&0xffffff;
        for(int shift:{0,8,16}) color+=(((base>>shift)&255)*alpha/255)<<shift;
        top.colors[i]=color;
    }
    top.save(name);
}
