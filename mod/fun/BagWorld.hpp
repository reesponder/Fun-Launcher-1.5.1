#pragma once
#include "ClothingSites.hpp"
#include "../vendor/VISE09/vise-menu/scarlett_runtime.hpp"

namespace story {
class BagWorld {
    static constexpr uint64_t Model=vise::game::model_hash64("prop_am_con_bag_player_duffle_01a");
    static constexpr uint64_t Gym=vise::game::model_hash64("prop_am_bag_player_duffle_gym_02a");
    static constexpr auto Boot=vise::game::joaat32("boot");
    static constexpr auto Marker=vise::game::joaat32("fun_clothing_bag_car_v1");
    static constexpr char RuntimeKey[]="STORYFUN_WARDROBE_LIVE_2";
    static constexpr unsigned Body=1,Trunk=2;
    uint64_t create{},generation{};
    vise::Host logger{nullptr};
    Handle prop{},tracked{},otherBag{},owner{};
    uint32_t runtimeToken{},config{};
    unsigned mode{},attempts{},pinAttempts{};
    bool registrationTried{},sent{},confirmed{},retiring{};
    Clock nextSpawn{},nextAttach{},nextBagCheck{},deadline{},sinceLoss{};
    // Only one async spawn in flight. Its point is empty before the request.
    Point staging{};
    Clock queuedAt{};
    static bool exists(Inv& api,Handle h){
        return h.valid()&&api.call<bool>(n::ENTITY::DOES_ENTITY_EXIST,h);
    }
    static bool isModel(Inv& api,Handle h){
        return exists(api,h)&&api.call<uint64_t>(n::ENTITY::GET_ENTITY_MODEL,h)==Model;
    }
    static Handle at(Inv& api,Point point,float radius){
        for(bool mission:{true,false}){
            auto h=api.call<Handle>(n::OBJECT::GET_CLOSEST_OBJECT_OF_TYPE,point,radius,Model,uint64_t{},mission);
            if(isModel(api,h))return h;
        }
        return {};
    }
    static bool stockBag(Inv& api,Handle obj){
        if(!exists(api,obj))return false;
        auto model=api.call<uint64_t>(n::ENTITY::GET_ENTITY_MODEL,obj);
        return model==Model||model==Gym;
    }
    static Handle carrier(Inv& api,Handle h){
        return api.call<Handle>(n::PED::_GET_CHARACTER_CARRYING_ENTITY,h);
    }
    // A story bag has priority. We only observe these other objects.
    static Handle wornByGame(Inv& api,Handle ped,Handle ours){
        const auto center=api.call<Point>(n::ENTITY::GET_ENTITY_COORDS,ped,true);
        auto set=api.try_call<int>(n::ITEMSETS::CREATE_ITEMSET,true);
        if(!set||!api.call<bool>(n::ITEMSETS::IS_ITEMSET_VALID,*set))return {};
        api.call<int>(n::ENTITY::_GET_ENTITIES_NEAR_POINT,center,2.1f,*set,3);
        Handle native{};
        int count=std::clamp(api.call<int>(n::ITEMSETS::GET_ITEMSET_SIZE,*set),0,40);
        for(int i=0;i<count;++i){
            int ref=api.call<int>(n::ITEMSETS::GET_INDEXED_ITEM_IN_ITEMSET,i,*set);
            auto h=api.call<Handle>(n::MISC::_GET_OBJECT_FROM_INDEXED_ITEM,ref);
            if(h!=ours&&stockBag(api,h)&&api.call<bool>(n::ENTITY::IS_ENTITY_VISIBLE,h)&&
               (carrier(api,h)==ped||api.call<bool>(n::ENTITY::IS_ENTITY_ATTACHED_TO_ENTITY,h,ped))){native=h;break;}
        }
        api.invoke_void(n::ITEMSETS::DESTROY_ITEMSET,*set);
        return native;
    }
    // Live handles never enter the 68-byte clothing record. Only a hot reload of
    // this process in the very same save generation can resume a request.
    void remember()const{
        char data[360]{};
        std::snprintf(data,sizeof data,"%llx %llx %llx %llx %llx %x %u %llx %.6f %.6f %.6f %u %llx %llx",
            (unsigned long long)generation,(unsigned long long)prop.lo,(unsigned long long)prop.hi,
            (unsigned long long)tracked.lo,(unsigned long long)tracked.hi,runtimeToken,mode,
            (unsigned long long)queuedAt,staging.x,staging.y,staging.z,unsigned(sent),
            (unsigned long long)owner.lo,(unsigned long long)owner.hi);
        SetEnvironmentVariableA(RuntimeKey,data);
    }
    void forget(){
        prop=owner={};mode=config=0;sent=confirmed=retiring=visible=false;
        deadline=sinceLoss=0;remember();
    }
    bool removeProp(Inv& api){
        if(!prop.valid())return true;
        if(!isModel(api,prop)){forget();return true;}
        if(mode==Body&&sent){
            auto who=carrier(api,prop);
            if(exists(api,who)&&who!=owner){forget();return true;}
            // Never interrupt the player's tasks or empty all carry slots.
            if(!retiring)api.invoke_void(n::TASK::_REMOVE_TASK_CARRIABLE,prop);
        }
        retiring=true;visible=false;
        api.invoke_void(n::ENTITY::SET_ENTITY_VISIBLE,prop,false);
        auto own=prop;vise::game::Object(api).delete_object(own);
        if(isModel(api,prop))return false;
        forget();return true;
    }
    void reject(Inv& api,Clock now,const char* why){
        logger.log(VISE_LOG_WARN,why);
        removeProp(api);nextSpawn=now+1800;
        failed=attempts>=3;
    }
    void acquire(Inv& api,Handle target,unsigned requested,Clock now){
        if(!create||now<nextSpawn||queuedAt||failed||prop.valid())return;
        if(attempts>=3){failed=true;return;}
        auto p=api.try_call<Point>(n::ENTITY::GET_ENTITY_COORDS,target,true);
        if(!p||!vise::game::is_finite(*p))return;
        staging=*p;staging.x-=.311f;staging.y+=.711f;staging.z-=2.2f;
        for(int k=0;at(api,staging,.65f).valid();++k){
            if(k>=4){nextSpawn=now+1500;return;}
            staging.x+=.85f;
        }
        ++attempts;nextSpawn=now+1400;
        if(api.try_call<int>(create,Model,staging,false)!=1)return;
        queuedAt=now;mode=requested;remember();
        logger.log(VISE_LOG_INFO,"Clothing bag: awaiting player duffle");
    }
    void collect(Inv& api,Clock now){
        if(!queuedAt)return;
        // The model's reported centre can be ~15 cm off the original request.
        auto h=at(api,staging,.28f);
        if(h.valid()&&!api.call<bool>(n::ENTITY::IS_ENTITY_ATTACHED,h)&&!exists(api,carrier(api,h))){
            auto p=api.try_call<Point>(n::ENTITY::GET_ENTITY_COORDS,h,true);
            if(p&&vise::game::is_finite(*p)&&gap(*p,staging)<.28f){
                api.invoke_void(n::ENTITY::SET_ENTITY_VISIBLE,h,false);
                prop=h;queuedAt=0;failed=false;nextBagCheck=0;remember();return;
            }
        }
        if(now-queuedAt>=15000&&!failed){
            logger.log(VISE_LOG_WARN,"Clothing bag: player duffle request is still pending");
            failed=true;
        }
        if(now-queuedAt>=60000){queuedAt=0;mode=0;remember();}
    }
    void wear(Inv& api,Handle ped,Clock now,Handle first){
        if(sent){
            const auto who=carrier(api,prop);
            if(who==ped&&api.call<bool>(n::TASK::GET_IS_CARRIABLE_ENTITY,prop)){
                sinceLoss=0;
                visible=api.call<bool>(n::ENTITY::IS_ENTITY_VISIBLE,prop);
                if(!confirmed){
                    char msg[168]{};
                    std::snprintf(msg,sizeof msg,"Clothing bag: player duffle confirmed by carrier, state=%u, first=%d, visible=%d",
                        api.call<unsigned>(n::ENTITY::GET_CARRIABLE_ENTITY_STATE,prop),int(first==prop),int(visible));
                    logger.log(VISE_LOG_INFO,msg);confirmed=true;attempts=0;
                }
                return;
            }
            visible=false;
            if(!sinceLoss)sinceLoss=now;
            if(now-sinceLoss>2600)reject(api,now,"Clothing bag: carry no longer confirmed; releasing our duffle");
            return;
        }
        if(!config){
            auto key=api.try_call<uint32_t>(n::ENTITY::_GET_CURRENT_OPTIMAL_CARRY_CONFIG,prop,0);
            if(!key||!*key||*key==UINT32_MAX||!api.invoke_void(n::TASK::_REQUEST_CARRIABLE_CONFIG,*key,prop)){
                reject(api,now,"Clothing bag: no carry configuration for player duffle");return;
            }
            config=*key;deadline=now+8000;
        }
        if(!api.call<bool>(n::TASK::_HAS_REQUESTED_CARRIABLE_CONFIG_LOADED,config,prop)){
            if(now>=deadline)reject(api,now,"Clothing bag: carry configuration timed out");
            return;
        }
        if(exists(api,first)&&first!=prop)return;
        api.invoke_void(n::ENTITY::SET_ENTITY_VISIBLE,prop,true);
        if(!api.invoke_void(n::TASK::TASK_CARRIABLE,prop,config,ped,0,0)){
            reject(api,now,"Clothing bag: carry task unavailable");return;
        }
        owner=ped;sent=true;sinceLoss=now;remember();
        char line[120]{};
        std::snprintf(line,sizeof line,"Clothing bag: native carry requested, config=%08X",config);
        logger.log(VISE_LOG_INFO,line);
    }
public:
    bool home{},shop{};
    Handle openCar{};
    bool visible{},failed{},busy{};
    bool preparing()const{return (queuedAt&&!failed)||(prop.valid()&&mode==Body&&!confirmed&&!busy&&!retiring);}
    void setup(vise::Host host){logger=host;host.resolve_native_name("VISE::_CREATE_OBJECT",&create);}
    static bool onFoot(Inv& api,Handle ped){
        return !api.call<bool>(n::PED::IS_PED_IN_ANY_VEHICLE,ped,false) &&
               !api.call<bool>(n::PED::IS_PED_RAGDOLL,ped);
    }
    static Point bootPoint(Inv& api,Handle car){
        // Fixed body points are preferable to an opening lid pivot. Some models
        // supply only a lid. In that case keep the prop fixed to the chassis.
        for(auto name:{vise::game::joaat32("boot_dummy"),vise::game::joaat32("bumper_r"),Boot}){
            int bone=api.try_call<int>(n::ENTITY::GET_ENTITY_BONE_INDEX_BY_NAME,car,name).value_or(-1);
            if(bone<0)continue;
            auto at=api.try_call<Point>(n::ENTITY::GET_WORLD_POSITION_OF_ENTITY_BONE,car,bone);
            if(!at||!vise::game::is_finite(*at))continue;
            auto local=api.call<Point>(n::ENTITY::GET_OFFSET_FROM_ENTITY_GIVEN_WORLD_COORDS,car,*at);
            if(!vise::game::is_finite(local)||local.y>-.65f||local.y< -6.f)continue;
            const bool bumper=name==vise::game::joaat32("bumper_r");
            return {0.f,local.y+(bumper?.53f:-.10f),std::clamp(local.z+(bumper?.27f:-.23f),.02f,.50f)};
        }
        return {0.f,-1.75f,.19f};
    }
    static Point cargoPoint(Inv& api,Handle car,Handle ped){
        // Only probe at placement. Trace vertically in vehicle space so the bag
        // also sits on sloped ground. Ignore the open lid, scenery and people.
        Point p=bootPoint(api,car);
        auto local=[&](Point v){return api.call<Point>(n::ENTITY::GET_OFFSET_FROM_ENTITY_GIVEN_WORLD_COORDS,car,v);};
        auto world=[&](Point v){return api.call<Point>(n::ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS,car,v);};
        const auto idx=api.try_call<int>(n::ENTITY::GET_ENTITY_BONE_INDEX_BY_NAME,car,Boot).value_or(-1);
        bool bed=false;
        if(idx>=0){
            auto lid=local(api.call<Point>(n::ENTITY::GET_WORLD_POSITION_OF_ENTITY_BONE,car,idx));
            bed=vise::game::is_finite(lid)&&lid.y<p.y+.15f&&lid.z<.24f;
        }
        p.x=bed?.085f:0.f;
        if(bed)p.y-=.04f;
        else if(auto i=api.try_call<int>(n::ENTITY::GET_ENTITY_BONE_INDEX_BY_NAME,car,vise::game::joaat32("bumper_r"));i&&*i>=0){
            // A rear bumper is almost directly under the mouth of a sedan boot.
            // Keep the search point for the player independent of the cargo point.
            auto v=local(api.call<Point>(n::ENTITY::GET_WORLD_POSITION_OF_ENTITY_BONE,car,*i));
            if(vise::game::is_finite(v)&&v.y<-.9f&&v.y> -5.8f)p.y=v.y+.10f;
        }
        if(!bed)p.z=std::max(p.z,.24f);
        auto physical=vise::game::World(api);
        for(float dy:{0.f,.18f,-.15f}){
            auto a=world({p.x,p.y+dy,.69f}),b=world({p.x,p.y+dy,-.45f});
            if(!vise::game::is_finite(a)||!vise::game::is_finite(b))continue;
            auto hit=physical.raycast(a,b,2,ped,4);
            if(!hit||!hit->hit||hit->entity!=car||!vise::game::is_finite(hit->coords))continue;
            Point floor=local(hit->coords);
            if(!vise::game::is_finite(floor)||floor.z<-.21f||floor.z>.52f)continue;
            // The folding cargo liner of a drop-down tailgate stands above
            // the collision floor. Raised lids have no such liner.
            p.y=floor.y;p.z=std::clamp(floor.z+(bed?.335f:.24f),.16f,.615f);
            break;
        }
        if(bed)return p;
        // Score five possible positions against actual contents once per placement.
        // Never move or hide a stock item. Ignore baggage belonging to adjacent cars.
        constexpr float options[]={0.f,-.16f,.16f,-.32f,.32f};
        float scores[]={0.f,.02f,.02f,.07f,.07f};
        int cargo=0;
        float zsum=0;
        auto set=api.try_call<int>(n::ITEMSETS::CREATE_ITEMSET,true);
        if(set&&api.call<bool>(n::ITEMSETS::IS_ITEMSET_VALID,*set)){
            api.call<int>(n::ENTITY::_GET_ENTITIES_NEAR_POINT,world(p),1.2f,*set,3);
            const int count=std::clamp(api.call<int>(n::ITEMSETS::GET_ITEMSET_SIZE,*set),0,15);
            for(int i=0;i<count;++i){
                auto ref=api.call<int>(n::ITEMSETS::GET_INDEXED_ITEM_IN_ITEMSET,i,*set);
                auto h=api.call<Handle>(n::MISC::_GET_OBJECT_FROM_INDEXED_ITEM,ref);
                if(!exists(api,h)||stockBag(api,h)||!api.call<bool>(n::ENTITY::IS_ENTITY_ATTACHED_TO_ENTITY,h,car))continue;
                auto v=local(api.call<Point>(n::ENTITY::GET_ENTITY_COORDS,h,true));
                if(!vise::game::is_finite(v)||std::abs(v.y-p.y)>.57f||std::abs(v.x)>.78f||v.z<-.21f||v.z>.42f)continue;
                ++cargo;zsum+=v.z;
                for(unsigned j=0;j<5;++j){
                    float dx=(options[j]-v.x)/.39f,dy=(p.y-v.y)/.32f;
                    scores[j]+=std::max(0.f,1.f-dx*dx-dy*dy);
                }
            }
            api.invoke_void(n::ITEMSETS::DESTROY_ITEMSET,*set);
        }
        if(cargo){
            p.x=options[std::min_element(scores,scores+5)-scores];
            p.z=std::clamp(zsum/cargo+.22f,.13f,.54f);
        }
        return p;
    }
    static float bootDistance(Inv& api,Handle car,Point here,bool open=true){
        if(!exists(api,car)||!api.call<bool>(n::ENTITY::IS_ENTITY_A_VEHICLE,car)||
           api.call<bool>(n::ENTITY::IS_ENTITY_DEAD,car)||api.call<float>(n::ENTITY::GET_ENTITY_SPEED,car)>.45f)return 999.f;
        auto local=api.call<Point>(n::ENTITY::GET_OFFSET_FROM_ENTITY_GIVEN_WORLD_COORDS,car,here);
        if(!vise::game::is_finite(local)||local.y>-.8f||local.y< -7.f||std::abs(local.x)>1.95f||std::abs(local.z)>2.35f)return 999.f;
        if(open&&!(api.call<float>(n::VEHICLE::GET_VEHICLE_DOOR_ANGLE_RATIO,car,5)>.14f))return 999.f;
        return gap(local,bootPoint(api,car));
    }
    Handle recentlyOpen{},lostNear{};
    Clock openAt{},lossAt{},suppressUntil{};
    bool transferPending{};
    void clearTransfer(){recentlyOpen=lostNear={};openAt=lossAt=0;transferPending=false;}
    void sample(Inv& api,Handle ped,bool wantBoot){
        home=shop=false;openCar={};
        auto point=api.try_call<Point>(n::ENTITY::GET_ENTITY_COORDS,ped,true);
        if(!point||!vise::game::is_finite(*point)||!onFoot(api,ped))return;
        home=gap(*point,{-2351.60f,-5522.80f,8.40f})<13.f ||
             gap(*point,{-2350.f,-5536.60f,7.10f})<11.f;
        for(auto site:clothingSites){
            if(std::abs(site.z-point->z)<6.5f&&gap(*point,site)<17.f){shop=true;break;}
        }
        if(!wantBoot)return;
        float best=2.85f;
        auto candidate=[&](Handle car){
            float d=bootDistance(api,car,*point);
            if(d<best){best=d;openCar=car;}
        };
        candidate(tracked);
        if(!openCar.valid()){
            candidate(api.call<Handle>(n::VEHICLE::GET_LAST_DRIVEN_VEHICLE));
            // Look at local vehicles, not a global nearest vehicle or a fixed model.
            auto set=api.try_call<int>(n::ITEMSETS::CREATE_ITEMSET,true);
            if(set&&api.call<bool>(n::ITEMSETS::IS_ITEMSET_VALID,*set)){
                if(api.call<int>(n::ENTITY::_GET_ENTITIES_NEAR_POINT,*point,8.f,*set,2)>=0){
                    auto count=std::clamp(api.call<int>(n::ITEMSETS::GET_ITEMSET_SIZE,*set),0,20);
                    for(int i=0;i<count;++i){
                        auto index=api.call<int>(n::ITEMSETS::GET_INDEXED_ITEM_IN_ITEMSET,i,*set);
                        auto h=api.call<Handle>(n::MISC::_GET_VEHICLE_FROM_INDEXED_ITEM,index);
                        if(h!=openCar)candidate(h);
                    }
                }
                api.invoke_void(n::ITEMSETS::DESTROY_ITEMSET,*set);
            }
        }
        if(openCar.valid()){
            recentlyOpen=openCar;openAt=GetTickCount64();
        }
    }
    // Observe the game's own stow/take animation BEFORE trying to repair a
    // missing model. No implicit stow on a vehicle entry, outfit swap or death.
    enum class Movement { None, Wait, Stowed, Taken };
    Movement observe(Inv& api,Handle ped,unsigned location,uint32_t token,Clock now,bool changing){
        if(now<suppressUntil||changing||!onFoot(api,ped)||
           api.call<bool>(n::PED::IS_PED_GETTING_INTO_A_VEHICLE,ped)||
           api.call<bool>(n::PLAYER::IS_PLAYER_TELEPORT_ACTIVE)||
           !api.call<bool>(n::ENTITY::IS_ENTITY_VISIBLE,ped)){
            clearTransfer();return Movement::None;
        }
        if(location==Trunk&&openCar.valid()&&matches(api,openCar,token)){
            auto first=api.call<Handle>(n::PED::_GET_FIRST_ENTITY_PED_IS_CARRYING,ped);
            if(isModel(api,first)&&carrier(api,first)==ped&&
               (first==prop||!isModel(api,prop)||!api.call<bool>(n::ENTITY::IS_ENTITY_ATTACHED_TO_ENTITY,prop,openCar)))
                return Movement::Taken;
        }
        if(location!=Body||!confirmed||owner!=ped||!sent||retiring)return Movement::None;
        bool live=isModel(api,prop);
        if(live&&carrier(api,prop)==ped){lossAt=0;lostNear={};transferPending=false;return Movement::None;}
        auto candidateCar=transferPending?lostNear:openCar.valid()?openCar:now-openAt<2300?recentlyOpen:Handle{};
        auto here=api.call<Point>(n::ENTITY::GET_ENTITY_COORDS,ped,true);
        if(!candidateCar.valid()||bootDistance(api,candidateCar,here,false)>3.35f){clearTransfer();return Movement::None;}
        if(!transferPending){
            lostNear=candidateCar;lossAt=now;transferPending=true;
            logger.log(VISE_LOG_INFO,"Clothing bag: native handoff near open trunk");
        }
        bool attached=live&&api.call<bool>(n::ENTITY::IS_ENTITY_ATTACHED_TO_ENTITY,prop,candidateCar);
        if(!attached&&now-lossAt<820)return Movement::Wait;
        if(live&&!attached){
            auto local=api.call<Point>(n::ENTITY::GET_ENTITY_COORDS,prop,true);
            if(!vise::game::is_finite(local)||gap(local,here)>4.5f){clearTransfer();return Movement::None;}
        }
        openCar=candidateCar;return Movement::Stowed;
    }
    void moved(Inv& api,Handle ped,Handle car,bool stowed,Clock now){
        clearTransfer();suppressUntil=now+1200;retry();refit();
        if(!isModel(api,prop))return;
        if(stowed&&api.call<bool>(n::ENTITY::IS_ENTITY_ATTACHED_TO_ENTITY,prop,car)){
            // Keep the exact object that the game's own animation put there.
            mode=Trunk;owner={};sent=confirmed=false;config=0;remember();
        }else if(!stowed&&carrier(api,prop)==ped){
            mode=Body;owner=ped;sent=true;confirmed=false;remember();
        }
    }
    bool matches(Inv& api,Handle car,uint32_t token)const{
        if(!token||!exists(api,car))return false;
        if(api.call<bool>(n::DECORATOR::DECOR_EXIST_ON,car,Marker))
            return api.call<uint32_t>(n::DECORATOR::DECOR_GET_INT,car,Marker)==token;
        return car==tracked && runtimeToken==token;
    }
    void tag(Inv& api,Handle car,uint32_t token){
        if(!registrationTried){
            registrationTried=true;
            if(!api.call<bool>(n::DECORATOR::DECOR_IS_REGISTERED_AS_TYPE,Marker,3))
                api.invoke_void(n::DECORATOR::DECOR_REGISTER,Marker,3);
        }
        if(api.call<bool>(n::DECORATOR::DECOR_IS_REGISTERED_AS_TYPE,Marker,3))
            (void)api.try_call<bool>(n::DECORATOR::DECOR_SET_INT,car,Marker,token);
        tracked=car;runtimeToken=token;remember();
    }
    void untag(Inv& api,uint32_t token){
        if(matches(api,tracked,token)&&api.call<bool>(n::DECORATOR::DECOR_EXIST_ON,tracked,Marker))
            (void)api.try_call<bool>(n::DECORATOR::DECOR_REMOVE,tracked,Marker);
        tracked={};runtimeToken=0;remember();
    }
    void startGeneration(uint64_t fresh){
        clearTransfer();suppressUntil=0;generation=fresh;prop=tracked=openCar=otherBag=owner={};
        mode=config=runtimeToken=0;queuedAt=deadline=nextBagCheck=sinceLoss=0;
        sent=confirmed=retiring=visible=home=shop=busy=false;retry();
        char data[360]{};
        auto len=GetEnvironmentVariableA(RuntimeKey,data,sizeof data);
        const bool legacy=!len;
        if(legacy)len=GetEnvironmentVariableA("STORYFUN_WARDROBE_LIVE_1",data,sizeof data);
        if(!len||len>=sizeof data)return;
        unsigned long long g{},pl{},ph{},vl{},vh{},when{},ol{},oh{};
        unsigned tag{},loc{},active{};Point p{};
        int fields=std::sscanf(data,"%llx %llx %llx %llx %llx %x %u %llx %f %f %f %u %llx %llx",
                            &g,&pl,&ph,&vl,&vh,&tag,&loc,&when,&p.x,&p.y,&p.z,&active,&ol,&oh);
        if(fields<6||g!=fresh)return;
        tracked={vl,vh};runtimeToken=tag;
        if(legacy||fields!=14||(loc!=Body&&loc!=Trunk))return;
        if(when&&GetTickCount64()-when<60000&&vise::game::is_finite(p)){
            mode=loc;queuedAt=when;staging=p;attempts=1;
        }else if(!when){
            prop={pl,ph};mode=loc;owner={ol,oh};sent=active&&loc==Body;
        }
    }
    void handoff(Inv&){remember();}
    void retry(){failed=false;attempts=pinAttempts=0;nextSpawn=nextAttach=0;}
    void refit(){otherBag={};nextBagCheck=0;sinceLoss=0;}
    void resumeAfterRespawn(){
        clearTransfer();openCar={};shop=home=busy=visible=false;refit();retry();
    }
    void update(Inv& api,Handle ped,unsigned location,uint32_t token,Clock now,bool changing=false){
        if(location==Trunk&&matches(api,openCar,token)){tracked=openCar;runtimeToken=token;}
        Handle target=location==Body?ped:location==Trunk&&matches(api,tracked,token)?tracked:Handle{};
        busy=false;
        if(prop.valid()&&!isModel(api,prop))forget();
        collect(api,now);
        if(!exists(api,target)){
            removeProp(api);visible=false;refit();
            if(!queuedAt)retry();
            return;
        }
        if(prop.valid()&&(retiring||mode!=location||(sent&&owner!=ped))){
            if(!removeProp(api))return;
            retry();refit();
        }
        if(location==Body){
            // Keep a game-managed bag through car, ragdoll and wardrobe transitions,
            // but never start a new carry task in any of them.
            if(changing||!onFoot(api,ped)||(!sent&&api.call<bool>(n::PED::IS_PED_GETTING_INTO_A_VEHICLE,ped))||
               !api.call<bool>(n::ENTITY::IS_ENTITY_VISIBLE,ped)||
               api.call<bool>(n::PLAYER::IS_PLAYER_TELEPORT_ACTIVE)){
                sinceLoss=0;busy=true;return;
            }
            auto query=api.try_call<Handle>(n::PED::_GET_FIRST_ENTITY_PED_IS_CARRYING,ped);
            if(!query){busy=true;sinceLoss=0;return;}
            auto first=*query;
            if(now>=nextBagCheck){
                nextBagCheck=now+1800;otherBag=wornByGame(api,ped,prop);
            }
            if(first!=prop&&stockBag(api,first))otherBag=first;
            if(otherBag.valid()&&otherBag!=prop&&stockBag(api,otherBag)&&
               (otherBag==first||carrier(api,otherBag)==ped||api.call<bool>(n::ENTITY::IS_ENTITY_ATTACHED_TO_ENTITY,otherBag,ped))){
                removeProp(api);
                visible=api.call<bool>(n::ENTITY::IS_ENTITY_VISIBLE,otherBag);
                busy=true;attempts=0;return;
            }
            if(!sent&&first!=prop&&exists(api,first)){
                busy=true;visible=false;return;
            }
            if(!prop.valid()){visible=false;acquire(api,target,Body,now);return;}
            if(!sent&&first==prop){sent=true;owner=ped;remember();}
            wear(api,ped,now,first);return;
        }
        otherBag={};nextBagCheck=0;
        if(!prop.valid()){
            visible=false;
            if(openCar!=target)return; // A closed trunk needs no replacement model.
            auto cargo=api.call<Point>(n::ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS,target,bootPoint(api,target));
            auto existing=at(api,cargo,1.35f);
            if(existing.valid()&&api.call<bool>(n::ENTITY::IS_ENTITY_ATTACHED_TO_ENTITY,existing,target)){
                visible=true;return;
            }
            acquire(api,target,Trunk,now);return;
        }
        visible=api.call<bool>(n::ENTITY::IS_ENTITY_ATTACHED_TO_ENTITY,prop,target);
        if(visible&&(pinAttempts||openCar!=target||api.call<bool>(n::TASK::GET_IS_CARRIABLE_ENTITY,prop)))return;
        if(now<nextAttach||failed)return;
        nextAttach=now+450;
        const Point position=cargoPoint(api,target,ped);
        api.invoke_void(n::ENTITY::ATTACH_ENTITY_TO_ENTITY,prop,target,0,position,Point{0.f,0.f,.1f},
                        false,false,false,false,2);
        visible=api.call<bool>(n::ENTITY::IS_ENTITY_ATTACHED_TO_ENTITY,prop,target);
        if(visible)api.invoke_void(n::ENTITY::SET_ENTITY_VISIBLE,prop,true);
        if(++pinAttempts<=4){
            char line[110]{};
            std::snprintf(line,sizeof line,"Clothing bag: trunk placement confirmed %d, position %.2f %.2f %.2f",int(visible),position.x,position.y,position.z);
            logger.log(VISE_LOG_INFO,line);
        }
        failed=!visible&&pinAttempts>=4;
    }
};
}

