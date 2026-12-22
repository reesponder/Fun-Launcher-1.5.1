#pragma once
#include "PatrolWorld.hpp"
#include <mmsystem.h>

namespace story {
// A short stereo foley cue. It is generated once per wake event, with no files,
// background process or continuous audio polling while the equipment is idle.
class TrunkKnock {
    static constexpr int Rate=22050,Frames=Rate*3/4;
    HWAVEOUT output{};
    WAVEHDR header{};
    std::array<int16_t,Frames*2> samples{};
public:
    bool playing()const{return output!=nullptr;}
    void finish(bool stop=false){
        if(!output)return;
        if(stop)waveOutReset(output);
        if(!stop&&!(header.dwFlags&WHDR_DONE))return;
        if(waveOutUnprepareHeader(output,&header,sizeof header)==MMSYSERR_NOERROR){
            waveOutClose(output);output=nullptr;header={};
        }
    }
    void play(Inv& api,Point source){
        finish();
        if(output)return;
        auto ear=api.try_call<Point>(n::CAMERA::GET_FINAL_RENDERED_CAM_COORD);
        auto rot=api.try_call<Point>(n::CAMERA::GET_FINAL_RENDERED_CAM_ROT,2);
        if(!ear||!rot||!vise::game::is_finite(*ear)||!vise::game::is_finite(*rot))return;
        float distance=gap(source,*ear);
        if(distance>18.f)return;
        float pan=std::clamp(((source.x-ear->x)*std::cos(rot->z)+(source.y-ear->y)*std::sin(rot->z))/std::max(1.f,distance),-1.f,1.f);
        float gain=6800.f/(1.f+.25f*distance);
        for(int frame=0;frame<Frames;++frame){
            float t=float(frame)/Rate,v=0;
            for(float onset:{.01f,.22f,.53f}){
                float dt=t-onset;
                if(dt>=0&&dt<.18f)v+=std::min(1.f,dt*450.f)*std::exp(-27.f*dt)*
                    (.72f*std::sin(584.f*dt)+.28f*std::sin(1062.f*dt));
            }
            samples[2*frame]=int16_t(v*gain*std::sqrt(.5f*(1.f-pan)));
            samples[2*frame+1]=int16_t(v*gain*std::sqrt(.5f*(1.f+pan)));
        }
        WAVEFORMATEX format{WAVE_FORMAT_PCM,2,Rate,Rate*4,4,16,0};
        if(waveOutOpen(&output,WAVE_MAPPER,&format,0,0,CALLBACK_NULL)!=MMSYSERR_NOERROR){output=nullptr;return;}
        header={};header.lpData=reinterpret_cast<char*>(samples.data());header.dwBufferLength=sizeof samples;
        if(waveOutPrepareHeader(output,&header,sizeof header)!=MMSYSERR_NOERROR){waveOutClose(output);output=nullptr;return;}
        if(waveOutWrite(output,&header,sizeof header)!=MMSYSERR_NOERROR)finish(true);
    }
};
class SyringeEffects {
    struct Subject {
        Handle ped{};uint64_t model{};Clock wake{};
        bool confirmed{},retried{},stirred{},seenOpen{};Handle storedCar{};
    };
    std::vector<Subject> subjects;
    TrunkKnock sound;
    Clock due{};
    static bool matches(Inv& api,const Subject& s){
        return patrol::alive(api,s.ped)&&api.call<uint64_t>(n::ENTITY::GET_ENTITY_MODEL,s.ped)==s.model;
    }
    static Handle container(Inv& api,Handle h){
        Handle parent=api.call<Handle>(n::ENTITY::GET_ENTITY_ATTACHED_TO,h);
        for(int i=0;i<3&&patrol::exists(api,parent);++i){
            if(api.call<bool>(n::ENTITY::IS_ENTITY_A_VEHICLE,parent))return parent;
            const auto next=api.call<Handle>(n::ENTITY::GET_ENTITY_ATTACHED_TO,parent);
            if(next==parent)break;
            parent=next;
        }
        if(api.call<bool>(n::PED::IS_PED_IN_ANY_VEHICLE,h,false))return patrol::carOf(api,h);
        return {};
    }
    static bool hasStored(Inv& api,Handle car,Handle ped){
        if(!patrol::exists(api,car))return false;
        std::array<Handle,24> contents{};
        auto view=api.call<uintptr_t>(n::ENTITY::_GET_STORED_ENTITIES_OF_ENTITY,car);
        auto count=copyResult(view,contents);
        return std::find(contents.begin(),contents.begin()+count,ped)!=contents.begin()+count;
    }
    static Handle storedIn(Inv& api,Subject& s){
        if(hasStored(api,s.storedCar,s.ped))return s.storedCar;
        // A trunk can own a cargo record without parenting its world entity.
        // Match the exact handle in the manifest, not just proximity to a car.
        for(auto car:patrol::nearby(api,patrol::pos(api,s.ped),5.5f,2)){
            if(car!=s.storedCar&&hasStored(api,car,s.ped)){s.storedCar=car;return car;}
        }
        s.storedCar={};return {};
    }
    static void wake(Inv& api,Handle h){
        api.invoke_void(n::TASK::_TASK_KNOCKED_OUT_SET_DURATION,h,0);
        api.invoke_void(n::PED::_REMOVE_KNOCKED_OUT_STATE,h);
    }
public:
    static constexpr int Duration=90000;
    bool active()const{return !subjects.empty()||sound.playing();}
    bool eligible(Inv& api,Handle h,Handle player)const{
        return h!=player&&patrol::exists(api,h)&&api.call<bool>(n::ENTITY::IS_ENTITY_A_PED,h)&&
            patrol::alive(api,h)&&api.call<bool>(n::PED::IS_PED_HUMAN,h)&&!api.call<bool>(n::PED::IS_PED_A_PLAYER,h)&&
            !api.call<bool>(n::ENTITY::IS_ENTITY_A_MISSION_ENTITY,h)&&!api.call<bool>(n::PED::IS_PED_IN_ANY_VEHICLE,h,false)&&
            !api.call<bool>(n::PED::WAS_PED_KNOCKED_OUT,h)&&
            std::none_of(subjects.begin(),subjects.end(),[&](const Subject& s){return s.ped==h;});
    }
    bool apply(Inv& api,Handle h,Handle player,Clock now){
        if(!eligible(api,h,player))return false;
        // The title owns the downed body, pickup prompts and trunk interactions.
        // Leave health, relationship groups, AI ownership and damage settings alone.
        if(!api.invoke_void(n::TASK::TASK_KNOCKED_OUT,h,Duration,false))return false;
        api.invoke_void(n::PED::_SET_KNOCKED_OUT_STATE,h,true,false);
        api.invoke_void(n::TASK::_TASK_KNOCKED_OUT_SET_DURATION,h,Duration);
        subjects.push_back({h,api.call<uint64_t>(n::ENTITY::GET_ENTITY_MODEL,h),now+Duration});
        return true;
    }
    void tick(Inv& api,UI& ui,Handle player,Clock now){
        sound.finish();
        if(subjects.empty()||now<due)return;
        due=now+200;
        std::erase_if(subjects,[&](Subject& s){
            if(!matches(api,s))return true;
            if(!s.confirmed){
                auto age=now-(s.wake-Duration);
                s.confirmed=api.call<bool>(n::PED::WAS_PED_KNOCKED_OUT,s.ped)||api.call<bool>(n::PED::IS_PED_RAGDOLL,s.ped);
                if(s.confirmed)patrol::toast(ui,"Syringe","NPC down.");
                else if(age>2600){
                    wake(api,s.ped);patrol::toast(ui,"Syringe","Hit registered. Knockout was not confirmed.");return true;
                }else if(age>850&&!s.retried){
                    s.retried=true;api.invoke_void(n::TASK::TASK_KNOCKED_OUT,s.ped,int(s.wake-now),false);
                    api.invoke_void(n::TASK::_TASK_KNOCKED_OUT_SET_DURATION,s.ped,int(s.wake-now));
                }
            }
            if(now+1200<s.wake)return false;
            auto car=container(api,s.ped);
            const bool carried=api.call<bool>(n::ENTITY::IS_ENTITY_ATTACHED_TO_ANY_PED,s.ped)||
                api.call<Handle>(n::PED::_GET_CHARACTER_CARRYING_PED,s.ped).valid();
            if(!car.valid()&&!carried)car=storedIn(api,s);
            const bool contained=car.valid()||api.call<bool>(n::ENTITY::IS_ENTITY_ATTACHED_TO_ANY_VEHICLE,s.ped);
            if(contained||carried){
                // Postpone the get-up task until the title releases the body.
                api.invoke_void(n::TASK::_TASK_KNOCKED_OUT_SET_DURATION,s.ped,1800);
                if(contained&&!s.stirred&&now>=s.wake){
                    sound.play(api,patrol::pos(api,car.valid()?car:s.ped));s.stirred=true;
                }
                if(s.stirred&&!s.seenOpen&&car.valid()&&gap(patrol::pos(api,player),patrol::pos(api,car))<6.f&&
                    api.call<float>(n::VEHICLE::GET_VEHICLE_DOOR_ANGLE_RATIO,car,5)>.15f){
                    s.seenOpen=true;patrol::toast(ui,"Syringe","The passenger is stirring.");
                }
                return false;
            }
            if(now<s.wake)return false;
            wake(api,s.ped);return true;
        });
    }
    void reset(Inv& api,bool sameWorld){
        if(sameWorld)for(const auto& s:subjects)if(matches(api,s)){
            // Do not start a stand-up animation inside an occupied carry slot.
            if(!api.call<bool>(n::ENTITY::IS_ENTITY_ATTACHED,s.ped)&&!container(api,s.ped).valid()&&!hasStored(api,s.storedCar,s.ped))wake(api,s.ped);
            else api.invoke_void(n::TASK::_TASK_KNOCKED_OUT_SET_DURATION,s.ped,2000);
        }
        subjects.clear();due=0;sound.finish(true);
    }
};
}
