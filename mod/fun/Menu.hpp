#pragma once
#include <array>
#include <algorithm>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <vector>

namespace story {
using ClothingList=std::vector<std::pair<uint32_t,std::string>>;
struct PauseBag {
    std::vector<std::string> rows;
    std::string locationHelp;
    ClothingList packed;
    std::shared_ptr<const ClothingList> wardrobe;
    bool carried{},atWardrobe{},reading{};
};
enum class Tab { Home, Access, Story, Wallet, ConfirmCash, ConfirmLink, Phone, Equipment, ConfirmCancel, Bag, Duty, Stop };
enum class Input { None, Select, Back, Next, Prev };
enum class Action { None=0, Doors, OnHit, Scanner, Properties, Vehicles, Contacts, Cash, Link, Phone, Close, Hammer, Rifle, Knife, Ammo, Refill, Loadout, CancelCrew, OpenBag, StartDuty, ExtendDuty, EndDuty, Machete, Claw, Wortham, Sniper, Licence, Registration, Question, Warning, Citation, EndStop, DropSyringe, EquipSyringe };
struct Snapshot {
    bool online{}, waiting{}, phone{}, contact{}, knife{}, cancellable{};
    int flags{}, lineage{};
    unsigned syringes{}; bool syringeDrawn{};
    const char* feedback = "";
    const char* dutyStatus="Off duty";
    const char* driverInfo="";
    bool on(int n) const { return (flags & (1 << n)) != 0; }
};

struct Page {
    char heading[64]{}, body[256]{};
    const char* primary="Select";
    bool confirm{};
    void set(const char* title,const char* text) {
        std::snprintf(heading,sizeof heading,"%s",title);
        std::snprintf(body,sizeof body,"%s",text);
    }
};
class Menu {
public:
    Tab tab = Tab::Home;
    int cursor=0;
    std::array<int,12> lastRow{};
    int size() const {
        switch(tab){
            case Tab::Home:return 7;
            case Tab::Equipment:return 11;
            case Tab::Duty:return 3;
            case Tab::Stop:return 6;
            case Tab::Story: return 4;
            case Tab::Access:return 3;
            case Tab::Phone:return 2;
            default:return 1;
        }
    }
    void go(Tab t,int i=-1){
        lastRow[size_t(tab)]=cursor;tab=t;
        cursor=std::clamp(i<0?lastRow[size_t(t)]:i,0,size()-1);
    }
    bool tiles()const{
        return tab==Tab::Home||tab==Tab::Access||tab==Tab::Story||tab==Tab::Equipment||
               tab==Tab::Phone||tab==Tab::Duty||tab==Tab::Wallet;
    }
    const char* title()const{
        switch(tab){
            case Tab::Home:return "Fun";
            case Tab::Access:return "Doors & scanner";
            case Tab::Story:return "Story modules";
            case Tab::Phone:return "Phone";
            case Tab::Duty:return "Cop Mode";
            case Tab::Wallet:return "Wallet";
            case Tab::Equipment:return "Equipment";
            default:return "";
        }
    }
    const char* row(int i,const Snapshot& s)const{
        static constexpr const char* home[]={"Doors & scanner","Story modules","Wallet","Phone","Equipment","Clothing bag","Cop Mode"};
        static constexpr const char* access[]={"Force doors","Melee activation","WAiNK unlock"};
        static constexpr const char* story[]={"Properties","Vehicles","Contacts","Link active save"};
        static constexpr const char* equipment[]={"Place sledgehammer","Place Duke 556","Place hunting knife","Place machete","Place claw hammer","Place Wortham W-10","Place Fairview FF-SR","Place syringe","Equip syringe","999 ammo capacity","Refill all ammo"};
        static constexpr const char* duty[]={"Start shift","Add 10 minutes","End shift"};
        if(i<0||i>=size())return "";
        switch(tab){
            case Tab::Home:return home[i];
            case Tab::Access:return access[i];
            case Tab::Story:return story[i];
            case Tab::Equipment:return i==8&&s.syringeDrawn?"Put away syringe":equipment[i];
            case Tab::Duty:return duty[i];
            case Tab::Phone:return i?"Crew equipment":s.cancellable?"End current call":"Hitman Crew";
            case Tab::Wallet:return "Add $2,505";
            default:return "";
        }
    }
    const char* value(int i,const Snapshot& s)const{
        if(tab==Tab::Phone)return i?(s.knife?"Hunting knife":"Wortham W-10"):(s.cancellable?"In progress":!s.phone?"Off":s.contact?"On":"Connecting");
        if(tab==Tab::Access||(tab==Tab::Story&&i<3)||(tab==Tab::Equipment&&i==9)){
            int bit=tab==Tab::Equipment?6:tab==Tab::Access?i:3+i;
            return !s.online?"Offline":s.on(bit)?"On":"Off";
        }
        if(tab==Tab::Story&&i==3)return s.lineage==3?"Linked":s.lineage==2?"Unlinked":"Unavailable";
        if(tab==Tab::Equipment&&i==8)return s.syringeDrawn?"Equipped":s.syringes?"In inventory":"Empty";
        return "";
    }
    const char* detail(const Snapshot& s)const{
        if(s.feedback&&*s.feedback)return s.feedback;
        if(tab==Tab::Home){
            static constexpr const char* captions[]={"Door interactions and vehicle scanning","Properties, personal vehicles and contacts",
                "Cash for the active character","Crew contact and equipment","Ground pickups, loadout and ammunition",
                "Packed clothing, weapons and tools","Patrol shifts and traffic stops"};
            return captions[cursor];
        }
        if(tab==Tab::Equipment){
            if(cursor==7)return "Place a syringe nearby. Press E to collect it.";
            if(cursor==8)return "R to use up close. Hold RMB and click LMB to throw.";
            if(cursor<7)return "Place a pickup near Jason when you return to play.";
        }
        if(tab==Tab::Duty)return s.dutyStatus;
        if(tab==Tab::Phone&&!cursor)return "Available in Jason's phone contacts.";
        if(tab==Tab::Wallet)return "Add cash to the active character.";
        return s.waiting?"Applying change...":"";
    }
    Action input(Input key,const Snapshot& s){
        using A = Action;
        if(key==Input::Next||key==Input::Prev){
            cursor=(cursor+(key==Input::Prev?size()-1:1))%size();return A::None;
        }
        if(key==Input::Back){
            switch(tab){
                case Tab::Home:return A::Close;
                case Tab::Bag:go(Tab::Home,5);break;
                case Tab::ConfirmCash:go(Tab::Wallet);break;
                case Tab::ConfirmLink:go(Tab::Story,3);break;
                case Tab::ConfirmCancel:go(Tab::Phone);break;
                case Tab::Access:go(Tab::Home,0);break;
                case Tab::Story:go(Tab::Home,1);break;
                case Tab::Wallet:go(Tab::Home,2);break;
                case Tab::Phone:go(Tab::Home,3);break;
                case Tab::Equipment:go(Tab::Home,4);break;
                case Tab::Duty:go(Tab::Home,6);break;
                case Tab::Stop:return A::Close;
            }
        }
        if(key!=Input::Select)return A::None;
        if(tab==Tab::Home){
            static constexpr Tab places[]={Tab::Access,Tab::Story,Tab::Wallet,Tab::Phone,Tab::Equipment};
            if(cursor==5){go(Tab::Bag);return A::OpenBag;}
            if(cursor==6){go(Tab::Duty);return A::None;}
            go(places[cursor]);return A::None;
        }
        if(tab==Tab::ConfirmCancel){go(Tab::Phone);return A::CancelCrew;}
        if(tab==Tab::Phone){
            if(!cursor && s.cancellable){go(Tab::ConfirmCancel);return A::None;}
            return cursor?A::Loadout:A::Phone;
        }
        if(tab==Tab::Duty)return A(int(A::StartDuty)+cursor);
        if(tab==Tab::Stop)return A(int(A::Licence)+cursor);
        if(tab==Tab::Equipment&&cursor>=3&&cursor<=6)return A(int(A::Machete)+cursor-3);
        if(tab==Tab::Equipment&&cursor==7)return A::DropSyringe;
        if(tab==Tab::Equipment&&cursor==8)return A::EquipSyringe;
        if(!s.online||s.waiting)return A::None;
        switch(tab){
            case Tab::Access:return A(1+cursor);
            case Tab::Equipment:return cursor<3?A(int(A::Hammer)+cursor):cursor==9?A::Ammo:A::Refill;
            case Tab::Story:
                if(cursor<3)return A(4+cursor);
                if(s.lineage==2)go(Tab::ConfirmLink);
                break;
            case Tab::Wallet:go(Tab::ConfirmCash);break;
            case Tab::ConfirmCash:go(Tab::Wallet);return A::Cash;
            case Tab::ConfirmLink:go(Tab::Story,3);return s.lineage==2 ? A::Link : A::None;
            default:break;
        }
        return A::None;
    }
    Page render(const Snapshot& s)const{
        Page p;
        const char* footer = !s.online ? "Waiting for DoorBreach" : s.waiting ? "Applying..." : s.feedback;
        if(tab==Tab::ConfirmLink||tab==Tab::ConfirmCash){
            p.confirm=true; p.primary="Confirm";
            if(tab==Tab::ConfirmCash)p.set("Add $2,505?","This adds cash to the current character when gameplay resumes.");
            else p.set("Link this save?","Link the current story save to the property, vehicle and contacts database.");
            return p;
        }
        if(tab==Tab::ConfirmCancel){
            p.primary="Confirm";p.confirm=true;p.set("End crew call?","Dismiss the crew and end this call without payment.");return p;
        }
        if(tab==Tab::Wallet){
            p.primary="Add cash";
            p.set("Fun  /  Wallet","Add $2,505 to the active character.");
            std::snprintf(p.body,sizeof p.body,"Add $2,505 to the active character.\n\n%s",footer);
            return p;
        }
        if(tab==Tab::Phone){
            p.primary=cursor?"Change":s.cancellable?"End call":"Toggle";
            p.set("Fun  /  Phone","Hitman Crew");
            std::snprintf(p.body,sizeof p.body,"%s Hitman Crew     %s\n%s Crew equipment     %s\n\n%s",
                cursor?" ":">",s.cancellable?"End current call":!s.phone?"Off":s.contact?"On":"Connecting",cursor?">":" ",s.knife?"Hunting knife":"Wortham W-10",
                s.feedback[0]?s.feedback:"Call from Contacts. Bring $10,000 cash. Press G when the crew arrives.");
            return p;
        }
        if(tab==Tab::Equipment||tab==Tab::Duty||tab==Tab::Stop){
            const char* duty[]={"Start","Add Another 10 Mins","End Cop Mode"};
            const char* traffic[]={"Request Driver's License","Request Vehicle Registration","Ask Questions","Issue Warning","Issue Citation","End Traffic Stop"};
            auto rows=tab==Tab::Duty?duty:traffic;
            const char* title=tab==Tab::Duty?"Cop Mode":tab==Tab::Stop?"Traffic Stop":"Equipment";
            std::snprintf(p.heading,sizeof p.heading,"%s    %d / %d",title,cursor+1,size());
            size_t used=0;
            int first=tab==Tab::Equipment?std::max(0,cursor-4):0;
            for(int i=first;i<size()&&i<first+(tab==Tab::Stop?6:5);++i){
                int k=std::snprintf(p.body+used,sizeof p.body-used,"%s  %s%s\n",i==cursor?">":" ",tab==Tab::Equipment?row(i,s):rows[i],
                    tab==Tab::Equipment&&i==9?(s.on(6)?"   On":"   Off"):"");
                if(k<0||size_t(k)>=sizeof p.body-used)break;
                used+=size_t(k);
            }
            const char* sub=tab==Tab::Duty?s.dutyStatus:tab==Tab::Stop?s.driverInfo:footer;
            std::snprintf(p.body+used,sizeof p.body-used,"\n%s",sub);
            return p;
        }
        const char* home[]={"Doors & scanner","Story modules","Wallet","Phone","Equipment","Clothing bag","Cop Mode"};
        const char* access[]={"Force doors  [F]","Melee activation","WAiNK unlock  [U]"};
        const char* story[]={"Properties","Vehicles","Contacts","Link active save"};
        const char* titles[]={"Fun","Fun  /  Doors & scanner","Fun  /  Story modules"};
        const bool atHome=tab==Tab::Home, accessPage=tab==Tab::Access;
        const auto* list=atHome?home:accessPage?access:story;
        std::snprintf(p.heading,sizeof p.heading,"%s    %d / %d",titles[int(tab)],cursor+1,size());
        int written=0;
        for(int i=0;i<size();++i){
            const auto* label = atHome ? "" : i==3 ? (s.lineage==3?"Linked":s.lineage==2?"Unlinked":"Unavailable")
                : !s.online?"--":s.on(i+(accessPage?0:3))?"On":"Off";
            written+=std::snprintf(p.body+written,sizeof(p.body)-written,"%s  %s     %s\n",cursor==i?">":" ",list[i],label);
        }
        std::snprintf(p.body+written,sizeof(p.body)-written,"\n%s",*footer?footer:"Up / Down to navigate");
        p.primary=atHome?"Open":!accessPage && cursor==3?"Link":"Toggle";
        return p;
    }
};
}
