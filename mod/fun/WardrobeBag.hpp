#pragma once
#include "BagClothes.hpp"
#include "BagWorld.hpp"
#include "BagPurchases.hpp"
#include "FunHud.hpp"
#include "BagPocket.hpp"
#include "SyringeKit.hpp"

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
    SyringeKit* kit{};
    uint32_t offered{};
    BagWorld world;
    struct Transfer { Handle car{}; uint32_t token{}; bool stow{}; Clock until{}; } transferInFlight;
    Handle hintedTrunk{},panelTrunk{};
    uint32_t hintedLocation{};
    const char* transferResult{};
    Clock resultUntil{};
    Handle player{};
    View view=View::Main;
    bool initialized{},readable{},isJason{},pendingPage{},worldPage{},equipOnSpawn{};
    uint64_t generation{};
    Clock nextRead{},nextWorld{},nextCheck{},noticeUntil{};
    bool changingOutfit{};
    uint32_t readIndex{},readCount{};
    size_t cursor{};
    std::vector<uint32_t> owned;
    std::shared_ptr<const ClothingList> pauseWardrobe;
    ClothingList pauseScan;
    uint32_t pauseRemaining{},pauseTotal{};
    uint64_t pauseGeneration{};
    Clock pauseRefresh{};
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
    void hide(UI&){contextLabel.clear();hintedTrunk={};transferResult=nullptr;closeQuick();}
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
            initialized=true;generation=gen;equipOnSpawn=true;transferInFlight={};world.startGeneration(gen);clothes.cancel();purchases.reset();player={};
            hide(ui);resetList();view=View::Main;pendingPage=false;status.clear();nextWorld=0;
        }
        readable=present==0 || (present==1&&size==sizeof disk&&valid(disk));
        if(readable)saved=present==0?Record{}:disk;
        pocket.load(ui,gen);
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
    // A trunk marker identifies a vehicle instance in the old world. The
    // wardrobe belongs to the save even if that instance never streams again.
    bool equipForSpawn(UI& ui,Inv& api,Clock now){
        if(!equipOnSpawn)return true;
        if(!readable||!isJason)return false;
        if(saved.location!=Carried){
            const auto trunkToken=saved.token;
            auto next=saved;
            next.location=Carried;next.token=0;
            if(!commit(ui,next,now))return false;
            if(trunkToken)world.untag(api,trunkToken);
            world.resumeAfterRespawn();
            logger.log(VISE_LOG_INFO,"Clothing bag: equipped on spawn with saved contents");
        }
        equipOnSpawn=false;
        return true;
    }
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
        if(view==View::Main)return saved.location==Carried?4:1;
        return view==View::Pack?owned.size():saved.count;
    }
    const char* actionLabel(size_t i)const{
        if(saved.location==Available||saved.location==Home)return "Pick up clothing bag";
        if(saved.location==Trunk)return world.home?"Recover at home":"Bag is in the vehicle";
        switch(i){
            case 0:return "Wear or remove a packed item";
            case 1:return "Pack from wardrobe";
            case 2:return "Unpack an item";
            default:return world.failed&&!world.home?"Retry bag appearance":"Leave bag at home";
        }
    }
    void main(size_t row=0){view=View::Main;cursor=row;owned.clear();scanning=false;}
    std::string contextLabel;
    Clock messageAt{};
    int selected{},top{};
    enum class Extra {None,Store,Trunk,Pack};
    Extra shownExtra=Extra::None;
    Clock nextPanel{},nextLook{};
    bool outfitKnown{};
    std::vector<uint32_t> worn;
    BagPanel quick;
    void closeQuick(){
        quick={};selected=top=0;nextPanel=nextLook=0;shownExtra=Extra::None;panelTrunk={};worn.clear();
    }
    void context(Inv& api,bool allow){
        contextLabel.clear();hintedTrunk={};
        if(!allow||!isJason||!readable||visiting||quick.open)return;
        if(transferInFlight.car.valid())return;
        if(canUseTrunk(api)){
            hintedTrunk=world.openCar;hintedLocation=saved.location;
            contextLabel=saved.location==Carried?"Stow clothing bag":"Take clothing bag";
        }else if(saved.location==Trunk){
            if(world.home)contextLabel="Recover clothing bag";
        }else if(saved.location==Carried){
            contextLabel="Clothing bag";
        }else if((saved.location==Available&&packingSite())||(saved.location==Home&&world.home)){
            contextLabel="Pick up clothing bag";
        }
    }
    bool canUseTrunk(Inv& api)const{
        if(!world.openCar.valid()||clothes.busy()||pocket.busy()||transferInFlight.car.valid())return false;
        return (saved.location==Carried&&world.visible&&!world.busy) ||
               (saved.location==Trunk&&world.matches(api,world.openCar,saved.token));
    }
    static std::string shortLabel(uint32_t hash){
        auto item=garment(hash);
        if(!item)return "Unavailable garment";
        std::string name=catalog::format_wardrobe_item_label(*item);
        if(name.starts_with("Item 0x"))name=catalog::kWardrobeCategories[item->category_idx].name;
        return name;
    }
    int itemCount()const{
        int count=int(saved.count);
        for(int i=0;i<4;++i)if(pocket.occupied(i))++count;
        return count+(kit&&kit->count()?1:0);
    }
    bool syringeRow(int row)const{return kit&&kit->count()&&row==itemCount()-1;}
    int pocketAt(int row)const{
        row-=int(saved.count);
        for(int i=0;i<4&&row>=0;++i)if(pocket.occupied(i)&&row--==0)return i;
        return -1;
    }
    bool wearing(uint32_t hash)const{return std::find(worn.begin(),worn.end(),hash)!=worn.end();}
    Extra contextExtra(const BagPocket::Offer& offer,Clock now)const{
        if(clothes.busy()||pocket.busy())return Extra::None;
        if(offer.holding)return offer.slot>=0?Extra::Store:Extra::None;
        if(world.openCar.valid()&&world.visible&&!world.busy)return Extra::Trunk;
        if(packingSite()||purchases.front(now))return Extra::Pack;
        return Extra::None;
    }
    void refreshPanel(Inv& api,Clock now){
        if(!quick.open)return;
        if(now>=nextLook&&!clothes.busy()){
            outfitKnown=clothes.snapshot(api,player,worn);nextLook=now+2000;
        }
        nextPanel=now+300;
        const int rows=itemCount();
        selected=std::clamp(selected,0,std::max(0,rows-1));
        const int visible=std::min(rows,int(quick.labels.size()));
        top=visible?std::clamp(top,std::max(0,selected-visible+1),std::min(selected,rows-visible)):0;
        quick.size=unsigned(visible);quick.selected=rows?selected-top:-1;
        quick.position=rows?selected+1:0;quick.rows=rows;
        int melee=0;for(int i=0;i<3;++i)if(pocket.occupied(i))++melee;
        quick.capacity="Clothes "+std::to_string(saved.count)+"/12    Melee "+std::to_string(melee)+"/3    Firearm "+(pocket.occupied(3)?"1/1":"0/1");
        for(int i=0;i<visible;++i){
            const int row=top+i;
            if(row<int(saved.count)){
                const auto hash=saved.items[row];
                quick.labels[i]=shortLabel(hash)+(wearing(hash)?"  (worn)":"");
            }else if(syringeRow(row)){
                quick.labels[i]="Syringe  x"+std::to_string(kit->count())+(kit->drawn()?"  (equipped)":"");
            }else{
                const int slot=pocketAt(row);
                quick.labels[i]=std::string(slot==3?"Firearm   ":"Melee   ")+pocket.name(slot);
            }
        }
        quick.verb=selected<int(saved.count)?(!outfitKnown?"Change":wearing(saved.items[selected])?"Take off":"Wear"):"Retrieve";
        if(syringeRow(selected))quick.verb=kit->drawn()?"Put away":"Equip";
        auto offer=pocket.offer(api,player);
        shownExtra=contextExtra(offer,now);quick.extra={};
        panelTrunk=shownExtra==Extra::Trunk?world.openCar:Handle{};
        if(shownExtra==Extra::Store)quick.extra={funkeys::trunk,"Store held weapon"};
        if(shownExtra==Extra::Trunk)quick.extra={funkeys::trunk,"Stow bag in trunk"};
        if(shownExtra==Extra::Pack)quick.extra={funkeys::trunk,"Pack clothes"};
        quick.info=now<messageAt?status:offer.reason;
    }
    void quickInput(UI& ui,Inv& api,Clock now,bool allowed,bool toggle,Input nav,bool extra){
        if(!allowed){closeQuick();return;}
        if(transferInFlight.car.valid())return;
        if(extra&&!quick.open){
            if(hintedTrunk.valid()&&world.openCar==hintedTrunk&&hintedLocation==saved.location&&canUseTrunk(api))
                beginTransfer(api,now);
            return;
        }
        if(toggle){
            if(quick.open){closeQuick();return;}
            if(saved.location==Trunk){
                if(world.matches(api,world.openCar,saved.token)){
                    if(hintedTrunk==world.openCar&&hintedLocation==Trunk&&canUseTrunk(api))beginTransfer(api,now);
                    return;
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
            quick.open=true;selected=top=0;nextLook=0;
            logger.log(VISE_LOG_INFO,"Clothing bag: quick list open");
            refreshPanel(api,now);return;
        }
        if(!quick.open)return;
        if(!accessible()){closeQuick();return;}
        const int rows=itemCount();
        if(rows&&(nav==Input::Next||nav==Input::Prev))
            selected=(selected+(nav==Input::Next?1:rows-1))%rows;
        if(extra){
            world.sample(api,player,true);
            const auto offer=pocket.offer(api,player);
            const auto current=contextExtra(offer,now);
            // Do not execute a different T action if the hand or trunk changed since the last frame.
            if(current!=shownExtra){refreshPanel(api,now);return;}
            if(current==Extra::Store)say(pocket.store(ui,api,player,now),now);
            else if(current==Extra::Trunk&&world.openCar==panelTrunk&&canUseTrunk(api))beginTransfer(api,now);
            else if(current==Extra::Pack){
                auto fresh=purchases.front(now);
                if(fresh&&saved.count<12&&!contains(fresh)&&clothes.owned(api,fresh)){
                    auto next=saved;next.items[next.count++]=fresh;
                    if(commit(ui,next,now)){purchases.consume(fresh);say("Added to bag.",now);}
                }else if(packingSite()){
                    closeQuick();main(1);pendingPage=worldPage=true;
                    view=View::Pack;startList(api,now);return;
                }
            }
        }else if(nav==Input::Select&&selected<rows){
            if(clothes.busy()||pocket.busy())say("Finish the current change first.",now);
            else if(selected<int(saved.count))say(clothes.toggle(api,player,saved.items[selected],now),now);
            else if(syringeRow(selected))say(kit->toggle(api,player,now),now);
            else say(pocket.retrieve(ui,api,player,pocketAt(selected),now),now);
        }
        if(extra||nav!=Input::None||now>=nextPanel)refreshPanel(api,now);
    }
    void beginTransfer(Inv& api,Clock now){
        const auto car=world.openCar;
        const bool stow=saved.location==Carried;
        uint32_t token=saved.token;
        if(stow){
            token=(uint32_t(now^(now>>32)^GetCurrentProcessId()^car.lo)&0x7fffffffu)|1u;
            world.tag(api,car,token);
        }
        transferInFlight={car,token,stow,now+12000};
        world.moved(api,player,car,stow,now);
        closeQuick();main();hintedTrunk={};contextLabel.clear();nextWorld=0;
    }
    void cancelTransfer(Inv& api){
        if(transferInFlight.stow)world.untag(api,transferInFlight.token);
        transferInFlight={};world.retry();nextWorld=0;
    }
    void advanceTransfer(UI& ui,Inv& api,Clock now,bool changing){
        const auto job=transferInFlight;
        const auto destination=job.stow?Trunk:Carried;
        const bool confirmed=job.stow?world.attachedInTrunk(api,job.car):world.onJason(api,player);
        if(confirmed&&world.matches(api,job.car,job.token)){
            auto next=saved;next.location=destination;next.token=job.stow?job.token:0;
            if(commit(ui,next,now)){
                if(!job.stow)world.untag(api,job.token);
                transferInFlight={};nextWorld=0;
                transferResult=job.stow?"Clothing bag stowed.":"Clothing bag retrieved.";
                resultUntil=now+1800;say(transferResult,now);return;
            }
        }else if(now<job.until&&!changing&&world.openCar==job.car&&world.matches(api,job.car,job.token)){
            world.update(api,player,destination,job.token,now,false,job.stow);nextWorld=now+110;return;
        }
        cancelTransfer(api);transferResult="Bag transfer interrupted.";
        resultUntil=now+2400;say(transferResult,now);
    }
public:
    uint64_t saveId()const{return readable?generation:0;}
    PauseBag pauseContents(Inv& api,Clock now){
        PauseBag data;
        if(!isJason||!readable)return data;
        data.carried=saved.location==Carried;data.atWardrobe=packingSite();
        if(data.carried)for(size_t i=0;i<3;++i)data.rows.emplace_back(actionLabel(i));
        else data.locationHelp=saved.location==Trunk?"Open the vehicle's trunk and press T to take the bag.":
            "Pick up the bag on foot at Jason's wardrobe.";
        for(unsigned i=0;i<saved.count;++i)if(auto g=garment(saved.items[i]))
            data.packed.emplace_back(saved.items[i],catalog::format_wardrobe_item_label(*g));
        if(!data.carried||!data.atWardrobe||!clothes.get||!clothes.count){
            pauseRefresh=0;pauseRemaining=0;pauseWardrobe.reset();return data;
        }
        if(generation!=pauseGeneration||now>=pauseRefresh){
            auto n=api.try_call<uint32_t>(clothes.count,0xC0000003u);
            if(!n||*n>4096)return data;
            if(!pauseRefresh||generation!=pauseGeneration||*n!=pauseTotal||(!pauseRemaining&&!pauseWardrobe)){
                pauseScan.clear();pauseWardrobe.reset();pauseRemaining=pauseTotal=*n;pauseGeneration=generation;
            }
            pauseRefresh=now+1200;
        }
        if(!pauseWardrobe){
            for(unsigned n=0;n<16&&pauseRemaining;++n){
                auto id=api.call<uint32_t>(clothes.get,0xC0000003u,--pauseRemaining);
                if(auto g=garment(id);g&&std::none_of(pauseScan.begin(),pauseScan.end(),[&](const auto& x){return x.first==id;}))
                    pauseScan.emplace_back(id,catalog::format_wardrobe_item_label(*g));
            }
            if(!pauseRemaining)pauseWardrobe=std::make_shared<const ClothingList>(std::move(pauseScan));
        }
        data.wardrobe=pauseWardrobe;data.reading=pauseRemaining!=0;return data;
    }
    void resumeChoice(int index,uint32_t item,uint64_t save,UI& ui,Inv& api,Clock now){
        readSave(ui,now);
        if(!accessible()||generation!=save||transferInFlight.car.valid()||index<0||index>2||!item)return;
        open(false);
        if(index==1){view=View::Pack;owned={item};cursor=0;}
        else{
            auto it=std::find(saved.items.begin(),saved.items.begin()+saved.count,item);
            if(it==saved.items.begin()+saved.count){close();return;}
            cursor=size_t(it-saved.items.begin());view=index==0?View::Wear:View::Unpack;
        }
        input(Input::Select,ui,api,now);close();
    }
    void useEquipment(SyringeKit& equipment){kit=&equipment;}
    void setup(vise::Host host,UI& ui){
        logger=host;clothes.setup(host);world.setup(host);pocket.setup(host);
        // Register both save keys before waiting for a controllable character.
        readSave(ui,GetTickCount64());
        host.log(VISE_LOG_INFO,"Clothing bag: wardrobe and native carry ready");
    }
    const BagPanel& panel()const{return quick;}
    bool trunkHint()const{return hintedTrunk.valid();}
    const char* trunkNotice(Clock now)const{
        if(transferInFlight.car.valid())return transferInFlight.stow?"Stowing clothing bag...":"Taking clothing bag...";
        return now<resultUntil?transferResult:nullptr;
    }
    funkeys::Hint hint()const{return contextLabel.empty()?funkeys::Hint{}:funkeys::Hint{trunkHint()?funkeys::trunk:funkeys::bag,contextLabel.c_str()};}
    void tick(UI& ui,Inv& api,Clock now,bool menuActive,bool worldKey,bool focus,bool changing,bool toggle,Input nav,bool extra){
        if(changing!=changingOutfit){changingOutfit=changing;nextWorld=0;}
        if(!nextRead||now>=nextRead)readSave(ui,now);
        if(now>=nextWorld||toggle||extra){
            nextWorld=now+(visiting?180:350);
            Handle h=api.call<Handle>(n::PLAYER::PLAYER_PED_ID);
            bool live=h.valid()&&api.call<bool>(n::ENTITY::DOES_ENTITY_EXIST,h)&&
                !api.call<bool>(n::ENTITY::IS_ENTITY_DEAD,h)&&
                !api.call<bool>(n::STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS);
            isJason=live&&api.call<uint32_t>(n::INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED,h)==0xC0000003u;
            if(h!=player){if(transferInFlight.car.valid())cancelTransfer(api);pocket.cancel();hide(ui);purchases.reset();clothes.finish(api);resetList();view=View::Main;player=h;}
            if(isJason&&readable){
                if(!equipForSpawn(ui,api,now))return;
                world.sample(api,h,saved.location==Carried||saved.location==Trunk);
                if(transferInFlight.car.valid())advanceTransfer(ui,api,now,changing);
                else {
                    auto move=world.observe(api,h,saved.location,saved.token,now,changing);
                    if(move==BagWorld::Movement::Stowed||move==BagWorld::Movement::Taken){
                        beginTransfer(api,now);advanceTransfer(ui,api,now,changing);
                    }else if(move!=BagWorld::Movement::Wait)world.update(api,h,saved.location,saved.token,now,changing);
                    if(world.preparing()||world.openCar.valid()||move==BagWorld::Movement::Wait)nextWorld=now+110;
                }
            }else if(!isJason){
                world.home=world.shop=false;world.openCar={};
                if(live&&readable&&saved.location==Trunk)world.update(api,{},Trunk,saved.token,now);
                else world.update(api,{},Available,0,now);
            }
        }
        bool roam=isJason&&readable&&!api.call<bool>(0x5729033625EDA6F2ULL)&&!menuActive&&focus;
        bool worldInput=roam&&BagWorld::onFoot(api,player)&&!api.call<bool>(0x7D0DA88AD501AD08ULL,player,false);
        if(accessible())purchases.tick(api,clothes,now);else purchases.reset();
        if(worldKey&&worldInput&&!transferInFlight.car.valid()){
            pendingPage=true;worldPage=true;main();
            auto fresh=purchases.front(now);
            if(fresh&&saved.count<12&&!contains(fresh)){offered=fresh;view=View::Recent;}
        }
        if(readable&&isJason&&pocket.busy()){
            if(auto msg=pocket.poll(ui,api,player,now)){say(msg,now);nextPanel=0;}
        }
        quickInput(ui,api,now,worldInput&&!pendingPage&&!changing,toggle,nav,extra);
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
            if(auto msg=clothes.poll(api,player,free,now)){say(msg,now);nextLook=nextPanel=0;}
        }
    }
    bool takeOpen(){bool open=pendingPage;pendingPage=false;return open;}
    void suspend(UI& ui){close();hide(ui);}
    void resumeAfterRespawn(UI& ui,Inv& api,Clock now){
        // Check the save before releasing any pending outfit request from the old world.
        readSave(ui,now);
        if(transferInFlight.car.valid())cancelTransfer(api);
        if(readable)clothes.finish(api);else clothes.cancel();
        close();hide(ui);resetList();purchases.reset();player={};isJason=false;
        world.resumeAfterRespawn();equipOnSpawn=true;nextWorld=0;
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
            if(saved.location==Trunk){
                if(world.home){view=View::ConfirmRecovery;cursor=0;}
                else say("Open the vehicle's trunk and press T.",now);
                return false;
            }
            if(cursor==3){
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
        if(pocket.busy()||clothes.busy()){say("Finish the current change first.",now);return false;}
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
            if(view==View::Wear)say(clothes.toggle(api,player,hash,now),now);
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
        const char* verb=view==View::Pack?"Pack":view==View::Wear?"Wear / take off":"Unpack";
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
