#pragma once
#include "PatrolWorld.hpp"

namespace story::patrol {
// One texture for the lifetime of the plugin. The background and label never
// change; each decimal place samples a fixed-width cell of the digit strip.
class ClockHud {
    static constexpr int Width=512, Height=96, Cell=32, Row=48, Label=224;
    static constexpr char Name[]="fun_patrol_clock_v1";
    uint64_t key{};
    Clock retry{},metricsAt{};
    float screenWidth=1920.f;
    int lastFrame=-1;

    bool load(UI& ui){
        if(!ui.picture_rgba)return false;
        BITMAPINFO info{};
        info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=Width;
        info.bmiHeader.biHeight=-Height;
        info.bmiHeader.biPlanes=1;
        info.bmiHeader.biBitCount=32;
        info.bmiHeader.biCompression=BI_RGB;
        void* pixels=nullptr;
        HDC dc=CreateCompatibleDC(nullptr);
        if(!dc)return false;
        HBITMAP image=CreateDIBSection(dc,&info,DIB_RGB_COLORS,&pixels,nullptr,0);
        HFONT font=CreateFontW(-39,0,0,0,FW_MEDIUM,FALSE,FALSE,FALSE,DEFAULT_CHARSET,
            OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        bool loaded=false;
        if(image&&font&&pixels){
            HGDIOBJ oldImage=SelectObject(dc,image),oldFont=SelectObject(dc,font);
            PatBlt(dc,0,0,Width,Height,BLACKNESS);
            SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(255,255,255));
            RECT label{2,0,Label,Row};
            DrawTextW(dc,L"COP MODE",8,&label,DT_SINGLELINE|DT_VCENTER|DT_LEFT|DT_NOPREFIX);
            for(int i=0;i<11;++i){
                wchar_t ch=i==10?L':':wchar_t(L'0'+i);
                RECT slot{i*Cell,Row,(i+1)*Cell,Height};
                DrawTextW(dc,&ch,1,&slot,DT_SINGLELINE|DT_VCENTER|DT_CENTER|DT_NOPREFIX);
            }
            GdiFlush();
            auto rgba=static_cast<uint8_t*>(pixels);
            for(int y=0;y<Height;++y)for(int x=0;x<Width;++x){
                auto p=rgba+4*(y*Width+x);
                p[3]=(x>=Width-8&&y<8)?255:p[0];
                p[0]=p[1]=p[2]=255;
            }
            loaded=ui.picture_rgba(ui.ctx,Name,Width,Height,rgba,Width*Height*4,&key)==VISE_OK && key;
            SelectObject(dc,oldFont);SelectObject(dc,oldImage);
        }
        if(font)DeleteObject(font);
        if(image)DeleteObject(image);
        DeleteDC(dc);
        return loaded;
    }
    void piece(Inv& api,float x,float y,float w,float h,int sx,int sy,int sw,int sh,int shade,int alpha)const{
        api.invoke_void(n::GRAPHICS::_DRAW_SCRIPT_SPRITE_WITH_UV,key,vise::game::joaat32(Name),
            (x+w*.5f)/screenWidth,(y+h*.5f)/1080.f,w/screenWidth,h/1080.f,
            0.f,shade,shade,shade,alpha,float(sx)/Width,float(sy)/Height,float(sx+sw)/Width,float(sy+sh)/Height);
    }
public:
    void prepare(UI& ui,Clock now){
        if(key||now<retry)return;
        retry=now+1200;load(ui);
    }
    void draw(Inv& api,UI& ui,Clock now,Clock seconds){
        prepare(ui,now);
        if(!key)return;
        if(const auto frame=api.try_call<int>(n::MISC::GET_FRAME_COUNT)){
            if(*frame==lastFrame)return;
            lastFrame=*frame;
        }
        if(now>=metricsAt){
            metricsAt=now+1000;
            int w{},h{};
            api.invoke_void(n::GRAPHICS::GET_ACTUAL_SCREEN_RESOLUTION,&w,&h);
            if(w>0&&h>0)screenWidth=1080.f*float(w)/float(h);
        }
        char value[32];
        const int length=std::snprintf(value,sizeof value,"%02llu:%02u",
            static_cast<unsigned long long>(seconds/60),static_cast<unsigned>(seconds%60));
        const float left=.017f*screenWidth,top=285.f;
        constexpr float cellWidth=14.f,separatorWidth=8.f;
        const float digitsLeft=left+130.f;
        const float panelWidth=130.f+(length-1)*cellWidth+separatorWidth+16.f;
        api.invoke_void(n::GRAPHICS::SET_SCRIPT_GFX_DRAW_ORDER,4);
        piece(api,left,top,panelWidth,43.f,Width-6,2,2,2,14,207);
        piece(api,left+14.f,top+9.5f,112.f,24.f,0,0,Label,Row,255,250);
        float pen=digitsLeft;
        for(int i=0;i<length;++i){
            const bool colon=value[i]==':';
            const float advance=colon?separatorWidth:cellWidth;
            const int slot=colon?10:value[i]-'0';
            piece(api,pen+(advance-16.f)*.5f,top+9.5f,16.f,24.f,slot*Cell,Row,Cell,Row,255,250);
            pen+=advance;
        }
    }
    void release(UI& ui){
        if(key&&ui.picture_release)ui.picture_release(ui.ctx,key);
        key=0;lastFrame=-1;retry=0;
    }
};
}
