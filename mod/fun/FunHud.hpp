#pragma once
#include "Hints.hpp"
#include "Version.hpp"
#include <string_view>

namespace story {
// A non-modal script sprite surface. It never opens a page or registers a controller
// action. Draw on every presentation tick, poll input separately from the world.
struct BagPanel {
    bool open{};
    std::array<std::string,6> labels{};
    unsigned size{};
    int selected=-1,position{},rows{};
    std::string info,capacity,verb;
    funkeys::Hint extra{};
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
        constexpr float y=153,row=34,w=498;
        const float x=patrol?screen-w-48:48;
        const float line=y+77+std::max(1u,p.size)*row;
        const float feet=line+(p.info.empty()?0:28);
        rect(api,x,y,w,feet+77-y,8,206);
        text(api,bold,"Clothing bag",x+16,y+24,20,255);
        const auto count=std::to_string(p.position)+" / "+std::to_string(p.rows);
        text(api,normal,count,x+w-16-normal.width(count,14),y+24,14,205);
        text(api,normal,p.capacity,x+16,y+52,14,215);
        rect(api,x+15,y+72,w-30,1,240,92);
        for(unsigned i=0;i<p.size;++i){
            auto cy=y+77+(i+.5f)*row;
            if(int(i)==p.selected){
                rect(api,x+6,cy-row/2+1,w-12,row-2,255,42);
                rect(api,x+6,cy-row/2+1,3,row-2,250,255);
            }
            text(api,normal,p.labels[i],x+19,cy,15,250,w-38);
        }
        if(!p.size)text(api,normal,"Bag is empty",x+16,y+94,15,210);
        if(!p.info.empty())text(api,normal,p.info,x+16,line+14,13,215,w-32);
        rect(api,x+15,feet+3,w-30,1,240,92);
        float at=x+16;
        auto button=[&](std::string_view key,std::string_view label,float cy){
            const auto width=std::max(22.f,bold.width(key,12)+12);
            rect(api,at,cy-11,width,22,248,255);
            text(api,bold,key,at+(width-bold.width(key,12))*.5f,cy,12,16);
            at+=width+7;
            text(api,normal,label,at,cy,13,245);
            at+=normal.width(label,13)+19;
        };
        if(p.rows){
            button("Up","",feet+23);button("Down","Browse",feet+23);
            button("Enter",p.verb,feet+23);
        }else text(api,normal,"Hold a weapon to store it",at,feet+23,13,210);
        at=x+16;button(std::string_view(&funkeys::bag,1),"Close",feet+56);
        if(p.extra)button(std::string_view(&p.extra.key,1),p.extra.text,feet+56);
    }
public:
    bool firstDraw{};
    bool prepare(Inv& api,UI& ui,Clock now,vise::Host log){
        firstDraw=false;
        if(now>=retry&&!genuine){
            retry=now+1100;genuine=original(ui);
            if(genuine)log.log(VISE_LOG_INFO,"Fun HUD: native GTA UI atlas ready");
            else if(!tex){fallback(ui);if(!reported){log.log(VISE_LOG_INFO,"Fun HUD: waiting for native font atlas");reported=true;}}
        }
        if(!tex)return false;
        if(auto f=api.try_call<int>(n::MISC::GET_FRAME_COUNT)){
            if(*f==frame)return true;
            frame=*f;
        }
        if(now>=metrics){
            int w{},h{};api.invoke_void(n::GRAPHICS::GET_ACTUAL_SCREEN_RESOLUTION,&w,&h);
            if(w>0&&h>0)screen=1080.f*w/h;
            metrics=now+2000;
        }
        api.invoke_void(n::GRAPHICS::SET_SCRIPT_GFX_DRAW_ORDER,4);
        firstDraw=true;return true;
    }
    bool navigation(Inv& api,UI& ui,Clock now,vise::Host log,const Menu& menu,const Snapshot& snap){
        if(!prepare(api,ui,now,log))return false;
        if(!firstDraw)return true;
        const float left=std::max(32.f,screen*.035f),width=std::min(696.f,screen-left*2);
        const float x=left+22,edge=left+width-22;
        rect(api,0,0,screen,1080,6,102);
        rect(api,left,90,width,805,14,244);
        if(menu.tab!=Tab::Home)text(api,normal,"Fun",x,129,17,185);
        if(menu.tab==Tab::Home)text(api,normal,FunVersion,edge-normal.width(FunVersion,16),164,16,197);
        text(api,bold,menu.title(),x,menu.tab==Tab::Home?164:176,42,252,width-44);
        rect(api,x,215,width-44,1,152,150);
        constexpr int visible=7;
        int first=std::clamp(menu.cursor-visible+1,0,std::max(0,menu.size()-visible));
        for(int i=first;i<std::min(first+visible,menu.size());++i){
            const auto y=237.f+(i-first)*68.f;
            const bool focus=i==menu.cursor;
            rect(api,x,y,width-44,58,focus?240:42,focus?255:230);
            auto value=menu.value(i,snap);float vwidth=normal.width(value,15);
            float maxLabel=width-110-vwidth;
            text(api,focus?bold:normal,menu.row(i,snap),x+18,y+28,21,focus?17:242,maxLabel);
            if(*value)text(api,normal,value,edge-16-vwidth,y+28,15,focus?46:198);
            else if(menu.tab==Tab::Home)text(api,normal,">",edge-32,y+28,17,focus?32:194);
        }
        if(menu.size()>visible){
            auto range=std::to_string(first+1)+" - "+std::to_string(std::min(first+visible,menu.size()))+" of "+std::to_string(menu.size());
            text(api,normal,range,edge-normal.width(range,13),728,13,187);
        }
        auto note=menu.detail(snap);
        if(*note)text(api,normal,note,x,765,15,231,width-44);
        rect(api,x,811,width-44,1,140,145);
        text(api,normal,"Up / Down    Browse",x,850,14,210);
        text(api,bold,"Enter    Select",x+200,850,14,248);
        text(api,normal,"Back    Return",edge-normal.width("Back    Return",14),850,14,210);
        return true;
    }
    void draw(Inv& api,UI& ui,Clock now,vise::Host log,const BagPanel& panel,
              funkeys::Hint wardrobe,funkeys::Hint group,funkeys::Hint patrol,bool onDuty,funkeys::Hint syringe={},bool reticle=false,const char* bagNotice=nullptr){
        if(now>=lookup){mobile=funkeys::phone(now);lookup=now+65;}
        if(!panel.open&&!mobile&&!wardrobe&&!group&&!patrol&&!syringe&&!reticle&&!bagNotice)return;
        if(!prepare(api,ui,now,log))return;
        if(!firstDraw)return;
        if(reticle){
            rect(api,screen*.5f-3,537,6,6,18,200);rect(api,screen*.5f-1,539,2,2,255,255);
        }
        if(panel.open)list(api,panel,onDuty);
        // The scanned vehicle card occupies the lower right, starting at y=726.
        float y=mobile?657.f:853.f;
        for(auto h:{mobile,syringe,group,patrol,wardrobe}){
            if(!h||(h.key==funkeys::bag&&panel.open))continue;
            hint(api,h,y);y-=44;
            if(mobile)break;
        }
        if(bagNotice&&!panel.open&&!mobile){
            const float width=normal.width(bagNotice,16.f),right=screen-46;
            rect(api,right-width-24,y-20,width+26,40,9,180);
            text(api,normal,bagNotice,right-width-12,y,16,252);
        }
    }
    void release(UI& ui){if(local&&ui.picture_release)ui.picture_release(ui.ctx,local);local=tex=0;}
};
}
