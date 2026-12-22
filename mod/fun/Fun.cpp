#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <atomic>
#include <bit>
#include "Menu.hpp"
#include "Crew.hpp"
#include "WardrobeBag.hpp"
#include "CopMode.hpp"
#include "EquipmentDrops.hpp"
#include "PauseSheet.hpp"
#include "Version.hpp"

namespace {
using namespace story;
vise::Host host(nullptr);
vise_handle_t entry{},ticker{};
UI ui{};
Crew crew;
Menu menu;
WardrobeBag bag;
FunHud wardrobeHud;
CopMode duty;
EquipmentDrops drops;
SyringeKit syringes;
PauseSheet pauseSheet;
std::atomic<uint32_t> lastWorldMs{},openedWorldMs{},sheetTicks{};
std::atomic<Clock> openedWall{};
std::atomic<bool> checkResume{};
std::atomic<bool> waitForWorldClock{};
bool fieldPage{};
bool waitingForRespawn{};
Handle lastLivePed{},returningPed{};
Clock readySince{},suspendedAt{},nextRecoveryLog{};
HANDLE mapping{};
volatile LONG* bus{};
bool active{},phoneEnabled=true, prev[256]{};
Clock throttle{},nextSetup{},nextPoll{},callEnd{},lastInput{},messageUntil{},openSince{},snooze{};
uint32_t prevGameTime{};
uint32_t prevPatrolTime{};
bool patrolWasCounting{};
Clock elapsedGameplay{},patrolClock{};
Clock musicStart{};
bool musicRunning{};
Point musicSource{};
Clock spatialAt{}, obstructionAt{};
float obstructionGain{1.f};

// One atomic word keeps left/right balance and distance gain from the same camera sample.
void publishSoundPosition(){
    if(!bus || elapsedGameplay<spatialAt)return;
    spatialAt=elapsedGameplay+100;
    auto& inv=crew.api;
    auto ears=inv.try_call<Point>(n::CAMERA::GET_FINAL_RENDERED_CAM_COORD);
    auto rot=inv.try_call<Point>(n::CAMERA::GET_FINAL_RENDERED_CAM_ROT,2);
    if(!ears||!rot||!vise::game::is_finite(*ears)||!vise::game::is_finite(*rot)){
        InterlockedExchange(bus+12,0);return;
    }
    const float d=gap(*ears,musicSource);
    float gain=d<=3.f?1.f:3.f/(3.f+.35f*(d-3.f));
    gain*=std::clamp((90.f-d)/15.f,0.f,1.f);
    if(elapsedGameplay>=obstructionAt){
        obstructionAt=elapsedGameplay+480;
        obstructionGain=1.f;
        if(d>2.f){
            const auto ray=vise::game::World(inv).raycast(*ears,musicSource,1);
            if(ray&&ray->hit&&gap(ray->coords,musicSource)>.9f)obstructionGain=.58f;
        }
    }
    const float x=musicSource.x-ears->x,y=musicSource.y-ears->y;
    const float pan=(x*std::cos(rot->z)+y*std::sin(rot->z))/std::max(2.f,std::hypot(x,y));
    const auto leftRight=std::lround(1000*std::clamp(pan,-1.f,1.f))+1000;
    InterlockedExchange(bus+12,LONG((leftRight<<16)|std::lround(1000*gain*obstructionGain)));
}
// Mailbox slot 11 publishes the cue's gameplay position + 1 in milliseconds.
// Zero ends the cue. A negative position explicitly pauses it on our menu.
void publishMusic(){
    const auto phase=crew.phase;
    const bool audible=crew.sceneStart&&phase==Crew::Phase::Scene;
    if(audible&&!musicRunning){
        musicStart=elapsedGameplay;spatialAt=obstructionAt=0;
        musicSource=crew.site;
        for(const auto& actor:crew.actors)if(crew.alive(actor.ped)){
            musicSource=crew.pos(actor.ped);break;
        }
        musicSource.z+=.85f;
    }
    if(audible)publishSoundPosition();
    musicRunning=audible;
    const auto position=elapsedGameplay-musicStart;
    LONG value=audible&&position<180000?LONG(position+1):0;
    if(bus)InterlockedExchange(bus+11,active?-value:value);
}
uint64_t page{};
uint32_t contact{},callId{};
uint32_t handledCall{};
Clock handledAt{};
Page shown{};
char feedback[112]{};
void message(const char* txt){std::snprintf(feedback,sizeof feedback,"%s",txt);messageUntil=GetTickCount64()+3200;}
bool pressed(int k){return (GetAsyncKeyState(k)&0x8000)!=0;}
bool key(int k){bool down=pressed(k);bool edge=down&&!prev[k];prev[k]=down;return edge;}
bool focused(){DWORD pid{};GetWindowThreadProcessId(GetForegroundWindow(),&pid);return pid==GetCurrentProcessId();}
bool loadUi(){
    using Query=int(VISE_CALL*)(void*,uint32_t);
    auto mod=GetModuleHandleW(L"vise_core.dll");
    auto proc=mod?GetProcAddress(mod,"vise_core_get_gameui_api"):nullptr;
    return proc&&std::bit_cast<Query>(proc)(&ui,sizeof ui)&&ui.available&&ui.phone_contact_callable_add;
}
void connect(){
    if(bus)return;
    mapping=OpenFileMappingW(FILE_MAP_READ|FILE_MAP_WRITE,false,L"Local\\StoryFun.Controls.2");
    if(mapping){bus=(volatile LONG*)MapViewOfFile(mapping,FILE_MAP_READ|FILE_MAP_WRITE,0,0,52);
        if(!bus){CloseHandle(mapping);mapping=nullptr;}}
}
Snapshot state(Clock now){
    Snapshot s;
    s.syringes=syringes.count();s.syringeDrawn=syringes.drawn();
    s.cancellable=crew.phase==Crew::Phase::Dispatch||crew.phase==Crew::Phase::Scene;
    s.phone=phoneEnabled;s.contact=contact!=0;s.knife=crew.selected==Crew::Knife;
    s.feedback=now<messageUntil?feedback:"";
    s.dutyStatus=duty.status();s.driverInfo=duty.stop.detail.c_str();
    if(bus){s.online=DWORD(GetTickCount()-DWORD(bus[0]))<2200&&bus[10]==LONG(GetCurrentProcessId());
        s.flags=bus[2];s.waiting=bus[4]!=bus[5];s.lineage=bus[7];}
    return s;
}
LONG lastSeq{};bool requestPending{};
void pollReply(){
    if(!bus||!requestPending||bus[5]!=lastSeq)return;
    MemoryBarrier();requestPending=false;
    const char* replies[]={"", "Applied.", "Unavailable in this session.", "Queued for gameplay.", "Already queued.", "Save link requested."};
    int status=bus[6];message(status>=1&&status<=5?replies[status]:"Controller unavailable.");
}
void closePage(){
    if(page&&ui.page_close)ui.page_close(ui.ctx,page);
    page=0;active=false;bag.close();duty.stop.menuOpen=false;
    if(!fieldPage){host.return_to_pause_entry(entry);host.set_pause_page_active(entry,false);}
    fieldPage=false;
}
bool worldAvailable(Clock now){
    auto& inv=crew.api;
    const auto ped=crew.current();
    const int id=inv.try_call<int>(n::PLAYER::GET_PLAYER_INDEX).value_or(-1);
    const bool live=id>=0 && crew.alive(ped) && !inv.call<bool>(n::PLAYER::IS_PLAYER_DEAD,id);
    const bool changed=lastLivePed.valid() && ped!=lastLivePed;
    if(!waitingForRespawn && lastLivePed.valid() && (!live || changed)){
        waitingForRespawn=true;suspendedAt=now;readySince=0;nextRecoveryLog=now;
        host.log(VISE_LOG_INFO,live?"Fun: player replaced, suspending world actions":"Fun: player lost or dead, suspending world actions");
        crew.finishHitLog("player transition");
        duty.interrupted(inv);
        syringes.suspend(inv);
        musicRunning=false;
        if(bus)InterlockedExchange(bus+11,0);
        // Close only our UI. Returning to the pause list here can interrupt Wasted.
        if(page && ui.page_close)ui.page_close(ui.ctx,page);
        if(active && !fieldPage && entry.id)host.set_pause_page_active(entry,false);
        page=0;active=fieldPage=false;bag.suspend(ui);
        if(!crew.idle())crew.hidePrompt();
        if(callId && ui.phone_call_end)ui.phone_call_end(ui.ctx,callId);
        callId=0;prevGameTime=0;
    }
    if(!waitingForRespawn && lastLivePed.valid())return true;
    const bool visible=live && inv.call<bool>(n::CAMERA::IS_SCREEN_FADED_IN);
    const bool playing=live && inv.call<bool>(n::PLAYER::IS_PLAYER_PLAYING,id);
    const bool collision=live && inv.call<bool>(n::ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY,ped);
    const bool ready=visible && playing && collision && !inv.call<bool>(n::STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS);
    if(waitingForRespawn && now>=nextRecoveryLog){
        char line[132]{};
        std::snprintf(line,sizeof line,"Fun: waiting for respawn %llums alive=%d visible=%d playing=%d collision=%d",
            (unsigned long long)(now-suspendedAt),int(live),int(visible),int(playing),int(collision));
        host.log(VISE_LOG_INFO,line);nextRecoveryLog=now+10000;
    }
    if(!ready){readySince=0;return false;}
    if(returningPed!=ped || !readySince){returningPed=ped;readySince=now;}
    if(now-readySince<1200)return false;
    lastLivePed=ped;
    if(waitingForRespawn){
        if(!crew.idle()){
            const auto gen=crew.save();
            crew.reset(gen && gen==crew.generation);
        }
        crew.haveOutside=false;crew.entranceCount=0;crew.observed={};
        bag.resumeAfterRespawn(ui,inv,now);
        drops.cancel(inv,ui);
        // Consume any input left held across the death screen.
        for(int k:{'B','G','J','T','H'})prev[k]=pressed(k);
        handledAt=now;
        host.log(VISE_LOG_INFO,"Fun: respawn confirmed; player alive, screen visible, collision loaded");
    }
    waitingForRespawn=false;readySince=0;
    return true;
}
void apply(Action cmd,Clock now){
    if(cmd==Action::None)return;
    if(cmd==Action::StartDuty){
        if(!crew.freeRoam()){message("Start in free roam.");return;}
        if(active){
            if(!fieldPage)host.set_pause_page_active(entry,false);
            fieldPage=true;closePage();
        }
        duty.start(crew.api,crew.current(),patrolClock);return;
    }
    if(cmd==Action::ExtendDuty){duty.addTime();return;}
    if(cmd==Action::EndDuty){duty.end(crew.api,patrolClock);return;}
    if(cmd>=Action::Licence && cmd<=Action::EndStop){
        duty.stop.select(crew.api,ui,crew.current(),int(cmd)-int(Action::Licence),patrolClock);
        if(!duty.stop.menuOpen&&active)closePage();
        return;
    }
    if(cmd>=Action::Machete && cmd<=Action::Sniper){
        static constexpr uint32_t items[]={0xED6E6008u,0xF59F9D17u,0x241C85A2u,0x2F824957u};
        drops.queue(crew.api,ui,crew.current(),items[int(cmd)-int(Action::Machete)],elapsedGameplay,crew.save());message("Placement requested.");return;
    }
    if(cmd==Action::DropSyringe){message(syringes.drop(now));return;}
    if(cmd==Action::EquipSyringe){message(syringes.toggle(crew.api,crew.current(),now));return;}
    if(cmd==Action::OpenBag){bag.open(false);return;}
    if(cmd==Action::Close){closePage();return;}
    if(cmd==Action::CancelCrew){
        if(crew.phase==Crew::Phase::Dispatch||crew.phase==Crew::Phase::Scene){crew.stop("Crew dismissed. No charge.");message("Call ended.");}
        return;
    }
    if(cmd==Action::Phone||cmd==Action::Loadout){
        if(!crew.idle()){message("Finish the current job first.");return;}
        if(cmd==Action::Loadout){crew.selected=crew.selected==Crew::Knife?Crew::Smg:Crew::Knife;message("Equipment selected.");return;}
        if(phoneEnabled&&contact){
            if(ui.phone_contact_callable_remove(ui.ctx,contact)!=VISE_OK){message("Phone is busy. Try again.");return;}
            contact=0;
        }
        phoneEnabled=!phoneEnabled;nextSetup=0;return;
    }
    auto s=state(now);
    if(!bus||!s.online||s.waiting)return;
    bus[3]=int(cmd);bus[8]=LONG(GetCurrentProcessId());bus[9]=LONG(GetTickCount());
    MemoryBarrier();lastSeq=InterlockedIncrement(&bus[4]);requestPending=true;
}
void returnFromSheet(){
    // The row never left the stock list. Release command ownership without
    // resetting the router's live focus, so an immediate second Enter reopens Fun.
    host.set_pause_page_active(entry,false);
    char line[160]{};
    std::snprintf(line,sizeof line,"Fun: closed to native pause after %llums, game clock %u, script ticks during sheet %u",
        (unsigned long long)(GetTickCount64()-openedWall.load()),unsigned(openedWorldMs.load()),unsigned(sheetTicks.load()));
    host.log(VISE_LOG_INFO,line);waitForWorldClock=true;checkResume=true;
}
int32_t VISE_CALL onSelect(void*,vise_handle_t selected){
    if(pauseSheet.open())return 1;
    HWND owner=GetForegroundWindow();
    if(!focused()||host.set_pause_page_active(selected,true)!=VISE_OK)return 0;
    openedWorldMs=lastWorldMs.load();openedWall=GetTickCount64();sheetTicks=0;
    if(!pauseSheet.begin(owner,returnFromSheet)){host.return_to_pause_entry(selected);return 0;}
    host.log(VISE_LOG_INFO,"Fun: sheet opened inside native pause");
    return 1;
}
int32_t VISE_CALL onPauseCommand(void*,vise_handle_t,const vise_pause_command_v1*){
    return pauseSheet.open()?1:0;
}
void doMenu(Clock now){
    if(active && fieldPage && menu.tab==Tab::Stop && !duty.stop.menuOpen){closePage();return;}
    if(duty.stop.windowRequested && !active){
        duty.stop.windowRequested=false;duty.stop.menuOpen=true;active=fieldPage=true;
        openSince=lastInput=now;menu.go(Tab::Stop);
        for(int k:{VK_RETURN,VK_ESCAPE,VK_UP,VK_DOWN,VK_BACK})prev[k]=pressed(k);
    }
    if(bag.takeOpen()&&!active){
        active=true;fieldPage=true;openSince=lastInput=now;bag.open(true);menu.go(Tab::Bag);
        for(int k:{VK_RETURN,VK_ESCAPE,VK_UP,VK_DOWN,VK_BACK})prev[k]=pressed(k);
    }
    if(!active)return;
    auto s=state(now);
    auto p=menu.tab==Tab::Bag?bag.render(now):menu.render(s);
    const char* buttons[]={p.primary,"Back","Previous","Next"};
    if(!page){
        if(ui.page_show(ui.ctx,p.heading,p.body,buttons,4,36,2,&page)!=VISE_OK||!page){
            if(now-openSince>2000){host.log(VISE_LOG_WARN,"Fun page unavailable");closePage();}return;
        }
        shown=p;host.log(VISE_LOG_INFO,"Fun page opened");
    }
    int32_t slot{};auto result=ui.page_poll(ui.ctx,page,&slot);
    if(result==VISE_ERR_NOT_FOUND){closePage();return;}
    const bool fg=focused();bool up=key(VK_UP),down=key(VK_DOWN),esc=key(VK_ESCAPE);
    if(now-lastInput>170){
        Input input=Input::None;
        if(slot==2||(fg&&esc))input=Input::Back;
        else if(slot==3||(fg&&up))input=Input::Prev;
        else if(slot==4||(fg&&down))input=Input::Next;
        else if(slot==1)input=Input::Select;
        if(input!=Input::None){
            lastInput=now;
            if(menu.tab!=Tab::Bag)apply(menu.input(input,s),now);
            else if(bag.input(input,ui,crew.api,now)){
                if(fieldPage)closePage();
                else{bag.close();menu.go(Tab::Home,5);}
            }
            if(!active)return;
        }
    }
    p=menu.tab==Tab::Bag?bag.render(now):menu.render(state(now));
    if(!strcmp(p.body,shown.body)&&!strcmp(p.heading,shown.heading)&&!strcmp(p.primary,shown.primary))return;
    buttons[0]=p.primary;
    if(ui.page_update_buttons(ui.ctx,page,p.heading,p.body,buttons,4)==VISE_OK)shown=p;
}
void VISE_CALL tick(void*,double){
    Clock now=GetTickCount64();
    // Pause routing and the sheet have their own input clock. World actions run only on a live script tick.
    if(pauseSheet.open()){++sheetTicks;return;}
    // Script sprites last one game frame, including frames between AI updates.
    if(!active&&!waitingForRespawn)duty.renderClock(crew.api,patrolClock,now);
    const bool fg=focused();
    const bool eligible=fg&&!active&&!waitingForRespawn;
    if(ui.available){
        syringes.frame(crew.api,ui,now,lastLivePed,!active&&!waitingForRespawn,eligible&&!bag.panel().open);
    }
    const bool j=key(funkeys::bag)&&eligible;
    static Clock trunkPolled{};
    const bool trunkEdge=key(funkeys::trunk);
    const bool extra=trunkEdge&&eligible&&!waitForWorldClock&&now-trunkPolled<500&&
        (bag.panel().open||bag.trunkHint())&&!funkeys::phone(now);
    trunkPolled=now;
    Input nav=Input::None;
    if(!active){
        const bool up=key(VK_UP),down=key(VK_DOWN),enter=key(VK_RETURN);
        if(eligible&&bag.panel().open){
            // The phone shortcut shares Up on keyboard. Mask just the phone action
            // while browsing, before throttling world updates. WASD and look remain live.
            crew.api.invoke_void(n::PAD::DISABLE_CONTROL_ACTION,0,vise::game::joaat32("INPUT_PHONE"),true);
            if(up!=down)nav=up?Input::Prev:Input::Next;
            else if(enter)nav=Input::Select;
        }
    }
    if(eligible&&ui.available){
        const auto police=duty.hint();
        wardrobeHud.draw(crew.api,ui,now,host,bag.panel(),police&&!bag.trunkHint()?funkeys::Hint{}:bag.hint(),crew.prompt,police,duty.on(),syringes.hint(),syringes.reticle(),bag.trunkNotice(now));
    }
    if(now<throttle&&!j&&nav==Input::None&&!extra)return;
    throttle=now+(active||!crew.idle()||duty.busy()?25:80);
    if(!ui.available && now>=snooze){snooze=now+1200;if(loadUi()){crew.setup(host,&ui);bag.setup(host,ui);duty.setup(host,&ui);drops.setup(host);syringes.setup(host,crew.api,ui);bag.useEquipment(syringes);}}
    if(!ui.available||!ui.page_show)return;
    if(now>=nextSetup){
        connect();
        if(!entry.id)host.register_pause_entry("Fun",onSelect,onPauseCommand,nullptr,&entry);
        if(phoneEnabled&&!contact){
            vise_gameui_phone_contact_opts_v1 o{};o.size=sizeof o;o.subtitle="Crew dispatch";o.arm_call=1;
            if(ui.phone_contact_callable_add(ui.ctx,0,"Hitman Crew",&o,&contact)==VISE_OK&&contact)
                host.log(VISE_LOG_INFO,"Fun: callable Hitman Crew registered");
        }
        nextSetup=now+2000;
    }
    if(!worldAvailable(now)){patrolWasCounting=false;return;}
    const bool patrolKey=j&&!bag.panel().open&&duty.on()&&
        (duty.hint()||crew.api.call<bool>(n::PED::IS_PED_IN_ANY_VEHICLE,crew.current(),false));
    bag.tick(ui,crew.api,now,active,key('B'),fg,duty.busy()&&!duty.on(),j&&!patrolKey,nav,extra);
    pollReply();doMenu(now);
    static Clock nextSnapshot{};
    if(now>=nextSnapshot){
        auto s=state(now);
        PauseSnapshot data;data.state=s;data.shift=s.dutyStatus;data.driver=s.driverInfo;data.feedback=s.feedback;
        data.bag=bag.pauseContents(crew.api,now);data.save=bag.saveId();pauseSheet.publish(std::move(data));nextSnapshot=now+220;
    }
    const auto gameTime=crew.api.call<uint32_t>(n::MISC::GET_GAME_TIMER);
    static uint32_t firstResumeTime{};
    if(checkResume.load())firstResumeTime=gameTime;
    if(waitForWorldClock && gameTime-firstResumeTime>=220)waitForWorldClock=false;
    PauseChoice choice{};
    if(!active && !waitForWorldClock && (!bus||bus[4]==bus[5]) && pauseSheet.next(choice)){
        if(choice.save!=bag.saveId())message("Save changed. Menu action discarded.");
        else if(choice.action==Action::OpenBag){
            bag.resumeChoice(choice.bagRow,choice.item,choice.save,ui,crew.api,now);
        }else apply(choice.action,now);
    }
    lastWorldMs=gameTime;
    if(checkResume.exchange(false)){
        char line[160]{};
        std::snprintf(line,sizeof line,"Fun: first gameplay tick after pause, wall elapsed %llums, game clock advanced %ums",
            (unsigned long long)(now-openedWall.load()),unsigned(gameTime-openedWorldMs.load()));
        host.log(VISE_LOG_INFO,line);
    }
    if(prevGameTime && !active)elapsedGameplay+=std::min<uint32_t>(gameTime-prevGameTime,250);
    const bool countShift=!active||fieldPage;
    const uint32_t patrolDelta=gameTime-prevPatrolTime;
    if(patrolWasCounting && countShift && patrolDelta<0x80000000u)patrolClock+=patrolDelta;
    prevPatrolTime=gameTime;patrolWasCounting=countShift;
    prevGameTime=gameTime;
    const bool uniformOn=duty.on();
    duty.tick(crew.api,crew.current(),patrolClock,active,patrolKey);
    if(uniformOn!=duty.on())bag.refit();
    if(drops.busy()&&!active)drops.tick(crew.api,ui,crew.current(),elapsedGameplay,crew.save());
    if(crew.available()&&!active)crew.observe(elapsedGameplay);
    if(callId && now>=callEnd){ui.phone_call_end(ui.ctx,callId);callId=0;}
    if(contact&&now>=nextPoll){
        nextPoll=now+110;
        vise_gameui_phone_contact_event_v1 ev{};ev.size=sizeof ev;
        if(ui.phone_contact_callable_poll(ui.ctx,contact,&ev)==VISE_OK &&
           (ev.kind==VISE_GAMEUI_PHONE_CONTACT_EVENT_CALL || ev.kind==VISE_GAMEUI_PHONE_CONTACT_EVENT_SELECT) &&
           (!handledAt || now-handledAt>4000 || (ev.call_id && ev.call_id!=handledCall))){
            handledAt=now;handledCall=ev.call_id;
            const auto response=crew.call(elapsedGameplay);crew.notice(response);
            if(ev.call_id){callId=ev.call_id;ui.phone_call_update(ui.ctx,callId,"Hitman Crew",response,0,0,VISE_GAMEUI_PHONE_CALL_CONNECTED);callEnd=now+3500;}
        }
    }
    bool pay=key(funkeys::crew)&&fg&&!active;
    if(!active)crew.tick(elapsedGameplay,pay);
    publishMusic();
}
}
VISE_PLUGIN_ENTRY(const vise_host_api_v1* api,vise_plugin_info_v1* info){
    auto status=vise::fill_info(info,"Fun",story::FunVersion,"Story Toolkit");
    if(status!=VISE_OK)return status;
    wchar_t trial[2]{};
    if(GetEnvironmentVariableW(L"GTAVI_TRIAL_DIR",trial,2))return VISE_OK;
    host=vise::Host(api);
    if(host.check()!=VISE_OK)return VISE_ERR_NOT_SUPPORTED;
    status=host.register_tick(tick,nullptr,&ticker);
    if(status==VISE_OK){
        const auto message=std::string("Fun ")+story::FunVersion+": story plugin ready";
        host.log(VISE_LOG_INFO,message.c_str());
    }
    return status;
}
VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* api){
    if(host.get()!=api)return;
    pauseSheet.shutdown();
    host.unregister_tick(ticker);
    if(entry.id)host.unregister_pause_entry(entry);

    if(contact&&ui.phone_contact_callable_remove)ui.phone_contact_callable_remove(ui.ctx,contact);
    if(page&&ui.page_close)ui.page_close(ui.ctx,page);

    if(ui.available)syringes.shutdown(crew.api);
    duty.shutdown(crew.api,!waitingForRespawn);
    if(ui.available)wardrobeHud.release(ui);
    if(ui.available&&!waitingForRespawn)drops.cancel(crew.api,ui);
    if(ui.available && !waitingForRespawn)bag.shutdown(ui,crew.api);
    if(!crew.idle() && !waitingForRespawn)crew.reset();
    if(bus){InterlockedExchange(bus+11,0);UnmapViewOfFile((const void*)bus);}
    if(mapping)CloseHandle(mapping);
}
