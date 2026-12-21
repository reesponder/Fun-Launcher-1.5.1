#pragma once
#include "ClothingSites.hpp"

namespace story {
// Attach offsets use the bone's axes; the duffel's origin sits at the pouch,
// below the shoulder loop. Fit the actual streamed object on the current rig.
struct BagFit {
    using Frame=std::array<Point,3>;
    Handle owner{},object{};
    int phase{},bone=-1,passes{};
    Point angles{},offset{},base{};
    Frame axes{};
    Clock audit{};
    static Point sub(Point a,Point b){return {a.x-b.x,a.y-b.y,a.z-b.z};}
    static Point add(Point a,Point b){return {a.x+b.x,a.y+b.y,a.z+b.z};}
    static Point scale(Point a,float s){return {a.x*s,a.y*s,a.z*s};}
    static float dot(Point a,Point b){return a.x*b.x+a.y*b.y+a.z*b.z;}
    static Point project(const Frame& f,Point v){return {dot(f[0],v),dot(f[1],v),dot(f[2],v)};}
    static Point transform(const Frame& f,Point v){return add(add(scale(f[0],v.x),scale(f[1],v.y)),scale(f[2],v.z));}
    static float error(const Frame& a,const Frame& b){
        float e=0;for(int i=0;i<3;i++){auto d=sub(a[i],b[i]);e+=dot(d,d);}return e;
    }
    static Frame model(Point angles,const std::array<int,3>& order,int signs){
        Frame f={Point{1,0,0},Point{0,1,0},Point{0,0,1}};
        const float radians[]={angles.x,angles.y,angles.z};
        for(int axis:order){
            float r=radians[axis]*((signs&(1<<axis))?-1.f:1.f);
            const float c=std::cos(r),s=std::sin(r);
            int i=(axis+1)%3,j=(axis+2)%3;auto u=f[i],v=f[j];
            f[i]=add(scale(u,c),scale(v,s));f[j]=sub(scale(v,c),scale(u,s));
        }
        return f;
    }
    static Point solve(const Frame& target,const std::array<int,3>& order,int signs){
        Point best{};float loss=100.f;
        for(float start:{0.f,1.57f,-1.57f,3.14f}){
            Point guess{0,start,0};float current=error(model(guess,order,signs),target);
            for(float step:{1.57f,.78f,.39f,.18f,.08f,.035f,.015f}){
                for(int loop=0;loop<5;++loop){
                    bool improved=false;
                    for(int i=0;i<3;++i)for(float direction:{-1.f,1.f}){
                        auto next=guess;float& x=i==0?next.x:i==1?next.y:next.z;x+=step*direction;
                        float e=error(model(next,order,signs),target);
                        if(e+.00001f<current){current=e;guess=next;improved=true;}
                    }
                    if(!improved)break;
                }
            }
            if(current<loss){loss=current;best=guess;}
        }
        return best;
    }
    static Point local(Inv& api,Handle ped,Handle prop,Point p){
        auto world=api.call<Point>(n::ENTITY::GET_OFFSET_FROM_ENTITY_IN_WORLD_COORDS,prop,p);
        return api.call<Point>(n::ENTITY::GET_OFFSET_FROM_ENTITY_GIVEN_WORLD_COORDS,ped,world);
    }
    static Frame frame(Inv& api,Handle ped,Handle prop,Point root){
        return {sub(local(api,ped,prop,{1,0,0}),root),sub(local(api,ped,prop,{0,1,0}),root),sub(local(api,ped,prop,{0,0,1}),root)};
    }
    void pin(Inv& api,Point off,Point rot){
        api.invoke_void(n::ENTITY::ATTACH_ENTITY_TO_ENTITY,object,owner,bone,off,rot,false,false,false,false,2);
    }
    bool update(Inv& api,Handle ped,Handle prop,int index,Clock now,vise::Host log){
        if(ped!=owner||prop!=object||bone!=index){*this={};owner=ped;object=prop;bone=index;}
        const bool attached=api.call<bool>(n::ENTITY::IS_ENTITY_ATTACHED_TO_ENTITY,prop,ped);
        // Jason, gym_02a. The loop is part of the rigid prop. Keep the wide
        // face beside the left hip and the shoulder pad above the clavicle.
        constexpr Point target{-.207f,-.128f,.008f},tilt{-.025f,.328f,1.275f};
        if(phase==4 && attached && now<audit)return true;
        constexpr Point trial{.56f,-.81f,1.12f};
        if(phase==4){
            audit=now+1800;
            if(attached && (!patrolStanding(api,ped)||gap(local(api,ped,prop,{}),target)<.16f))return true;
            phase=0;passes=0;
        }
        if(!phase||!attached){
            api.invoke_void(n::ENTITY::SET_ENTITY_VISIBLE,prop,false);
            pin(api,{},{});phase=1;return false;
        }
        auto here=local(api,ped,prop,{});
        if(!vise::game::is_finite(here)||gap(here,{})>2.5f){phase=0;return false;}
        if(phase==1){
            base=here;axes=frame(api,ped,prop,here);
            pin(api,{},trial);phase=2;return false;
        }
        if(phase==2){
            auto measured=frame(api,ped,prop,here);
            for(auto& col:measured)col=project(axes,col);
            std::array<int,3> order{0,1,2},best=order;float loss=100.f;int signs=0;
            do{for(int sign=0;sign<8;++sign){
                float e=error(model(trial,order,sign),measured);
                if(e<loss){loss=e;best=order;signs=sign;}
            }}while(std::next_permutation(order.begin(),order.end()));
            // Convert the measured pose to the current rig's attachment axes.
            Frame upright=model(tilt,{2,1,0},0);
            for(auto& col:upright)col=project(axes,col);
            angles=solve(upright,best,signs);offset=project(axes,sub(target,base));
            pin(api,offset,angles);phase=3;return false;
        }
        // Some rigs interpret the displacement in the prop frame after rotation.
        // Measure the actual placement before displaying a freshly pinned bag.
        if(gap(here,target)>.025f && passes<2){
            auto err=sub(target,here);
            auto actual=sub(here,base);
            auto own=frame(api,ped,prop,here);
            auto& coord=gap(transform(axes,offset),actual)<=gap(transform(own,offset),actual)?axes:own;
            offset=add(offset,project(coord,err));++passes;pin(api,offset,angles);return false;
        }
        if(gap(here,target)>.135f){phase=0;passes=0;return false;}
        api.invoke_void(n::ENTITY::SET_ENTITY_VISIBLE,prop,true);
        char line[132];std::snprintf(line,sizeof line,"Clothing bag: left shoulder bone %d, pouch offset %.2f %.2f %.2f (error %.0f cm)",bone,here.x,here.y,here.z,gap(here,target)*100.f);log.log(VISE_LOG_INFO,line);
        phase=4;audit=now+1200;return true;
    }
    static bool patrolStanding(Inv& api,Handle ped){
        return !api.call<bool>(n::PED::IS_PED_IN_ANY_VEHICLE,ped,true,false,false)
            && api.call<float>(n::ENTITY::GET_ENTITY_SPEED,ped)<.4f;
    }
};
}
