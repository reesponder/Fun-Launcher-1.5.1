// Deterministic story and pause menu regression using the real SDK call layouts.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include "Crew.hpp"
#include "Menu.hpp"
#include <cassert>
#include <cstdio>
#include <map>
#include <string_view>

using namespace story;
constexpr uint64_t PedCreate=1,CarCreate=2,Give=3,Money=4;
struct EntityState{Handle id{};Point position{};uint64_t model{};bool car{},item{},battle{};Handle seatCar{};int seat=-9;};
std::map<uint64_t,EntityState> world;
struct Replies{uint32_t count,capacity,stride;};
struct alignas(16) Results{uint64_t reserved{};Replies info{0,32,16};char pad[20]{};Handle items[32]{};};
static_assert(offsetof(Results,items)==40);
Results nearby;
int64_t balance=15000;
uint64_t gen=1;
int mission=0,charges=0,attackPlayer=0,attackNpc=0;
bool indoorTest=false,blocked=false;
int navigationTasks=0;
vise_status_t VISE_CALL resolve(void*,vise_str_view_t name,uint64_t* id){
    auto s=std::string_view(name.data,name.len);
    *id=s=="VISE::_CREATE_PED"?PedCreate:s=="VISE::_CREATE_VEHICLE"?CarCreate:s=="VISE::_GIVE_ITEM_TO_PED"?Give:Money;
    return VISE_OK;
}
vise_status_t VISE_CALL simulate(void*,uint64_t id,vise_native_ctx_v1* c){
    auto& args=c->args;
    auto h=Handle{args[0],args[1]};
    auto f=[&](int i){return std::bit_cast<float>(uint32_t(args[i]));};
    auto p=[&](int i){return Point{f(i),std::bit_cast<float>(uint32_t(args[i]>>32)),f(i+1)};};
    auto& out=c->returns[0];c->return_count=1;out=0;
    auto handle=[&](Handle e){out=e.lo;c->returns[1]=e.hi;c->return_count=2;};
    auto asVec=[&](Point v){vise::NativeCall a;a.push_vec3(v);out=a.ctx.args[0];c->returns[1]=a.ctx.args[1];c->return_count=2;};
    if(id==n::PLAYER::PLAYER_PED_ID){handle({1,1});}
    else if(id==Money){const auto delta=int64_t(args[1]);if(delta){assert(delta==-10000);++charges;}balance+=delta;out=balance;}
    else if(id==PedCreate||id==CarCreate){
        auto key=world.rbegin()->first+1;world[key]={{key,1},p(1),args[0],id==CarCreate};out=1;
    }else if(id==n::PATH::GET_CLOSEST_VEHICLE_NODE_WITH_HEADING){
        if(indoorTest){
            *reinterpret_cast<vise::game::AlignedVec3*>(args[2])={f(0),100.f,p(0).x>121.f?23.f:10.f};
            *reinterpret_cast<float*>(args[3])=1.5707963f;out=1;return VISE_OK;
        }
        *reinterpret_cast<vise::game::AlignedVec3*>(args[2])={f(0),p(0).y,f(1)};*reinterpret_cast<float*>(args[3])=0;out=1;
    }else if(id==n::VEHICLE::GET_CLOSEST_VEHICLE||id==n::PED::GET_CLOSEST_PED){
        float best=f(2);Handle found{};
        for(auto& [key,e]:world){
            if(e.car!=(id==n::VEHICLE::GET_CLOSEST_VEHICLE) || (e.car&&e.model!=args[3]))continue;
            float d=gap(e.position,p(0));if(d<best){best=d;found=e.id;}
        }
        if(id==n::VEHICLE::GET_CLOSEST_VEHICLE)handle(found);else{*reinterpret_cast<Handle*>(args[5])=found;out=found.valid();}
    }else if(id==n::STREAMING::HAS_MODEL_LOADED||id==n::VEHICLE::IS_VEHICLE_SEAT_FREE)out=1;
    else if(id==n::ENTITY::DOES_ENTITY_EXIST)out=h.valid()&&world.count(h.lo);
    else if(id==n::VEHICLE::GET_VEHICLE_MODEL_NUMBER_OF_SEATS)out=indoorTest?4:5;
    else if(id==n::PED::GET_PED_NEARBY_PEDS){*reinterpret_cast<uintptr_t*>(args[2])=reinterpret_cast<uintptr_t>(&nearby);}
    else if(world.count(h.lo)){
        auto& e=world.at(h.lo);
        if(id==n::ENTITY::GET_ENTITY_MODEL)out=e.model;
        if(id==n::ENTITY::GET_ENTITY_COORDS)asVec(e.position);
        if(id==n::ENTITY::SET_ENTITY_COORDS_NO_OFFSET)e.position=p(2);
        if(id==n::INTERIOR::GET_INTERIOR_FROM_ENTITY)out=indoorTest&&e.position.y>104?12:0;
        if(id==n::TASK::TASK_GO_TO_COORD_ANY_MEANS){++navigationTasks;if(!blocked)e.position=p(2);}
        if(id==n::TASK::TASK_VEHICLE_PARK){
            auto& v=world.at(args[2]);v.position=p(4);for(auto& [k,r]:world)if(r.seatCar==v.id)r.position=v.position;
        }
        if(id==Give){e.item=true;out=1;}
        if(id==n::WEAPON::HAS_PED_GOT_WEAPON)out=e.item;
        if(id==n::PED::IS_PED_HUMAN)out=!e.car;
        if(id==n::PED::IS_PED_A_PLAYER)out=h.lo==1;
        if(id==n::PED::IS_PED_IN_ANY_VEHICLE)out=e.seatCar.valid();
        if(id==n::PED::SET_PED_INTO_VEHICLE||id==n::TASK::TASK_ENTER_VEHICLE){
            e.seatCar={args[2],args[3]};e.seat=int(args[id==n::TASK::TASK_ENTER_VEHICLE?5:4]);e.position=world.at(args[2]).position;
        }
        if(id==n::VEHICLE::GET_PED_IN_VEHICLE_SEAT){
            for(auto& [k,r]:world)if(r.seatCar==h&&r.seat==int(args[2])){handle(r.id);break;}
        }
        if(id==n::TASK::TASK_VEHICLE_DRIVE_TO_COORD){
            auto& v=world.at(args[2]);v.position=p(4);for(auto& [k,r]:world)if(r.seatCar==v.id)r.position=v.position;
        }
        if(id==n::TASK::TASK_LEAVE_ANY_VEHICLE)e.seatCar={};
        if(id==n::TASK::TASK_GO_TO_ENTITY)e.position=world.at(args[2]).position;
        if(id==n::TASK::TASK_COMBAT_PED){
            assert(e.item);if(args[2]==1)++attackPlayer;else {assert(args[2]==2);++attackNpc;}e.battle=true;
        }
        if(id==n::PED::IS_PED_IN_COMBAT)out=e.battle;
    }
    return VISE_OK;
}
int main(){
    vise_host_api_v1 host{};host.size=sizeof host;host.abi_major=VISE_ABI_MAJOR;host.abi_minor=VISE_ABI_MINOR;
    host.resolve_native_name=resolve;host.invoke_native=simulate;
    host.query_capability=[](void*,vise_str_view_t,int32_t* b){*b=1;return VISE_OK;};
    UI ui{};
    ui.save_data_get=[](void*,const char*,uint64_t* g,char*,uint32_t,uint32_t*,int32_t*){*g=gen;return VISE_OK;};
    ui.mission_flag_get=[](void*,int32_t* flag){*flag=mission;return VISE_OK;};
    for(int run=0;run<7;++run){
        Crew c;c.setup(vise::Host(&host),&ui);world.clear();world[1]={{1,1},{100,100,10},100};world[2]={{2,1},{101,103,10},101};
        world[3]={{3,1},{140.01f,100,10},101};nearby.info.count=3;for(int j=0;j<3;++j)nearby.items[j]=world.at(j+1).id;
        indoorTest=run>=5;blocked=run==6;navigationTasks=0;
        if(indoorTest){
            c.observe(1000);world[1].position={100,106,10};c.observe(2000);world[1].position={100,112,10};c.observe(3000);
            world[2].position={140,112,10};world[3].position={140.01f,112,10};
        }
        balance=9999;assert(!strcmp(c.call(1),"You need $10,000 cash to call.")&&c.idle());
        balance=15000;charges=attackPlayer=attackNpc=0;c.selected=(run%2)?Crew::Smg:Crew::Knife;
        assert(!strcmp(c.call(1),"Dispatched. Two vans are on the way."));assert(!c.idle());
        c.call(10);assert(charges==0);
        bool collection=false;
        for(Clock t=101;t<=390100&&!c.idle();t+=100){
            if(run==2&&t==5001)++gen;
            if(run==3&&t==5001)mission=1;
            if(c.phase==Crew::Phase::Pay){collection=true;if(run==4)balance=3200;}
            bool pay=c.phase==Crew::Phase::Pay&&(run==0||run==4||run==5);
            c.tick(t,pay);
        }
        assert(c.idle());assert((run<2||run==4||run==5)==collection);
        if(indoorTest){assert(navigationTasks>0);if(blocked)assert(attackNpc==0);}
        if(collection){assert(attackNpc>0 && world.size()==15);}
        assert(charges==(run==0||run==5));assert((attackPlayer>0)==(run==1||run==4));
        if(run==0)assert(balance==5000);
        mission=0;
    }
    Menu m;Snapshot s;s.online=true;s.lineage=2;
    for(int i=0;i<5;++i){
        m.go(Tab::Home,i);m.input(Input::Select,s);auto page=m.render(s);assert(page.body[0]);
        for(int j=0;j<m.size();++j)m.input(Input::Next,s);
        assert(m.cursor==0);m.input(Input::Back,s);assert(m.tab==Tab::Home&&m.cursor==i);
    }
    m.go(Tab::Wallet);m.input(Input::Select,s);assert(m.tab==Tab::ConfirmCash);
    assert(m.input(Input::Select,s)==Action::Cash);
    puts("PASS: seven story scenarios, indoor route and obstructed entrance, exactly 40m vs 40.01m, funds gate, duplicate call, two vans, ten actors, both loadouts, single debit, timeout, insufficient funds, save/mission change and pause navigation.");
}
