#pragma once
#include "Hints.hpp"
#include <string_view>

namespace story {
// A non-modal script sprite surface. It never opens a page or registers a controller
// action. Draw on every presentation tick, poll input separately from the world.
struct BagPanel {
    bool open{},gear{};
    std::array<std::string,9> labels{};
    unsigned size{},page{},total{};
    int selected=-1;
    std::string info;
    funkeys::Hint extra{},pocket{};
};
class FunHud {
    using Font=vise_gameui_atlas_font;
    using Glyph=vise_gameui_glyph;
    struct Face {
        std::array<const Glyph*,128> g{};
        float top{},cap{};
        void set(const Font& f){
            g={};top=float(f.cap_top);cap=float(std::max(1,f.cap));
            for(unsigned i=0;i<f.glyph_count;++i)if(f.glyphs[i].code<128)g[f.glyphs[i].code]=f.glyphs+i;
        }
        const Glyph* get(unsigned char c)const{return c<128&&g[c]?g[c]:g['?'];}
        float width(std::string_view s,float size)const{
            float pen=0;for(auto c:s)if(auto p=get(c))pen+=p->advance;
            return pen*size/cap;
        }
    } normal,bold;
    uint64_t tex{},local{};
    uint32_t hash{};
    int frame=-1;
    float screen=1920,tw{},th{},wx{},wy{};
    Clock retry{},metrics{},lookup{};
    bool genuine{},reported{};
    funkeys::Hint mobile{};
    std::array<Glyph,95> backup{};
    static constexpr char fallbackName[]="fun_keys_ascii_v1";
    bool original(UI& ui){
        const vise_gameui_atlas* a{};const char* reason=nullptr;
        if(!ui.game_atlas||ui.game_atlas(ui.ctx,&a,&reason)!=VISE_OK||!a||!a->key||
           !a->fonts||!a->shapes||!a->width||!a->height)return false;
        const Font *body{},*head{};const vise_gameui_atlas_rect* fill{};
        for(unsigned i=0;i<a->font_count;++i){
            auto& f=a->fonts[i];if(!f.face||!f.glyphs||f.size!=30||!f.cap)continue;
            if(!std::strcmp(f.face,"plain"))body=&f;
            if(!std::strcmp(f.face,"bold"))head=&f;
        }
        for(unsigned i=0;i<a->shape_count;++i)
            if(a->shapes[i].name&&!std::strcmp(a->shapes[i].name,"white"))fill=a->shapes+i;
        if(!body||!head||!fill)return false;
        normal.set(*body);bold.set(*head);
        if(!normal.get('A')||!bold.get('J'))return false;
        tex=a->key;hash=a->texture_hash;tw=float(a->width);th=float(a->height);
        wx=fill->x+.5f*fill->w;wy=fill->y+.5f*fill->h;
        return true;
    }
    // VISE may stream the original font late. Keep the keys legible during that interval.
    void fallback(UI& ui){
        if(!ui.picture_rgba||local)return;
        constexpr int W=768,H=384;
        BITMAPINFO b{};auto& m=b.bmiHeader;m.biSize=sizeof m;m.biWidth=W;m.biHeight=-H;
        m.biPlanes=1;m.biBitCount=32;m.biCompression=BI_RGB;
        void* ptr{};HDC dc=CreateCompatibleDC(nullptr);if(!dc)return;
        auto map=CreateDIBSection(dc,&b,DIB_RGB_COLORS,&ptr,nullptr,0);
        auto font=CreateFontW(-35,0,0,0,FW_MEDIUM,FALSE,FALSE,FALSE,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,
                              CLIP_DEFAULT_PRECIS,ANTIALIASED_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        if(map&&ptr&&font){
            auto om=SelectObject(dc,map),of=SelectObject(dc,font);
            PatBlt(dc,0,0,W,H,BLACKNESS);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,RGB(255,255,255));
            for(unsigned i=0;i<95;++i){
                wchar_t letter=wchar_t(32+i);int x=(i%16)*48,y=(i/16)*56;
                SIZE sz{};GetTextExtentPoint32W(dc,&letter,1,&sz);TextOutW(dc,x+4,y,&letter,1);
                backup[i]={32u+i,uint16_t(x),uint16_t(y),48,54,-4,int16_t(sz.cx)};
            }
            GdiFlush();auto px=static_cast<uint8_t*>(ptr);
            for(int i=0;i<W*H;++i){auto q=px+4*i;q[3]=i>=W*350?255:q[0];q[0]=q[1]=q[2]=255;}
            if(ui.picture_rgba(ui.ctx,fallbackName,W,H,px,W*H*4,&local)==VISE_OK&&local){
                Font f{};f.cap=25;f.cap_top=9;f.glyph_count=95;f.glyphs=backup.data();
                normal.set(f);bold.set(f);tex=local;tw=W;th=H;wx=12;wy=366;
                hash=vise::game::joaat32(fallbackName);
            }
            SelectObject(dc,of);SelectObject(dc,om);
        }
        if(font)DeleteObject(font);
        if(map)DeleteObject(map);
        DeleteDC(dc);
    }
    void piece(Inv& api,float x,float y,float w,float h,float u,float v,float uw,float vh,int c,int a=255){
        api.invoke_void(n::GRAPHICS::_DRAW_SCRIPT_SPRITE_WITH_UV,tex,hash,(x+.5f*w)/screen,(y+.5f*h)/1080.f,
            w/screen,h/1080.f,0.f,c,c,c,a,u/tw,v/th,(u+uw)/tw,(v+vh)/th);
    }
    void rect(Inv& api,float x,float y,float w,float h,int c,int a){
        piece(api,x,y,w,h,wx-1,wy-1,2,2,c,a);
    }
    void text(Inv& api,const Face& f,std::string_view s,float x,float cy,float cap,int color,float limit=1000.f){
        float z=cap/f.cap;
        float end=x+limit;const auto y=cy-(f.top+f.cap*.5f)*z;
        const bool truncate=f.width(s,cap)>limit;
        for(unsigned char c:s){
            if((c&0xc0)==0x80)continue;
            auto p=f.get(c);if(!p)continue;
            if(truncate&&x+(p->advance*z)+cap*1.3f>end){
                text(api,f,"...",x,cy,cap,color);return;
            }
            if(c!=' ')piece(api,x+z*p->xoff,y,z*p->w,z*p->h,p->x,p->y,p->w,p->h,color);
            x+=z*p->advance;
        }
    }
    void keycap(Inv& api,char key,float x,float cy,float size=24.f){
        rect(api,x+1,cy-size/2,size-2,size,251,255);
        rect(api,x,cy-size/2+1,1,size-2,251,255);
        rect(api,x+size-1,cy-size/2+1,1,size-2,251,255);
        std::string_view s(&key,1);
        text(api,bold,s,x+(size-bold.width(s,14))/2,cy,14,18);
    }
    void hint(Inv& api,funkeys::Hint h,float y){
        const float right=screen-46;
        const float w=std::min(400.f,normal.width(h.text,16));
        rect(api,right-w-64,y-20,w+66,40,9,180);
        text(api,normal,h.text,right-w-41,y,16,252,w+.5f);
        keycap(api,h.key,right-32,y,25);
    }
    void list(Inv& api,const BagPanel& p,bool patrol){
        constexpr float y=153,row=36;
        float w=426.f;
        for(unsigned i=0;i<p.size;++i)w=std::max(w,std::min(498.f,normal.width(p.labels[i],13.5f)+70.f));
        if(!p.info.empty())w=std::max(w,std::min(498.f,normal.width(p.info,13)+34.f));
        const float x=patrol?screen-w-48:48;
        const float line=y+51+std::max(1u,p.size)*row;
        rect(api,x,y,w,line-y+49+(p.info.empty()?0:32),8,206);
        text(api,bold,p.gear?"Side pocket":"Clothing bag",x+16,y+25,20,255);
        auto count=std::to_string(p.total)+(p.gear?" of 3":" of 12");
        text(api,normal,count,x+w-16-normal.width(count,14),y+25,14,205);
        rect(api,x+15,y+48,w-30,1,240,92);
        for(unsigned i=0;i<p.size;++i){
            auto cy=y+51+(i+.5f)*row;
            if(int(i)==p.selected)rect(api,x+6,cy-row/2+1,w-12,row-2,255,42);
            keycap(api,char('1'+i),x+16,cy,23);
            auto size=std::clamp(15.f*(w-69)/std::max(1.f,normal.width(p.labels[i],15)),12.5f,15.f);
            text(api,normal,p.labels[i],x+54,cy,size,250,w-68);
        }
        if(!p.size)text(api,normal,"No clothes packed",x+16,y+70,15,210);
        auto cy=line;
        if(!p.info.empty()){text(api,normal,p.info,x+16,line+14,13,215,w-32);cy+=32;}
        rect(api,x+15,cy+3,w-30,1,240,92);
        float at=x+16;
        auto button=[&](funkeys::Hint h){
            if(!h)return;
            keycap(api,h.key,at,cy+25,21);
            text(api,normal,h.text,at+30,cy+25,13,245);
            at+=normal.width(h.text,13)+47;
        };
        button({funkeys::bag,"Close"});
        if(p.total>9)button({'0',p.page?"First":"More"});
        button(p.extra);button(p.pocket);
    }
public:
    void draw(Inv& api,UI& ui,Clock now,vise::Host log,const BagPanel& panel,
              funkeys::Hint wardrobe,funkeys::Hint group,funkeys::Hint patrol,bool onDuty){
        if(now>=lookup){mobile=funkeys::phone(now);lookup=now+65;}
        if(!panel.open&&!mobile&&!wardrobe&&!group&&!patrol)return;
        if(now>=retry&&!genuine){
            retry=now+1100;genuine=original(ui);
            if(genuine)log.log(VISE_LOG_INFO,"Fun HUD: native GTA UI atlas ready");
            else if(!tex){fallback(ui);if(!reported){log.log(VISE_LOG_INFO,"Fun HUD: waiting for native font atlas");reported=true;}}
        }
        if(!tex)return;
        if(auto f=api.try_call<int>(n::MISC::GET_FRAME_COUNT)){
            if(*f==frame)return;
            frame=*f;
        }
        if(now>=metrics){
            int w{},h{};api.invoke_void(n::GRAPHICS::GET_ACTUAL_SCREEN_RESOLUTION,&w,&h);
            if(w>0&&h>0)screen=1080.f*w/h;
            metrics=now+2000;
        }
        api.invoke_void(n::GRAPHICS::SET_SCRIPT_GFX_DRAW_ORDER,4);
        if(panel.open)list(api,panel,onDuty);
        // The scanned vehicle card occupies the lower right, starting at y=726.
        float y=mobile?657.f:853.f;
        for(auto h:{mobile,group,patrol,wardrobe}){
            if(!h||(h.key==funkeys::bag&&panel.open))continue;
            hint(api,h,y);y-=44;
            if(mobile)break;
        }
    }
    void release(UI& ui){if(local&&ui.picture_release)ui.picture_release(ui.ctx,local);local=tex=0;}
};
}
