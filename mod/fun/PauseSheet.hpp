#pragma once
#include "Menu.hpp"
#include "Version.hpp"
#include <windows.h>
#include <windowsx.h>
#include <xinput.h>
#include <atomic>
#include <deque>
#include <mutex>
#include <string>
#include <vector>

namespace story {
// An owned modal sheet handles input while the game's pause screen remains underneath.
// The game scheduler and the swap chain are independent of this window.
struct PauseSnapshot {
    Snapshot state{};
    std::string shift,driver,feedback;
    PauseBag bag;
    uint64_t save{};
    Snapshot read() const {
        auto s=state;s.dutyStatus=shift.c_str();s.driverInfo=driver.c_str();s.feedback=feedback.c_str();return s;
    }
};
struct PauseChoice { Action action; int bagRow; uint32_t item; uint64_t save; std::string label; };

class PauseSheet {
    std::mutex lock;
    PauseSnapshot latest,view;
    std::deque<PauseChoice> requests;
    Menu selection;
    int category{},bagCursor{},bagBranch=-1;
    ClothingList garments;
    bool right{},closing{},disabledOwner{};
    std::string note;
    HWND game{},window{};
    HANDLE worker{};
    std::atomic<bool> running{},stopping{};
    using Closed=void(*)();
    Closed closed{};
    using PadState=DWORD(WINAPI*)(DWORD,XINPUT_STATE*);
    PadState pad{};
    HMODULE padLibrary{};
    unsigned previous{},openingKeys{};
    unsigned captured{};
    HHOOK menuKeys{};
    inline static thread_local PauseSheet* inputOwner{};
    ULONGLONG repeat{},releaseAfter{};
    RECT bounds{};
    HBITMAP backdrop{};
    static constexpr int backdropW=640,backdropH=360;
    // Sample the game's already-blurred pause menu once. The native footer and left list
    // are outside the sampled area. No GPU work or screen capture occurs in gameplay.
    void captureBackdrop(){
        if(GetForegroundWindow()!=game)return;
        RECT area{};GetClientRect(game,&area);
        POINT origin{};ClientToScreen(game,&origin);
        HDC screen=GetDC(nullptr),dc=CreateCompatibleDC(screen);
        BITMAPINFO info{};info.bmiHeader.biSize=sizeof(BITMAPINFOHEADER);
        info.bmiHeader.biWidth=backdropW;info.bmiHeader.biHeight=-backdropH;info.bmiHeader.biPlanes=1;info.bmiHeader.biBitCount=32;
        void* bits{};backdrop=CreateDIBSection(screen,&info,DIB_RGB_COLORS,&bits,nullptr,0);
        if(backdrop&&bits){
            auto old=SelectObject(dc,backdrop);SetStretchBltMode(dc,COLORONCOLOR);
            int skip=area.right*30/100;
            bool ok=StretchBlt(dc,0,0,backdropW,backdropH,screen,origin.x+skip,origin.y+area.bottom/20,area.right-skip,area.bottom*85/100,SRCCOPY);
            GdiFlush();SelectObject(dc,old);
            if(ok){
                auto* px=static_cast<unsigned char*>(bits);
                for(int i=0;i<backdropW*backdropH;++i,px+=4){px[0]=18+px[0]/3;px[1]=14+px[1]/3;px[2]=12+px[2]/3;}
            }else{DeleteObject(backdrop);backdrop=nullptr;}
        }
        DeleteDC(dc);ReleaseDC(nullptr,screen);
    }
    static constexpr int tops=7;
    static constexpr Tab pages[]={Tab::Access,Tab::Story,Tab::Wallet,Tab::Phone,Tab::Equipment,Tab::Bag,Tab::Duty};
    static constexpr COLORREF white=RGB(240,239,233),muted=RGB(175,183,187),ink=RGB(20,25,30);
    static std::wstring wide(const std::string& str){
        if(str.empty())return {};
        int n=MultiByteToWideChar(CP_UTF8,0,str.data(),int(str.size()),nullptr,0);
        std::wstring w(n,0);MultiByteToWideChar(CP_UTF8,0,str.data(),int(str.size()),w.data(),n);return w;
    }
    static RECT rect(int l,int t,int r,int b){return RECT{l,t,r,b};}
    static void fill(HDC dc,RECT r,COLORREF color){
        SetDCBrushColor(dc,color);FillRect(dc,&r,static_cast<HBRUSH>(GetStockObject(DC_BRUSH)));
    }
    static void label(HDC dc,RECT box,const std::string& str,int pixels,COLORREF color,bool bold=false,UINT flags=DT_LEFT|DT_VCENTER|DT_SINGLELINE|DT_END_ELLIPSIS){
        HFONT font=CreateFontW(-pixels,0,0,0,bold?FW_SEMIBOLD:FW_NORMAL,0,0,0,DEFAULT_CHARSET,OUT_DEFAULT_PRECIS,CLIP_DEFAULT_PRECIS,CLEARTYPE_QUALITY,DEFAULT_PITCH,L"Segoe UI");
        auto old=SelectObject(dc,font);SetBkMode(dc,TRANSPARENT);SetTextColor(dc,color);auto w=wide(str);
        DrawTextW(dc,w.c_str(),int(w.size()),&box,flags|DT_NOPREFIX);SelectObject(dc,old);DeleteObject(font);
    }
    bool confirmation()const{return selection.tab==Tab::ConfirmLink||selection.tab==Tab::ConfirmCash||selection.tab==Tab::ConfirmCancel;}
    int count()const{return selection.tab==Tab::Bag?(bagBranch<0?int(view.bag.rows.size()):int(garments.size())):selection.size();}
    const std::string& bagLabel(int i)const{return bagBranch<0?view.bag.rows[i]:garments[i].second;}
    int cursor()const{return selection.tab==Tab::Bag?bagCursor:selection.cursor;}
    void chooseCategory(int index){
        category=index;selection.go(pages[index]);bagCursor=0;bagBranch=-1;note.clear();
    }
    void input(int key){
        if(closing)return;
        if(key==VK_ESCAPE||key=='R'||key==VK_LEFT){
            if(bagBranch>=0){bagCursor=bagBranch;bagBranch=-1;note.clear();}
            else if(confirmation()){selection.input(Input::Back,view.read());note.clear();}
            else if(right){right=false;note.clear();}
            else if(key!=VK_LEFT){closing=true;releaseAfter=GetTickCount64()+120;}
        }else if(key==VK_UP||key==VK_DOWN){
            int change=key==VK_DOWN?1:-1;
            if(!right)chooseCategory((category+tops+change)%tops);
            else if(selection.tab==Tab::Bag){if(count())bagCursor=(bagCursor+count()+change)%count();note.clear();}
            else{selection.input(change==1?Input::Next:Input::Prev,view.read());note.clear();}
        }else if(key==VK_RETURN||key==VK_RIGHT){
            if(!right)right=true;
            else if(key==VK_RETURN && count()){
                auto s=view.read();
                if(selection.tab==Tab::Bag&&view.bag.carried&&bagBranch<0&&bagCursor<3){
                    bagBranch=bagCursor;bagCursor=0;garments.clear();note.clear();
                    if(bagBranch!=1)garments=view.bag.packed;
                    else if(view.bag.wardrobe)for(auto& it:*view.bag.wardrobe){
                        if(std::none_of(view.bag.packed.begin(),view.bag.packed.end(),[&](const auto& p){return p.first==it.first;}))garments.push_back(it);
                    }
                    InvalidateRect(window,nullptr,FALSE);return;
                }
                std::string title=selection.tab==Tab::Bag?bagLabel(bagCursor):confirmation()?selection.render(s).primary:selection.row(selection.cursor,s);
                auto action=selection.tab==Tab::Bag?Action::OpenBag:selection.input(Input::Select,s);
                if(action!=Action::None){
                    std::lock_guard<std::mutex> guard(lock);
                    int row=action==Action::OpenBag?(bagBranch<0?bagCursor:bagBranch):-1;
                    uint32_t item=bagBranch>=0?garments[bagCursor].first:0;
                    auto same=std::find_if(requests.begin(),requests.end(),[&](const PauseChoice& c){return c.action==action&&c.bagRow==row&&c.item==item&&c.save==view.save;});
                    if(same!=requests.end()){requests.erase(same);note="Pending change cancelled.";}
                    else {requests.push_back({action,row,item,view.save,title});note="On resume: "+title;}
                }else if(!confirmation())note=s.waiting?"A change is already pending.":!s.online?"Controller unavailable.":"No change available.";
            }
        }
        InvalidateRect(window,nullptr,FALSE);
    }
    struct Layout{int w,h,l,r,top,step,bottom,split,line,font,visible;};
    Layout layout()const{
        RECT r{};GetClientRect(window,&r);int w=r.right,h=r.bottom;
        int step=std::max(28,h*54/1080),top=h*23/100,bottom=h*80/100;
        return {w,h,w*5/100,w*95/100,top,step,bottom,w*37/100,std::max(8,w/110),std::max(14,h*24/1080),std::max(1,(bottom-top)/step)};
    }
    int first(int visible)const{return std::clamp(cursor()-visible+1,0,std::max(0,count()-visible));}
    void paint(HDC target){
        const auto g=layout();if(g.w<=0||g.h<=0)return;
        HDC dc=CreateCompatibleDC(target);HBITMAP bitmap=CreateCompatibleBitmap(target,g.w,g.h);
        auto old=SelectObject(dc,bitmap);
        fill(dc,rect(0,0,g.w,g.h),RGB(19,24,29));
        if(backdrop){
            auto memory=CreateCompatibleDC(dc);auto previousBitmap=SelectObject(memory,backdrop);
            StretchBlt(dc,g.split,0,g.w-g.split,g.h,memory,0,0,backdropW,backdropH,SRCCOPY);
            SelectObject(memory,previousBitmap);DeleteDC(memory);
        }
        fill(dc,rect(0,0,g.split,g.h),RGB(29,35,41));
        auto s=view.read();Menu home;
        label(dc,rect(g.l,g.h/17,g.split,g.h/9),"STORY MODE",g.font*3/4,muted,true);
        label(dc,rect(g.l,g.h/10,g.split,g.top-g.line),"Fun",g.font*5/2,white,true);
        label(dc,rect(g.split+2*g.line,g.h/10,g.r,g.top-g.line),bagBranch>=0?view.bag.rows[bagBranch]:home.row(category,s),g.font*2,white,true);
        fill(dc,rect(g.split+2*g.line,g.top-2,g.r,g.top),RGB(115,133,141));
        for(int i=0;i<tops;++i){
            int y=g.top+i*g.step;const bool sel=i==category;
            if(sel)fill(dc,rect(g.l-g.line/2,y,g.split-g.line,y+g.step-3),right?RGB(56,66,73):white);
            label(dc,rect(g.l,y,g.split-g.line,y+g.step-3),home.row(i,s),g.font,sel&&!right?ink:white,sel);
        }
        if(confirmation()){
            auto p=selection.render(s);
            label(dc,rect(g.split+2*g.line,g.top,g.r,g.top+g.step),p.heading,g.font*5/4,white,true);
            label(dc,rect(g.split+2*g.line,g.top+g.step,g.r,g.top+3*g.step),p.body,g.font,muted,false,DT_LEFT|DT_WORDBREAK);
            fill(dc,rect(g.split+2*g.line,g.top+3*g.step,g.r,g.top+4*g.step-3),white);
            label(dc,rect(g.split+3*g.line,g.top+3*g.step,g.r,g.top+4*g.step-3),p.primary,g.font,ink,true);
        }else{
            const int begin=first(g.visible);
            for(int i=begin;i<std::min(count(),begin+g.visible);++i){
                int y=g.top+(i-begin)*g.step;bool sel=i==cursor()&&right;
                fill(dc,rect(g.split+2*g.line,y,g.r,y+g.step-3),sel?white:RGB(37,44,50));
                const bool bag=selection.tab==Tab::Bag;
                auto name=bag?bagLabel(i):std::string(selection.row(i,s));
                std::string val=bag?"":selection.value(i,s);
                {
                    std::lock_guard<std::mutex> guard(lock);
                    if(std::any_of(requests.begin(),requests.end(),[&](const PauseChoice& c){return c.save==view.save&&c.label==name;}))val="Pending";
                }
                label(dc,rect(g.split+3*g.line,y,val.empty()?g.r-g.line:g.r-g.w/7,y+g.step-3),name,g.font,sel?ink:white,sel);
                if(!val.empty())label(dc,rect(g.r-g.w/6,y,g.r-g.line,y+g.step-3),val,g.font*4/5,sel?ink:muted,false,DT_RIGHT|DT_VCENTER|DT_SINGLELINE);
            }
            if(count()==0){
                const char* empty=bagBranch<0?(view.bag.locationHelp.empty()?"The bag is unavailable for this character.":view.bag.locationHelp.c_str()):bagBranch!=1?"No clothing packed.":!view.bag.atWardrobe?
                    "Visit a clothing shop or Jason's wardrobe.":view.bag.reading?"Wardrobe is loading. Resume briefly to finish.":"No eligible wardrobe items.";
                label(dc,rect(g.split+2*g.line,g.top,g.r,g.top+g.step),empty,g.font,white);
            }
        }
        std::string help=note.empty()?(selection.tab==Tab::Bag?"Manage Jason's clothing bag.":selection.detail(s)):note;
        label(dc,rect(g.split+2*g.line,g.bottom,g.r,g.h*88/100),help,g.font*4/5,muted,false,DT_LEFT|DT_VCENTER|DT_WORDBREAK);
        fill(dc,rect(g.l,g.h*90/100,g.r,g.h*90/100+1),RGB(106,122,128));
        label(dc,rect(g.l,g.h*91/100,g.split,g.h*98/100),std::string("Fun  ")+FunVersion,g.font*3/4,muted);
        label(dc,rect(g.split,g.h*91/100,g.r,g.h*98/100),right?"Up / Down   Browse       Enter   Select       Esc   Back":"Up / Down   Category       Enter   Open       Esc   Pause menu",g.font*4/5,white,false,DT_RIGHT|DT_VCENTER|DT_SINGLELINE);
        BitBlt(target,0,0,g.w,g.h,dc,0,0,SRCCOPY);SelectObject(dc,old);DeleteObject(bitmap);DeleteDC(dc);
    }
    static constexpr int keys[]={VK_ESCAPE,'R',VK_LEFT,VK_RETURN,VK_RIGHT,VK_UP,VK_DOWN};
    static unsigned keyboardHeld(){
        unsigned value=0;for(unsigned i=0;i<std::size(keys);++i)if(GetAsyncKeyState(keys[i])&0x8000)value|=1u<<i;
        return value;
    }
    unsigned padHeld(){
        unsigned value=0;
        XINPUT_STATE state{};
        if(pad&&pad(0,&state)==ERROR_SUCCESS){
            static constexpr WORD buttons[]={0,XINPUT_GAMEPAD_B,XINPUT_GAMEPAD_DPAD_LEFT,XINPUT_GAMEPAD_A,XINPUT_GAMEPAD_DPAD_RIGHT,XINPUT_GAMEPAD_DPAD_UP,XINPUT_GAMEPAD_DPAD_DOWN};
            for(unsigned i=0;i<std::size(keys);++i)if(state.Gamepad.wButtons&buttons[i])value|=1u<<i;
        }
        return value;
    }
    void finishWindow(){
        const bool giveFocus=GetForegroundWindow()==window;
        if(disabledOwner){EnableWindow(game,TRUE);disabledOwner=false;}
        if(giveFocus&&IsWindow(game))SetForegroundWindow(game);
        DestroyWindow(window);
    }
    void frame(){
        if(stopping||!IsWindow(game)){finishWindow();return;}
        auto foreground=GetForegroundWindow();
        bool front=(foreground==game||foreground==window)&&!IsIconic(game);
        if(!front){previous=padHeld();openingKeys=keyboardHeld();captured=0;return;}
        RECT r{};GetClientRect(game,&r);MapWindowPoints(game,nullptr,reinterpret_cast<POINT*>(&r),2);
        if(!EqualRect(&bounds,&r)||!IsWindowVisible(window)){
            bounds=r;SetWindowPos(window,HWND_TOP,r.left,r.top,r.right-r.left,r.bottom-r.top,SWP_NOACTIVATE|SWP_SHOWWINDOW);
        }
        if(foreground==game)SetForegroundWindow(window);
        openingKeys&=keyboardHeld();
        auto now=GetTickCount64();auto current=padHeld();auto edges=current&~previous;previous=current;
        if(closing){if(!((current|keyboardHeld()|captured)&7)&&now>=releaseAfter)finishWindow();return;}
        for(unsigned i=0;i<std::size(keys);++i){
            bool arrow=keys[i]==VK_UP||keys[i]==VK_DOWN;
            if((edges&(1u<<i))||(arrow&&(current&(1u<<i))&&now>=repeat)){
                input(keys[i]);repeat=now+((edges&(1u<<i))?400:120);break;
            }
        }
    }
    // VODKA also samples Esc outside the native command router. Swallow only the
    // seven menu bindings, only with this modal in the foreground. All other
    // keyboard input, including every other application's, passes through.
    static LRESULT CALLBACK menuKeyProc(int code,WPARAM event,LPARAM data){
        auto* self=inputOwner;
        if(code==HC_ACTION&&self&&GetForegroundWindow()==self->window){
            const auto* key=reinterpret_cast<const KBDLLHOOKSTRUCT*>(data);
            for(unsigned i=0;i<std::size(keys);++i)if(key->vkCode==DWORD(keys[i])){
                auto bit=1u<<i;
                bool down=event==WM_KEYDOWN||event==WM_SYSKEYDOWN;
                if(down){
                    bool repeated=(self->captured&bit)!=0;self->captured|=bit;
                    if(!(self->openingKeys&bit)&&(!repeated||keys[i]==VK_UP||keys[i]==VK_DOWN))
                        PostMessageW(self->window,WM_APP+1,keys[i],0);
                }else{
                    bool owned=(self->captured&bit)!=0;
                    self->captured&=~bit;self->openingKeys&=~bit;
                    if(!owned)return CallNextHookEx(nullptr,code,event,data);
                }
                return 1;
            }
        }
        return CallNextHookEx(nullptr,code,event,data);
    }
    static LRESULT CALLBACK proc(HWND h,UINT msg,WPARAM wp,LPARAM lp){
        auto* self=reinterpret_cast<PauseSheet*>(GetWindowLongPtrW(h,GWLP_USERDATA));
        if(msg==WM_NCCREATE){
            self=static_cast<PauseSheet*>(reinterpret_cast<CREATESTRUCTW*>(lp)->lpCreateParams);
            SetWindowLongPtrW(h,GWLP_USERDATA,reinterpret_cast<LONG_PTR>(self));self->window=h;
        }
        if(!self)return DefWindowProcW(h,msg,wp,lp);
        if(msg==WM_TIMER){self->frame();return 0;}
        if(msg==WM_APP+1){self->input(int(wp));return 0;}
        if(msg==WM_KEYDOWN||msg==WM_KEYUP){
            for(unsigned i=0;i<std::size(keys);++i)if(int(wp)==keys[i]){
                if(msg==WM_KEYUP)self->openingKeys&=~(1u<<i);
                else if(!(self->openingKeys&(1u<<i))&&(!(lp&(1L<<30))||wp==VK_UP||wp==VK_DOWN))self->input(int(wp));
                return 0;
            }
        }
        if(msg==WM_MOUSEACTIVATE)return MA_ACTIVATE;
        if(msg==WM_LBUTTONDOWN && !self->closing){
            auto g=self->layout();int y=GET_Y_LPARAM(lp),x=GET_X_LPARAM(lp);
            if(y>=g.top&&y<g.bottom&&x>=g.l-g.line/2&&x<=g.r){
                int row=(y-g.top)/g.step;
                if(x<g.split&&row<tops){self->chooseCategory(row);self->right=true;}
                else if(x>=g.split+2*g.line){
                    if(self->confirmation()){if(row==3)self->input(VK_RETURN);}
                    else if(row<g.visible && row+self->first(g.visible)<self->count()){
                        row+=self->first(g.visible);self->right=true;
                        if(self->selection.tab==Tab::Bag)self->bagCursor=row;else self->selection.cursor=row;
                        self->input(VK_RETURN);
                    }
                }
                InvalidateRect(h,nullptr,FALSE);
            }return 0;
        }
        if(msg==WM_ERASEBKGND)return 1;
        if(msg==WM_PAINT){PAINTSTRUCT ps{};auto dc=BeginPaint(h,&ps);self->paint(dc);EndPaint(h,&ps);return 0;}
        if(msg==WM_DESTROY){
            bool hadFocus=GetForegroundWindow()==h;
            if(self->disabledOwner){EnableWindow(self->game,TRUE);self->disabledOwner=false;}
            if(hadFocus)SetForegroundWindow(self->game);
            PostQuitMessage(0);return 0;
        }
        return DefWindowProcW(h,msg,wp,lp);
    }
    void loop(){
        HINSTANCE module{};
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,reinterpret_cast<LPCWSTR>(&proc),&module);
        const wchar_t* name=L"Fun.Story.PauseSheet";
        WNDCLASSW wc{};wc.hInstance=module;wc.lpfnWndProc=proc;wc.lpszClassName=name;wc.hCursor=LoadCursorW(nullptr,MAKEINTRESOURCEW(32512));
        if(RegisterClassW(&wc)){
            padLibrary=LoadLibraryExW(L"xinput1_4.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
            if(padLibrary)pad=std::bit_cast<PadState>(GetProcAddress(padLibrary,"XInputGetState"));
            using SetDpi=HANDLE(WINAPI*)(HANDLE);
            auto setDpi=std::bit_cast<SetDpi>(GetProcAddress(GetModuleHandleW(L"user32.dll"),"SetThreadDpiAwarenessContext"));
            if(setDpi)setDpi(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
            captureBackdrop();
            previous=padHeld();openingKeys=keyboardHeld();repeat=GetTickCount64()+400;
            if(CreateWindowExW(WS_EX_TOOLWINDOW,name,L"Fun - Pause",WS_POPUP,0,0,0,0,game,nullptr,module,this)){
                frame();
                if(IsWindowEnabled(game)){EnableWindow(game,FALSE);disabledOwner=true;}
                SetForegroundWindow(window);SetFocus(window);
                inputOwner=this;captured=0;
                menuKeys=SetWindowsHookExW(WH_KEYBOARD_LL,menuKeyProc,module,0);
                SetTimer(window,1,16,nullptr);
                MSG m{};while(GetMessageW(&m,nullptr,0,0)>0){TranslateMessage(&m);DispatchMessageW(&m);}
                if(menuKeys)UnhookWindowsHookEx(menuKeys);
                menuKeys=nullptr;inputOwner=nullptr;
            }
            UnregisterClassW(name,module);if(backdrop)DeleteObject(backdrop);backdrop=nullptr;
            if(padLibrary)FreeLibrary(padLibrary);padLibrary=nullptr;pad=nullptr;
        }
        if(closed&&!stopping)closed();
        running=false;
    }
public:
    bool open()const{return running.load();}
    void publish(PauseSnapshot data){std::lock_guard<std::mutex> guard(lock);latest=std::move(data);}
    bool begin(HWND owner,Closed cb){
        if(!owner||stopping)return false;
        if(running.exchange(true))return true;
        if(worker){WaitForSingleObject(worker,INFINITE);CloseHandle(worker);worker=nullptr;}
        {std::lock_guard<std::mutex> guard(lock);view=latest;}
        game=owner;closed=cb;chooseCategory(0);right=closing=false;bounds={};window=nullptr;
        worker=CreateThread(nullptr,0,[](void* obj)->DWORD{static_cast<PauseSheet*>(obj)->loop();return 0;},this,0,nullptr);
        if(!worker)running=false;
        return worker!=nullptr;
    }
    bool next(PauseChoice& out){
        std::lock_guard<std::mutex> guard(lock);
        if(requests.empty())return false;
        out=std::move(requests.front());requests.pop_front();return true;
    }
    void shutdown(){stopping=true;if(worker){WaitForSingleObject(worker,INFINITE);CloseHandle(worker);worker=nullptr;}}
};
}
