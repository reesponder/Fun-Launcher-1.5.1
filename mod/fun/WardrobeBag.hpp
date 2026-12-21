#pragma once
#include "BagClothes.hpp"
#include "BagWorld.hpp"
#include "BagPurchases.hpp"
#include "FunHud.hpp"
#include "BagPocket.hpp"

namespace story {
class WardrobeBag {
    enum Location : uint32_t { Available, Carried, Trunk, Home };
    enum class View { Main, Pack, Wear, Unpack, Recent, ConfirmRecovery };
    struct Record {
        uint32_t magic=0x47414257u,version=1,location=Available,token=0,count=0;
        std::array<uint32_t,12> items{};
    };
    static_assert(sizeof(Record)==68);
    static constexpr char Key[]="fun_wardrobe_bag";
    Record saved{};
    vise::Host logger{nullptr};
    BagClothes clothes;
    BagPurchases purchases;
    BagPocket pocket;
    uint32_t offered{};
    BagWorld world;
    Handle player{};
    View view=View::Main;
    bool initialized{},readable{},isJason{},pendingPage{},worldPage{};
    uint64_t generation{};
    Clock nextRead{},nextWorld{},nextCheck{},noticeUntil{};
    bool changingOutfit{};
    uint32_t readIndex{},readCount{};
    size_t cursor{};
    std::vector<uint32_t> owned;
    std::string status;
    bool visiting{},scanning{};
    static bool valid(const Record& value) {
        if(value.magic!=Record{}.magic||value.version!=1||value.location>Home||
           value.count>value.items.size()||bool(value.token)!=(value.location==Trunk))return false;
        for(unsigned i=0;i<value.count;++i){
            if(!value.items[i]||std::find(value.items.begin(),value.items.begin()+i,value.items[i])!=value.items.begin()+i)return false;
        }
        return true;
    }
    void say(const std::string& value,Clock now){status=value;noticeUntil=now+5500;messageAt=now+2200;logger.log(VISE_LOG_INFO,("Clothing bag: "+value).c_str());}
    void hide(UI&){contextLabel.clear();closeQuick();}
    void resetList(){
        owned.clear();readIndex=readCount=0;scanning=false;cursor=0;
    }
    void readSave(UI& ui,Clock now){
        nextRead=now+400;
        Record disk{};uint32_t size{};int present{};uint64_t gen{};
        bool ok=ui.save_data_get&&ui.save_data_set&&
            ui.save_data_get(ui.ctx,Key,&gen,reinterpret_cast<char*>(&disk),sizeof disk,&size,&present)==VISE_OK;
        if(!ok){readable=false;return;}
        if(!initialized||gen!=generation){
            // After a story reload the engine can recycle old entity handles.
            initialized=true;generation=gen;world.startGeneration(gen);clothes.cancel();purchases.reset();player={};
            hide(ui);resetList();view=View::Main;pendingPage=false;status.clear();nextWorld=0;
        }
        readable=present==0 || (present==1&&size==sizeof disk&&valid(disk));
        if(readable){saved=present==0?Record{}:disk;pocket.load(ui,gen);}
    }
    bool commit(UI& ui,const Record& updated,Clock now){
        if(!readable||!valid(updated)||
           ui.save_data_set(ui.ctx,Key,generation,reinterpret_cast<const char*>(&updated),sizeof updated)!=VISE_OK){
            nextRead=0;say("Save is loading or unavailable. Try again.",now);return false;
        }
        saved=updated;
        char line[120]{};
        std::snprintf(line,sizeof line,"Clothing bag: save %llu, location %u, %u/12",static_cast<unsigned long long>(generation),saved.location,saved.count);
        logger.log(VISE_LOG_INFO,line);return true;
    }
    bool accessible() const{return readable&&isJason&&saved.location==Carried;}
    bool packingSite() const{return world.shop||world.home;}
    bool contains(uint32_t hash) const{
        return std::find(saved.items.begin(),saved.items.begin()+saved.count,hash)!=saved.items.begin()+saved.count;
    }
    void startList(Inv& api,Clock now){
        resetList();
        if(!clothes.count||!clothes.get||!clothes.has){say("Wardrobe service unavailable.",now);return;}
        auto n=api.try_call<uint32_t>(clothes.count,0xC0000003u);
        if(!n||*n>4096){say("Wardrobe is still loading.",now);return;}
        readCount=*n;readIndex=*n;scanning=readIndex>0;
    }
    void stepList(Inv& api){
        // Reverse inventory order so the last purchases are encountered first.
        for(int i=0;i<16&&readIndex;++i){
            auto hash=api.call<uint32_t>(clothes.get,0xC0000003u,--readIndex);
            if(garment(hash)&&!contains(hash)&&std::find(owned.begin(),owned.end(),hash)==owned.end())owned.push_back(hash);
        }
        scanning=readIndex!=0;
    }
    size_t rows()const{
        if(view==View::ConfirmRecovery||view==View::Recent)return 1;
        if(view==View::Main)return saved.location==Carried?5:1;
        return view==View::Pack?owned.size():saved.count;
    }
    const char* actionLabel(size_t i)const{
        if(saved.location==Available||saved.location==Home)return "Pick up clothing bag";
        if(saved.location==Trunk)return world.home&&!world.openCar.valid()?"Recover at home":"Take from trunk";
        switch(i){
            case 0:return "Wear a packed item";
            case 1:return "Pack from wardrobe";
            case 2:return "Unpack an item";
            case 3:return "Put bag in trunk";
            default:return world.failed&&!world.home?"Retry bag appearance":"Leave bag at home";
        }
    }
    void main(size_t row=0){view=View::Main;cursor=row;owned.clear();scanning=false;}
    std::string contextLabel;
    Clock messageAt{};
    int lastSlot=-1;
    unsigned quickPage{};
    BagPanel quick;
    void closeQuick(){
        quick={};quickPage=0;lastSlot=-1;
    }
    void context(Inv& api,bool allow){
        contextLabel.clear();
        if(!allow||!isJason||!readable||visiting||quick.open)return;
        if(saved.location==Trunk){
            if(world.matches(api,world.openCar,saved.token))contextLabel="Take clothing bag";
            else if(world.home)contextLabel="Recover clothing bag";
        }else if(saved.location==Carried){
            contextLabel="Clothing bag";
        }else if((saved.location==Available&&packingSite())||(saved.location==Home&&world.home)){
            contextLabel="Pick up clothing bag";
        }
    }
    static std::string shortLabel(uint32_t hash){
        auto item=garment(hash);
        if(!item)return "Unavailable garment";
        std::string name=catalog::format_wardrobe_item_label(*item);
        if(name.starts_with("Item 0x"))name=catalog::kWardrobeCategories[item->category_idx].name;
        return name;
    }
    void refreshPanel(Clock now){
        if(!quick.open)return;
        quick.pocket={funkeys::pocket,quick.gear?"Clothes":"Pocket"};
        if(quick.gear){
            quick.size=3;quick.total=pocket.count();quick.selected=-1;
            for(unsigned i=0;i<3;++i)quick.labels[i]=pocket.name(i);
            quick.extra={funkeys::trunk,"Store"};
            quick.info=now<messageAt?status:"Select a slot to retrieve the item.";
            return;
        }
        if(saved.count<=9)quickPage=0;
        unsigned base=quickPage*9;
        quick.page=quickPage;quick.total=saved.count;
        quick.size=std::min<unsigned>(9,saved.count-base);
        for(unsigned i=0;i<quick.size;++i)quick.labels[i]=shortLabel(saved.items[base+i]);
        quick.selected=lastSlot>=int(base)&&lastSlot<int(base+quick.size)?lastSlot-int(base):-1;
        quick.extra={};
        if(world.openCar.valid())quick.extra={funkeys::trunk,"Stow"};
        else if(packingSite()||purchases.front(now))quick.extra={funkeys::trunk,"Pack"};
        quick.info=now<messageAt?status:"";
    }
    void quickInput(UI& ui,Inv& api,Clock now,bool allowed,bool toggle,int number,bool extra,bool side){
        if(!allowed){closeQuick();return;}
        if(toggle){
            if(quick.open){closeQuick();return;}
            if(saved.location==Trunk){
                if(world.matches(api,world.openCar,saved.token)){
                    transfer(ui,api,now);return;
                }
                if(world.home){main();view=View::ConfirmRecovery;pendingPage=worldPage=true;}
                return;
            }
            if(!accessible()){
                if((saved.location==Available&&packingSite())||(saved.location==Home&&world.home)){
                    auto next=saved;next.location=Carried;
                    if(commit(ui,next,now)){world.retry();nextWorld=0;say("Carrying clothing bag.",now);}
                }
                return;
            }
            quick.open=true;lastSlot=-1;quickPage=0;
            logger.log(VISE_LOG_INFO,"Clothing bag: quick list open");
            refreshPanel(now);return;
        }
        if(!quick.open)return;
        if(!accessible()){closeQuick();return;}
        if(side){
            quick.gear=!quick.gear;messageAt=0;
        }else if(quick.gear){
            if(extra||number>0){
                if(clothes.busy())say("Finish changing first.",now);
                else say(pocket.action(ui,api,player,extra?0:number,now),now);
            }
        }else if(pocket.busy()){
            if(extra||number>=0)say("Finishing the last transfer.",now);
        }else if(extra){
            world.sample(api,player,true);
            if(world.openCar.valid()){
                if(clothes.busy()){say("Finish changing first.",now);}
                else transfer(ui,api,now);
            }else if(auto fresh=purchases.front(now);fresh&&saved.count<12&&!contains(fresh)&&clothes.owned(api,fresh)){
                auto next=saved;next.items[next.count++]=fresh;
                if(commit(ui,next,now)){purchases.consume(fresh);say("Added to bag.",now);}
            }else if(packingSite()){
                closeQuick();main(1);pendingPage=worldPage=true;
                view=View::Pack;startList(api,now);return;
            }
        }else if(number==0&&saved.count>9){
            quickPage^=1u;
        }else if(number>0&&number<=9){
            const auto idx=9*quickPage+unsigned(number-1);
            if(idx<saved.count){
                if(!clothes.busy())lastSlot=int(idx);
                say(clothes.wear(api,player,saved.items[idx],now),now);
            }else say("Empty slot.",now);
        }
        refreshPanel(now);
    }
    void transfer(UI& ui,Inv& api,Clock now){
        if(!world.openCar.valid()){
            if(saved.location==Trunk&&world.home){view=View::ConfirmRecovery;cursor=0;}
            else say("Open a stationary car's trunk and stand behind it.",now);
            return;
        }
        auto next=saved;
        if(saved.location==Trunk){
            if(!world.matches(api,world.openCar,saved.token)){
                if(world.home){view=View::ConfirmRecovery;cursor=0;}else say("Your bag is in a different vehicle.",now);
                return;
            }
            next.location=Carried;next.token=0;
            uint32_t old=saved.token;
            if(commit(ui,next,now)){
                world.moved(api,player,world.openCar,false,now);world.untag(api,old);
                nextWorld=0;closeQuick();main();say("Clothing bag retrieved.",now);
            }
        }else{
            uint32_t token=uint32_t(now^(now>>32)^GetCurrentProcessId()^world.openCar.lo);
            next.token=(token&0x7fffffffu)|1u;next.location=Trunk;
            if(commit(ui,next,now)){
                world.tag(api,world.openCar,next.token);world.moved(api,player,world.openCar,true,now);
                nextWorld=0;closeQuick();main();say("Clothing bag stowed.",now);
            }
        }
    }
public:
    void setup(vise::Host host){
        logger=host;clothes.setup(host);world.setup(host);

        host.log(VISE_LOG_INFO,"Clothing bag: wardrobe and native carry ready");
    }
    const BagPanel& panel()const{return quick;}
    funkeys::Hint hint()const{return contextLabel.empty()?funkeys::Hint{}:funkeys::Hint{funkeys::bag,contextLabel.c_str()};}
    void tick(UI& ui,Inv& api,Clock now,bool menuActive,bool worldKey,bool focus,bool changing,bool toggle,int number,bool extra,bool side){
        if(changing!=changingOutfit){changingOutfit=changing;nextWorld=0;}
        if(!nextRead||now>=nextRead)readSave(ui,now);
        if(now>=nextWorld||toggle||extra||number>=0){
            nextWorld=now+(visiting?180:350);
            Handle h=api.call<Handle>(n::PLAYER::PLAYER_PED_ID);
            bool live=h.valid()&&api.call<bool>(n::ENTITY::DOES_ENTITY_EXIST,h)&&
                !api.call<bool>(n::ENTITY::IS_ENTITY_DEAD,h)&&
                !api.call<bool>(n::STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS);
            isJason=live&&api.call<uint32_t>(n::INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED,h)==0xC0000003u;
            if(h!=player){pocket.cancel();closeQuick();purchases.reset();clothes.finish(api);resetList();view=View::Main;player=h;}
            if(isJason&&readable){
                world.sample(api,h,saved.location==Carried||saved.location==Trunk);
                auto move=world.observe(api,h,saved.location,saved.token,now,changing);
                if(move==BagWorld::Movement::Stowed||move==BagWorld::Movement::Taken){
                    auto before=saved.location;
                    transfer(ui,api,now);
                    if(before==saved.location)move=BagWorld::Movement::Wait;
                }
                if(move!=BagWorld::Movement::Wait)world.update(api,h,saved.location,saved.token,now,changing);
                if(world.preparing()||world.openCar.valid()||move==BagWorld::Movement::Wait)nextWorld=now+110;
            }else if(!isJason){
                world.home=world.shop=false;world.openCar={};
                if(live&&readable&&saved.location==Trunk)world.update(api,{},Trunk,saved.token,now);
                else world.update(api,{},Available,0,now);
            }
        }
        bool roam=isJason&&readable&&!api.call<bool>(0x5729033625EDA6F2ULL)&&!menuActive&&focus;
        bool worldInput=roam&&BagWorld::onFoot(api,player)&&!api.call<bool>(0x7D0DA88AD501AD08ULL,player,false);
        if(accessible())purchases.tick(api,clothes,now);else purchases.reset();
        if(worldKey&&worldInput){
            pendingPage=true;worldPage=true;main();
            auto fresh=purchases.front(now);
            if(fresh&&saved.count<12&&!contains(fresh)){offered=fresh;view=View::Recent;}
        }
        if(readable&&isJason&&pocket.busy()){
            if(auto msg=pocket.poll(ui,api,player,now))say(msg,now);
        }
        quickInput(ui,api,now,worldInput&&!pendingPage&&!changing,toggle,number,extra,side);
        context(api,worldInput&&!pendingPage&&!changing);
        if(visiting&&view==View::Pack&&isJason&&readable&&now>=nextCheck){
            nextCheck=now+50;
            if(!packingSite()||!accessible()){main();say("Wardrobe is out of reach.",now);}
            else {
                if(scanning)stepList(api);
                else if(clothes.count && api.call<uint32_t>(clothes.count,0xC0000003u)!=readCount)startList(api,now);
            }
        }
        if(isJason&&readable&&clothes.busy()){
            int32_t mission=1;
            bool free=ui.mission_flag_get&&ui.mission_flag_get(ui.ctx,&mission)==VISE_OK&&mission==0;
            if(auto msg=clothes.poll(api,player,free,now))say(msg,now);
        }
    }
    bool takeOpen(){bool open=pendingPage;pendingPage=false;return open;}
    void suspend(UI& ui){close();hide(ui);}
    void resumeAfterRespawn(UI& ui,Inv& api,Clock now){
        // Check the save before releasing any pending outfit request from the old world.
        readSave(ui,now);
        if(readable)clothes.finish(api);else clothes.cancel();
        close();hide(ui);resetList();purchases.reset();player={};isJason=false;
        world.resumeAfterRespawn();nextWorld=0;
    }
    void open(bool fromWorld){
        closeQuick();visiting=true;worldPage=fromWorld;if(!fromWorld)main();
        char line[128]{};
        std::snprintf(line,sizeof line,"Clothing bag: open, Jason=%d save=%d home=%d store=%d trunk=%d items=%u",
                      int(isJason),int(readable),int(world.home),int(world.shop),int(world.openCar.valid()),saved.count);
        logger.log(VISE_LOG_INFO,line);
    }
    bool fromWorld()const{return worldPage;}
    void close(){closeQuick();visiting=false;worldPage=false;pendingPage=false;main();}
    bool input(Input input,UI& ui,Inv& api,Clock now){
        if(input==Input::Back){
            if(view==View::Main)return true;
            auto was=view;main(was==View::Pack?1:was==View::Unpack?2:0);return false;
        }
        size_t count=rows();
        if(input==Input::Next||input==Input::Prev){
            if(count)cursor=(cursor+(input==Input::Next?1:count-1))%count;
            return false;
        }
        if(input!=Input::Select)return false;
        auto h=api.call<Handle>(n::PLAYER::PLAYER_PED_ID);
        readSave(ui,now);
        if(!readable||!isJason||!player.valid()||h!=player||
           api.call<uint32_t>(n::INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED,h)!=0xC0000003u)return false;
        if(!BagWorld::onFoot(api,h)||api.call<bool>(0x5729033625EDA6F2ULL)){
            say("Use the bag on foot during gameplay.",now);return false;
        }
        world.sample(api,h,true);
        Record next=saved;
        if(view==View::Recent){
            if(accessible()&&saved.count<12&&offered==purchases.front(now)&&!contains(offered)&&clothes.owned(api,offered)){
                next.items[next.count++]=offered;
                if(commit(ui,next,now)){purchases.consume(offered);main();say("Added to bag.",now);}
            }else{main();say("The wardrobe offer is no longer available.",now);}
            return false;
        }
        if(view==View::ConfirmRecovery){
            if(world.home&&saved.location==Trunk){
                uint32_t old=saved.token;next.location=Carried;next.token=0;
                if(commit(ui,next,now)){world.untag(api,old);world.retry();say("Bag and clothing recovered.",now);main();}
            }else{main();say("Return to Jason's home to recover the bag.",now);}
            return false;
        }
        if(view==View::Main){
            if(saved.location==Home&&!world.home){say("Pick up your bag at Jason\x27s home.",now);return false;}
            if(saved.location==Available||saved.location==Home){next.location=Carried;if(commit(ui,next,now)){world.retry();main();say("Carrying clothing bag.",now);}return false;}
            if(saved.location==Trunk||cursor==3){transfer(ui,api,now);return false;}
            if(cursor==4){
                if(world.failed&&!world.home){world.retry();say("Checking the bag model.",now);}
                else if(!world.home)say("Return to Jason's home to put the bag away.",now);
                else {next.location=Home;if(commit(ui,next,now)){main();say("Bag left at home.",now);}}
                return false;
            }
            if(cursor==1 && !packingSite()){say("Visit a clothing shop or Jason's wardrobe.",now);return false;}
            if(cursor==1 && saved.count==12){say("Bag is full. Unpack an item first.",now);return false;}
            if(cursor!=1 && !saved.count){say("No clothing packed yet.",now);return false;}
            view=cursor==1?View::Pack:cursor==2?View::Unpack:View::Wear;cursor=0;
            if(view==View::Pack)startList(api,now);
            return false;
        }
        if(!accessible()||!count||cursor>=count)return false;
        if(view==View::Pack){
            if(!packingSite() || cursor>=owned.size())return false;
            auto hash=owned[cursor];
            if(saved.count>=12){say("Bag is full.",now);return false;}
            if(!clothes.owned(api,hash)||contains(hash)){say("Item unavailable.",now);startList(api,now);return false;}
            next.items[next.count++]=hash;
            if(commit(ui,next,now)){
                purchases.consume(hash);
                owned.erase(owned.begin()+cursor);cursor=owned.empty()?0:std::min(cursor,owned.size()-1);
                say("Added to bag.",now);if(saved.count==12)main();
            }
        }else if(cursor<saved.count){
            auto hash=saved.items[cursor];
            if(view==View::Wear)say(clothes.wear(api,player,hash,now),now);
            if(view==View::Unpack){
                std::move(next.items.begin()+cursor+1,next.items.begin()+next.count,next.items.begin()+cursor);
                next.items[--next.count]=0;
                if(commit(ui,next,now)){say("Unpacked. Item remains in your wardrobe.",now);if(!saved.count)main();else cursor=std::min(cursor,size_t(saved.count-1));}
            }
        }
        return false;
    }
    Page render(Clock now)const{
        Page p;
        std::snprintf(p.heading,sizeof p.heading,"Clothing bag    %u / 12",saved.count);
        if(!isJason||!readable){p.primary="Select";p.set("Clothing bag",!isJason?"Switch to Jason to use his clothing bag.":"Waiting for story save data. If the mod was loaded mid-session, reload this save.");return p;}
        bool feedback=now<noticeUntil&&!status.empty();
        const char* state=saved.location==Available?"Ready to pick up":saved.location==Home?"At Jason\x27s home":saved.location==Trunk?"Stored in vehicle":
            world.visible?"Carried":world.busy?"Carried (in use)":world.failed?"Carried (model unavailable)":"Equipping bag";
        if(view==View::Recent){
            p.primary="Pack";auto item=garment(offered);
            std::snprintf(p.body,sizeof p.body,"Recently added to wardrobe\n%s\n\nBag  %u / 12",
                          item?catalog::format_wardrobe_item_label(*item).c_str():"Garment",saved.count);
            return p;
        }
        if(view==View::ConfirmRecovery){
            p.primary="Recover";p.set("Recover clothing bag?","Move the bag and all packed clothing from the stored vehicle to Jason.");return p;
        }
        if(view==View::Main){
            p.primary="Select";
            std::string body=state;
            for(size_t i=0;i<rows();++i){body+=i==cursor?"\n>  ":"\n    ";body+=actionLabel(i);}
            if(feedback){body+="\n";body+=status;}
            std::snprintf(p.body,sizeof p.body,"%s",body.c_str());return p;
        }
        const size_t count=rows();
        const char* verb=view==View::Pack?"Pack":view==View::Wear?"Wear":"Unpack";
        p.primary=verb;
        std::snprintf(p.heading,sizeof p.heading,"%s clothing    %zu / %zu",verb,count?cursor+1:0,count);
        const uint32_t id=cursor<count?(view==View::Pack?owned[cursor]:saved.items[cursor]):0;
        auto item=garment(id);
        const std::string name=item?catalog::format_wardrobe_item_label(*item):id?"Unknown garment":
            scanning?"Reading wardrobe...":"No eligible items.";
        std::snprintf(p.body,sizeof p.body,"%s\n%s\n\nBag  %u / 12%s%s",item?catalog::kWardrobeCategories[item->category_idx].name:"",name.c_str(),saved.count,feedback?"\n":"",feedback?status.c_str():"");
        return p;
    }
    void refit(){world.refit();nextWorld=0;}
    void shutdown(UI& ui,Inv& api){hide(ui);clothes.finish(api);world.handoff(api);}
};
}

