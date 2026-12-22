#pragma once
#include "SyringeEffect.hpp"
#include "Hints.hpp"
#include "../vendor/VISE09/vise-menu/scarlett_runtime.hpp"

namespace story {
class SyringeKit {
    using World=vise::game::World;
    static constexpr uint64_t Model=0x927758FC6B6FB20FULL;
    static constexpr char SaveKey[]="fun_syringe_inventory";
    static constexpr int HandBone=0xDEAD, BodyBone=0x5C01;
    struct Inventory {uint32_t version=1,count=0;};
    enum class Spawn {None,Ground,Draw};
    enum class Motion {Idle,Reach,Windup,Flying,Impact};
    Inventory items{};
    vise_menu::natives::Invoker spawner;
    vise_menu::scarlett::AsyncEntityTask task{};
    vise::Host logger{nullptr};
    SyringeEffects effects;
    std::vector<Handle> ground;
    Handle hand{},projectile{},target{},nearby{},owner{};
    Point place{},flight{},velocity{},aim{};
    Spawn request=Spawn::None;
    Motion motion=Motion::Idle;
    bool ready{},loaded{},requestedModel{},cancelledTask{},retired{},inputLive{},allowed{},aiming{};
    bool wasR{},wasClick{},wasE{};
    uint64_t generation{};
    Clock saveAt{},scanAt{},serviceAt{},clock{},started{},stepped{},spawnStarted{},retrySpawn{};
    uint32_t previousTimer{};
    bool clockRunning{};
    static Point plus(Point a,Point b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
    static Point minus(Point a,Point b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
    static Point scaled(Point a,float s){return {a.x*s,a.y*s,a.z*s};}
    static Point direction(Point a){return scaled(a,1.f/std::max(.0001f,gap(a,{})));}
    static bool isProp(Inv& api,Handle h){
        return patrol::exists(api,h)&&api.call<uint64_t>(n::ENTITY::GET_ENTITY_MODEL,h)==Model;
    }
    static void eraseProp(Inv& api,Handle& h){
        if(isProp(api,h))vise::game::Object(api).delete_object(h);
        h={};
    }
    static bool emptyHand(Inv& api,Handle ped){
        if(auto w=vise::game::Weapon(api).current_weapon(ped))
            return !*w||*w==vise::game::joaat32("weapon_unarmed")||*w==api.call<uint32_t>(n::WEAPON::_GET_DEFAULT_UNARMED_WEAPON_HASH,ped);
        return !api.call<Handle>(n::WEAPON::GET_CURRENT_PED_WEAPON_ENTITY_INDEX,ped,0).valid();
    }
    static bool onFoot(Inv& api,Handle ped){
        return patrol::alive(api,ped)&&!api.call<bool>(n::PED::IS_PED_IN_ANY_VEHICLE,ped,false)&&
            !api.call<bool>(n::PED::IS_PED_RAGDOLL,ped)&&
            !api.call<bool>(n::PED::IS_PED_RUNNING_MOBILE_PHONE_TASK,ped,false)&&
            !api.call<bool>(n::ANIMSCENE::_IS_CUTSCENE_PLAYING);
    }
    static Point bone(Inv& api,Handle h,int id){
        return api.call<Point>(n::PED::GET_PED_BONE_COORDS,h,id,Point{});
    }
    static bool attach(Inv& api,Handle object,Handle ped,int boneId,Point off,Point angles){
        int index=api.try_call<int>(n::PED::GET_PED_BONE_INDEX,ped,boneId).value_or(-1);
        if(index<0)return false;
        api.invoke_void(n::ENTITY::FREEZE_ENTITY_POSITION,object,false);
        api.invoke_void(n::ENTITY::SET_ENTITY_COLLISION,object,false,false);
        api.invoke_void(n::ENTITY::ATTACH_ENTITY_TO_ENTITY,object,ped,index,off,angles,false,false,false,false,2);
        return api.call<bool>(n::ENTITY::IS_ENTITY_ATTACHED_TO_ENTITY,object,ped);
    }
    bool equip(Inv& api,Handle obj,Handle ped){
        if(!attach(api,obj,ped,HandBone,{.025f,.012f,0},{0,1.57f,0}))return false;
        hand=obj;return true;
    }
    void notice(UI& ui,const char* text){
        logger.log(VISE_LOG_INFO,(std::string("Fun syringe: ")+text).c_str());
        patrol::toast(ui,"Syringe",text);
    }
    void releaseModel(Inv& api){
        if(requestedModel)api.invoke_void(n::STREAMING::SET_MODEL_AS_NO_LONGER_NEEDED,Model);
        requestedModel=false;
    }
    void clearMotion(){motion=Motion::Idle;target={};started=stepped=0;}
    void resetWorld(Inv& api,bool same){
        if(task.active)cancelledTask=true;
        if(same){
            eraseProp(api,hand);eraseProp(api,projectile);
            for(auto& obj:ground)eraseProp(api,obj);
        }
        hand=projectile=nearby=owner={};ground.clear();clearMotion();request=Spawn::None;
        effects.reset(api,same);releaseModel(api);clockRunning=inputLive=allowed=aiming=false;scanAt=0;
    }
    void readSave(UI& ui,Inv& api,Clock wall){
        saveAt=wall+500;
        Inventory disk{};uint64_t gen{};uint32_t len{};int present{};
        if(!ui.save_data_get||ui.save_data_get(ui.ctx,SaveKey,&gen,reinterpret_cast<char*>(&disk),sizeof disk,&len,&present)!=VISE_OK){
            ready=false;return;
        }
        if(!loaded||gen!=generation){resetWorld(api,false);generation=gen;loaded=true;}
        ready=present==0||(present==1&&len==sizeof disk&&disk.version==1&&disk.count<=99);
        if(ready)items=present?disk:Inventory{};
    }
    bool change(UI& ui,int delta){
        int value=int(items.count)+delta;
        if(!ready||value<0||value>99||!ui.save_data_set)return false;
        Inventory next{1,uint32_t(value)};
        if(ui.save_data_set(ui.ctx,SaveKey,generation,reinterpret_cast<const char*>(&next),sizeof next)!=VISE_OK){
            saveAt=0;return false;
        }
        items=next;return true;
    }
    static std::optional<Point> floorNear(Inv& api,Point p,Handle ignore){
        World world(api);
        auto hit=world.raycast(plus(p,{0,0,.65f}),plus(p,{0,0,-2.5f}),1,ignore,0);
        if(hit&&hit->hit&&hit->normal.z>.45f)return plus(hit->coords,{0,0,.035f});
        auto ground=world.get_ground_z_and_normal(plus(p,{0,0,.4f}));
        if(ground&&std::abs(ground->z-p.z)<2.f&&ground->normal.z>.45f)return Point{p.x,p.y,ground->z+.035f};
        return std::nullopt;
    }
    void lay(Inv& api,Handle obj,Point p){
        api.invoke_void(n::ENTITY::DETACH_ENTITY,obj,false,false);
        vise::game::Entity entity(api,obj);
        entity.set_coords(p);
        entity.set_rotation_rad({0,1.57f,0});
        api.invoke_void(n::ENTITY::SET_ENTITY_COLLISION,obj,true,false);
        api.call<bool>(n::OBJECT::PLACE_OBJECT_ON_GROUND_PROPERLY,obj,true,false);
        api.invoke_void(n::ENTITY::FREEZE_ENTITY_POSITION,obj,true);
        ground.push_back(obj);scanAt=0;
    }
    void queue(Spawn what,Clock wall){
        request=what;spawnStarted=wall;retrySpawn=0;
    }
    void pumpSpawn(Inv& api,UI& ui,Clock wall,bool gameplay){
        namespace sc=vise_menu::scarlett;
        if(task.active){
            Handle obj{};bool refused{};
            int result=sc::poll_async_entity_task(task,obj,refused);
            if(!result){
                if(request!=Spawn::None&&wall-spawnStarted>16000){
                    cancelledTask=true;request=Spawn::None;releaseModel(api);
                    notice(ui,"Placement timed out. Your inventory is unchanged.");
                }
                return;
            }
            const auto what=request;request=Spawn::None;releaseModel(api);
            if(cancelledTask||what==Spawn::None){if(result>0)eraseProp(api,obj);cancelledTask=false;return;}
            if(result<0||!isProp(api,obj)){notice(ui,"The game could not create the syringe.");return;}
            api.invoke_void(n::ENTITY::SET_ENTITY_AS_MISSION_ENTITY,obj,true,false);
            if(what==Spawn::Ground){lay(api,obj,place);notice(ui,"Syringe placed. Approach it to pick it up.");}
            else if(!ready||!items.count||!onFoot(api,owner)||!emptyHand(api,owner)||!equip(api,obj,owner)){
                eraseProp(api,obj);notice(ui,"Cannot equip now. The syringe is still in your inventory.");
            }
            return;
        }
        if(request==Spawn::None||!gameplay)return;
        if(!onFoot(api,owner)){request=Spawn::None;releaseModel(api);notice(ui,"Use equipment on foot.");return;}
        if(!requestedModel){
            // Start the streaming deadline on resume, not while browsing Equipment.
            spawnStarted=wall;
            if(request==Spawn::Ground){
                auto p=api.call<Point>(n::ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS,owner,Point{.3f,1.1f,0});
                auto hit=floorNear(api,p,owner);
                if(!hit){request=Spawn::None;notice(ui,"No floor in reach.");return;}
                place=*hit;
            }else place=bone(api,owner,HandBone);
            api.invoke_void(n::STREAMING::REQUEST_MODEL,Model);requestedModel=true;
        }
        if(wall-spawnStarted>8000){
            releaseModel(api);request=Spawn::None;notice(ui,"The syringe model could not be loaded.");return;
        }
        if(wall<retrySpawn||!api.call<bool>(n::STREAMING::HAS_MODEL_LOADED,Model))return;
        retrySpawn=wall+250;
        std::string why;
        if(!sc::submit_object_create_task(spawner,Model,place,false,false,0,task,&why)&&!sc::is_transient_task_token_reason(why)){
            releaseModel(api);request=Spawn::None;logger.log(VISE_LOG_WARN,why.c_str());notice(ui,"The game declined the prop request.");
        }
    }
    void scanPickups(Inv& api,Handle ped){
        scanAt=clock+220;nearby={};float closest=1.9f;
        const auto playerAt=patrol::pos(api,ped);
        std::erase_if(ground,[&](Handle h){return !isProp(api,h);});
        for(auto h:ground){
            float d=gap(patrol::pos(api,h),playerAt);
            if(d<closest&&api.call<bool>(n::ENTITY::HAS_ENTITY_CLEAR_LOS_TO_ENTITY,ped,h,true,false)){closest=d;nearby=h;}
        }
    }
    void pickup(Inv& api,UI& ui,Handle ped){
        scanPickups(api,ped);if(!nearby.valid())return;
        if(!change(ui,1)){notice(ui,items.count==99?"Inventory is full.":"Wait for the story save.");return;}
        Handle obj=nearby;std::erase(ground,obj);nearby={};
        if(!hand.valid()&&motion==Motion::Idle&&request==Spawn::None&&emptyHand(api,ped)&&equip(api,obj,ped))
            notice(ui,"Syringe equipped.");
        else{eraseProp(api,obj);notice(ui,"Syringe added to inventory.");}
    }
    static bool sight(Inv& api,Handle a,Handle b){
        return api.call<bool>(n::ENTITY::HAS_ENTITY_CLEAR_LOS_TO_ENTITY,a,b,true,false);
    }
    Handle closeTarget(Inv& api,Handle ped){
        Point at=patrol::pos(api,ped);
        Point forward=api.call<Point>(n::ENTITY::GET_ENTITY_FORWARD_VECTOR,ped);
        Handle result{};float best=2.3f;
        for(auto h:patrol::nearby(api,at,1.75f,1)){
            if(!effects.eligible(api,h,ped))continue;
            Point delta=minus(patrol::pos(api,h),at);
            float facing=(delta.x*forward.x+delta.y*forward.y)/std::max(.1f,std::hypot(delta.x,delta.y));
            float cost=gap(delta,{})+.65f*(1.f-facing);
            if(facing>.45f&&cost<best&&sight(api,ped,h)){result=h;best=cost;}
        }
        return result;
    }
    std::optional<Point> aimPoint(Inv& api,Handle ped){
        auto eye=api.try_call<Point>(n::CAMERA::GET_FINAL_RENDERED_CAM_COORD);
        auto rot=api.try_call<Point>(n::CAMERA::GET_FINAL_RENDERED_CAM_ROT,2);
        if(!eye||!rot||!vise::game::is_finite(*eye)||!vise::game::is_finite(*rot))return {};
        Point dir{-std::sin(rot->z)*std::cos(rot->x),std::cos(rot->z)*std::cos(rot->x),std::sin(rot->x)};
        Point end=plus(*eye,scaled(dir,26.f));
        auto hit=World(api).raycast(*eye,end,-1,ped,0);
        if(!hit)return {};
        return hit->hit?hit->coords:end;
    }
    void embed(Inv& api,Handle obj,Handle ped,Point hit){
        // Keep the contact point in the animated skeleton's local space.
        int nearest=BodyBone;float distance=100.f;
        for(int id:{BodyBone,0x2E28,0x49D9,0xDEAD,0xE39F,0x3779}){
            const auto joint=bone(api,ped,id);
            float d=gap(joint,hit);
            if(vise::game::is_finite(joint)&&d<distance){nearest=id;distance=d;}
        }
        const auto origin=bone(api,ped,nearest),delta=minus(hit,origin);
        auto component=[&](Point basis){
            auto axis=direction(minus(api.call<Point>(n::PED::GET_PED_BONE_COORDS,ped,nearest,basis),origin));
            return std::clamp(delta.x*axis.x+delta.y*axis.y+delta.z*axis.z,-.5f,.5f);
        };
        Point local{component({1,0,0}),component({0,1,0}),component({0,0,1})};
        if(!attach(api,obj,ped,nearest,local,{0,1.57f,0})){eraseProp(api,obj);clearMotion();return;}
        projectile=obj;target=ped;motion=Motion::Impact;started=clock;
    }
    void miss(Inv& api,Point at,Handle ped){
        auto obj=projectile;projectile={};clearMotion();
        if(auto floor=floorNear(api,at,ped);floor&&ground.size()<8)lay(api,obj,*floor);
        else eraseProp(api,obj);
    }
    void stepFlight(Inv& api,Handle ped){
        float remaining=float(std::min<Clock>(clock-stepped,300))*.001f;stepped=clock;
        while(remaining>.00001f){
            float dt=std::min(.045f,remaining);remaining-=dt;
            auto next=plus(plus(flight,scaled(velocity,dt)),{0,0,-3.3f*dt*dt});
            auto hit=World(api).raycast(flight,next,-1,ped,0);
            if(!hit){miss(api,flight,ped);return;}
            if(hit->hit){
                if(effects.apply(api,hit->entity,ped,clock)){
                    auto obj=projectile;projectile={};embed(api,obj,hit->entity,hit->coords);
                }else miss(api,plus(hit->coords,scaled(hit->normal,.06f)),ped);
                return;
            }
            flight=next;velocity.z-=6.6f*dt;
        }
        if(clock-started>2300){miss(api,flight,ped);return;}
        vise::game::Entity(api,projectile).set_coords(flight);
    }
    void move(Inv& api,UI& ui,Handle ped){
        if(motion==Motion::Idle)return;
        if(motion==Motion::Impact){
            if(clock-started>=540||!patrol::exists(api,target)){eraseProp(api,projectile);clearMotion();}
            return;
        }
        if(motion==Motion::Flying){
            if(!isProp(api,projectile)){projectile={};clearMotion();return;}
            stepFlight(api,ped);return;
        }
        if(!isProp(api,hand)||!onFoot(api,ped)||!emptyHand(api,ped)){clearMotion();return;}
        if(motion==Motion::Reach){
            if(!effects.eligible(api,target,ped)||gap(patrol::pos(api,target),patrol::pos(api,ped))>1.8f||
                !sight(api,ped,target)){clearMotion();notice(ui,"Missed. Syringe retained.");return;}
            auto contact=bone(api,target,BodyBone),tip=patrol::pos(api,hand);
            api.invoke_void(n::PED::SET_IK_TARGET,ped,4,Handle{},-1,contact,16,120,160);
            if(clock-started>=180&&gap(tip,contact)<.39f){
                if(!change(ui,-1)){clearMotion();return;}
                if(!effects.apply(api,target,ped,clock)){change(ui,1);clearMotion();return;}
                auto obj=hand;hand={};embed(api,obj,target,tip);
            }else if(clock-started>900){clearMotion();notice(ui,"Out of reach. Syringe retained.");}
            return;
        }
        const auto origin=bone(api,ped,HandBone);
        auto dir=direction(minus(aim,origin));
        auto forward=plus(origin,scaled(dir,.36f));
        api.invoke_void(n::PED::SET_IK_TARGET,ped,4,Handle{},-1,forward,0,120,200);
        if(clock-started<230)return;
        if(!change(ui,-1)){clearMotion();return;}
        projectile=hand;hand={};api.invoke_void(n::ENTITY::DETACH_ENTITY,projectile,false,false);
        api.invoke_void(n::ENTITY::SET_ENTITY_COLLISION,projectile,false,false);
        api.invoke_void(n::ENTITY::FREEZE_ENTITY_POSITION,projectile,true);
        flight=origin;velocity=scaled(dir,17.f);velocity.z+=1.3f;
        vise::game::Entity(api,projectile).set_coords(origin);
        vise::game::Entity(api,projectile).set_rotation_rad({0,std::atan2(velocity.z,std::hypot(velocity.x,velocity.y)),std::atan2(-velocity.x,velocity.y)});
        motion=Motion::Flying;started=stepped=clock;
    }
    static bool down(int key){return (GetAsyncKeyState(key)&0x8000)!=0;}
    void inputs(Inv& api,UI& ui,Handle ped,bool enabled){
        bool r=down('R'),click=down(VK_LBUTTON),e=down('E');
        bool tapR=inputLive&&r&&!wasR,tapClick=inputLive&&click&&!wasClick,tapE=inputLive&&e&&!wasE;
        wasR=r;wasClick=click;wasE=e;inputLive=enabled;aiming=false;
        if(!enabled)return;
        if(nearby.valid()){
            api.invoke_void(n::PAD::DISABLE_CONTROL_ACTION,0,vise::game::joaat32("INPUT_CONTEXT"),true);
            if(tapE){pickup(api,ui,ped);return;}
        }
        if(!hand.valid())return;
        using vise::game::joaat32;
        for(auto control:{0xB2F377E8u,joaat32("INPUT_ATTACK"),joaat32("INPUT_AIM"),joaat32("INPUT_MELEE_ATTACK_LIGHT"),
            joaat32("INPUT_MELEE_ATTACK_HEAVY"),joaat32("INPUT_MELEE_ATTACK_ALTERNATE"),joaat32("INPUT_RELOAD")})
            api.invoke_void(n::PAD::DISABLE_CONTROL_ACTION,0,control,true);
        if(motion!=Motion::Idle)return;
        aiming=down(VK_RBUTTON);
        if(tapR){
            target=closeTarget(api,ped);
            if(!target.valid()){notice(ui,"Nobody within reach.");return;}
            motion=Motion::Reach;started=clock;
        }else if(tapClick&&aiming){
            if(auto dest=aimPoint(api,ped)){aim=*dest;motion=Motion::Windup;started=clock;}
        }
    }
public:
    void setup(vise::Host host,Inv& api,UI& ui){
        logger=host;spawner.bind(host.get());readSave(ui,api,GetTickCount64());
    }
    unsigned count()const{return ready?items.count:0;}
    bool drawn()const{return hand.valid()||request==Spawn::Draw;}
    bool reticle()const{return aiming;}
    funkeys::Hint hint()const{
        if(!allowed)return {};
        if(nearby.valid())return {'E',"Pick up syringe"};
        if(hand.valid()&&motion==Motion::Idle)return {'R',"Use syringe   |   RMB + LMB to throw"};
        return {};
    }
    const char* drop(Clock wall){
        if(!ready)return "Waiting for the story save.";
        if(request!=Spawn::None||task.active)return "Finishing the previous request.";
        if(ground.size()>=8)return "Collect a placed syringe first.";
        queue(Spawn::Ground,wall);return "Syringe placement queued.";
    }
    const char* toggle(Inv& api,Handle ped,Clock wall){
        if(motion!=Motion::Idle||task.active||request!=Spawn::None)return "Finish the current action first.";
        if(hand.valid()){eraseProp(api,hand);return "Syringe put away.";}
        if(!count())return "Pick up a syringe first.";
        if(!emptyHand(api,ped))return "Holster the current weapon first.";
        queue(Spawn::Draw,wall);return "Drawing syringe.";
    }
    void frame(Inv& api,UI& ui,Clock wall,Handle ped,bool gameplay,bool acceptInput){
        if(wall>=saveAt)readSave(ui,api,wall);
        if(retired)vise_menu::scarlett::poll_retired_async_tasks(spawner);
        if(!loaded||!ped.valid())return;
        if(owner.valid()&&owner!=ped)resetWorld(api,true);
        owner=ped;
        const bool active=hand.valid()||motion!=Motion::Idle||effects.active()||!ground.empty()||request!=Spawn::None||task.active;
        if(!active){inputLive=false;allowed=aiming=false;clockRunning=false;return;}
        // No frame-by-frame world scans for a stowed item or a distant pickup.
        const bool fast=hand.valid()||nearby.valid()||motion==Motion::Reach||
            motion==Motion::Windup||motion==Motion::Flying;
        if(!fast&&gameplay&&wall<serviceAt)return;
        serviceAt=wall+100;
        if(gameplay&&api.call<bool>(n::MISC::_GET_PAUSE_STATE_FLAGS))gameplay=false;
        pumpSpawn(api,ui,wall,gameplay&&ready);
        if(!gameplay){
            if(motion==Motion::Windup||motion==Motion::Reach)clearMotion();
            clockRunning=inputLive=allowed=aiming=false;return;
        }
        auto t=api.call<uint32_t>(n::MISC::GET_GAME_TIMER);
        if(clockRunning)clock+=std::min<uint32_t>(t-previousTimer,1000);
        previousTimer=t;clockRunning=true;
        if(!patrol::alive(api,ped)){resetWorld(api,true);return;}
        effects.tick(api,ui,ped,clock);
        if(hand.valid()&&(!isProp(api,hand)||!onFoot(api,ped)||!emptyHand(api,ped))){
            eraseProp(api,hand);if(motion==Motion::Windup||motion==Motion::Reach)clearMotion();
        }
        if(!ground.empty()&&clock>=scanAt)scanPickups(api,ped);
        if(!acceptInput&&(motion==Motion::Windup||motion==Motion::Reach))clearMotion();
        allowed=ready&&acceptInput&&(hand.valid()||nearby.valid())&&onFoot(api,ped)&&
            api.call<bool>(n::PLAYER::IS_PLAYER_CONTROL_ON,api.call<int>(n::PLAYER::GET_PLAYER_INDEX));
        inputs(api,ui,ped,allowed);
        move(api,ui,ped);
    }
    void suspend(Inv& api){resetWorld(api,true);}
    void shutdown(Inv& api){
        resetWorld(api,true);
        if(task.active){retired=vise_menu::scarlett::retire_async_entity_task(task);}
        if(retired)vise_menu::scarlett::poll_retired_async_tasks(spawner);
    }
};
}
