#pragma once
// Part of FunArrival. All native calls run from the SDK script tick, never the
// synchronous spawn filter. Independent of Fun.asi and the player's save file.
namespace garage {
using Handle = vise::NativeHandle;
using Clock = ULONGLONG;
using Map = vise::game::Map;
using Vehicle = vise::game::Vehicle;
using Roads = vise::game::Pathfind;
constexpr uint64_t ganado = 0x65A46D35B8A9CFADULL;
constexpr uint64_t hellfire = 0x1E4C5B339626C217ULL;
constexpr uint64_t doubleT = 0xBBE573F0B7DA49A8ULL;
constexpr Vec3 house{-2350.f,-5536.60f,7.10f};
constexpr Vec3 keys{-2395.406f,-5663.823f,3.126f};
constexpr Vec3 porch{-2351.60f,-5522.80f,8.40f};
inline float gap(Vec3 a, Vec3 b) {
    return std::hypot(a.x-b.x,a.y-b.y);
}
inline bool within(Vec3 a, Vec3 b, float radius, float height=4.5f) {
    return gap(a,b)<=radius && std::abs(a.z-b.z)<=height;
}
inline bool finite(Vec3 p) {
    return std::isfinite(p.x) && std::isfinite(p.y) && std::isfinite(p.z) &&
        std::abs(p.x)<30000 && std::abs(p.y)<30000 && std::abs(p.z)<4000;
}
inline bool driveway(Vec3 p) {
    return within(p,keys,6) || within(p,house,10) || within(p,porch,7);
}
inline uint64_t model(Handle h) {
    return h.valid() && Entity(inv,h).exists() ?
        inv.call<uint64_t>(n::ENTITY::GET_ENTITY_MODEL,h) : 0;
}
inline bool empty(Handle h) {
    auto driver=inv.try_call<Handle>(n::VEHICLE::GET_PED_IN_VEHICLE_SEAT,h,-1);
    auto count=inv.try_call<int>(n::VEHICLE::GET_VEHICLE_NUMBER_OF_PASSENGERS,h);
    return driver && !driver->valid() && count && *count==0;
}
// DOES_BLIP_EXIST is scoped to the currently executing story script. Garage
// coordinate blips live in world space, where GET_BLIP_COORDS works across scripts.
inline std::optional<Vec3> markerCoordinates(int id) {
    vise::NativeCall call;
    if(!id || !call.push_i32(id) || host.invoke_native(n::MAP::GET_BLIP_COORDS,call)!=VISE_OK ||
       call.ctx.return_count<2)return {};
    const auto point=call.return_vec3();
    return finite(point)?std::optional<Vec3>(point):std::nullopt;
}
inline bool nonzero(Vec3 p){return p.x!=0.f || p.y!=0.f || p.z!=0.f;}
inline bool knownMarker(int id) {
    const auto p=markerCoordinates(id);
    return (p && nonzero(*p)) || (id && Map(inv).does_blip_exist(id));
}
inline int marker(Handle h) {
    int b=inv.call<int>(n::MAP::GET_BLIP_FROM_ENTITY,h,0);
    return knownMarker(b)?b:0;
}
inline bool parked(Handle h) {
    return empty(h) && !Entity(inv,h).is_entity_dead() &&
        inv.try_call<float>(n::ENTITY::GET_ENTITY_SPEED,h).value_or(99.f)<.45f &&
        !inv.call<bool>(n::ENTITY::IS_ENTITY_ATTACHED,h) &&
        !inv.call<bool>(n::ENTITY::IS_ENTITY_IN_AIR,h);
}

// A failed enumeration is not evidence that a parking space is empty.
using List = std::vector<Handle>;
inline std::optional<List> nearby(Vec3 at,float radius,int kind) {
    auto id=inv.try_call<int>(n::ITEMSETS::CREATE_ITEMSET,true);
    if(!id || !inv.call<bool>(n::ITEMSETS::IS_ITEMSET_VALID,*id))return {};
    struct Cleanup {
        int id;
        ~Cleanup(){inv.invoke_void(n::ITEMSETS::DESTROY_ITEMSET,id);}
    } cleanup{*id};
    if(inv.try_call<int>(n::ENTITY::_GET_ENTITIES_NEAR_POINT,at,radius,*id,kind).value_or(-1)<0)
        return {};
    int count=inv.try_call<int>(n::ITEMSETS::GET_ITEMSET_SIZE,*id).value_or(-1);
    if(count<0 || count>192)return {};
    List result;
    result.reserve(count);
    for(int i=0;i<count;++i) {
        auto ref=inv.try_call<int>(n::ITEMSETS::GET_INDEXED_ITEM_IN_ITEMSET,i,*id);
        if(!ref)return {};
        auto h=inv.try_call<Handle>(kind==2 ? n::MISC::_GET_VEHICLE_FROM_INDEXED_ITEM :
                                            n::MISC::_GET_PED_FROM_INDEXED_ITEM,*ref);
        if(!h || !h->valid())return {};
        if(Entity(inv,*h).exists())result.push_back(*h);
    }
    return result;
}

struct Space { Vec3 pos; float heading; };
inline Vec3 offset(Vec3 p,float yaw,float along,float across) {
    return {p.x-std::sin(yaw)*along+std::cos(yaw)*across,
            p.y+std::cos(yaw)*along+std::sin(yaw)*across,p.z};
}
inline std::optional<float> surface(Vec3 p) {
    auto hit=World(inv).ground_z_and_normal({p.x,p.y,p.z+3.2f});
    if(!hit || !std::isfinite(hit->z) || !std::isfinite(hit->normal.z) ||
       hit->normal.z<.91f || std::abs(hit->z-p.z)>3.2f)return {};
    p.z=hit->z+2;
    alignas(16) float water[4]{};
    auto wet=inv.try_call<bool>(n::WATER::GET_WATER_HEIGHT_NO_WAVES,p,&water[0]);
    if(!wet || (*wet && (!std::isfinite(water[0]) || water[0]>hit->z+.04f)))return {};
    return hit->z;
}

// Try shoulder pairs in the road heading, then a short ring on dry open ground.
// The ring covers grass, dirt and non-road starts such as Mount Kalaga.
inline std::optional<Space> candidate(Vec3 center,Vec3 actor,int index,bool bike) {
    Space s{};
    if(index<8) {
        auto node=Roads(inv).closest_vehicle_node(center);
        if(!node || !finite(node->pos) || !std::isfinite(node->heading_rad) ||
            !within(node->pos,center,17,3.2f))return {};
        constexpr float along[]={0.f,6.f,-6.f,0.f};
        float side=index%2 ? -1.f : 1.f;
        s.heading=node->heading_rad+(side<0 ? 3.14159265f : 0.f);
        s.pos=offset(node->pos,node->heading_rad,along[index/2],side*(index>=6?7.2f:5.2f));
    } else {
        const int i=index-8;
        const float yaw=float((i*5)%12)*.52359878f+(i>=12?.26179939f:0.f);
        s.pos=offset(center,yaw,i>=12?11.2f:(bike?5.4f:7.6f),0);
        s.heading=yaw+1.57079633f;
    }
    if(!within(s.pos,center,21) || gap(actor,s.pos)<(bike?2.8f:4.0f))return {};
    const auto floor=surface(s.pos);
    if(!floor)return {};
    s.pos.z=*floor+.4f;
    if(!inv.call<bool>(n::ENTITY::HAS_COLLISION_LOADED_AROUND_POSITION,s.pos) ||
        Roads(inv).is_point_on_road(s.pos))return {};
    auto cars=nearby(s.pos,bike?3.5f:5.2f,2);
    if(!cars || !cars->empty())return {};
    auto people=nearby(s.pos,bike?1.9f:3.1f,1);
    if(!people || !people->empty())return {};
    const float length=bike?1.25f:2.55f, width=bike?.53f:1.04f;
    for(float side : {-1.f,1.f}) {
        auto a=offset(s.pos,s.heading,-length,side*width);
        auto b=offset(s.pos,s.heading,length,-side*width);
        for(auto point:{a,b}) {
            auto ground=surface(point);
            if(!ground || std::abs(*floor-*ground)>(bike?.36f:.55f))return {};
        }
        a.z=b.z=*floor+.89f;
        auto ray=World(inv).raycast(a,b);
        if(ray && ray->hit)return {};
    }
    return s;
}

// The game draws these through its own map and radar. Keep entity blips and
// coordinate blips mutually exclusive while the streaming system swaps handles.
inline vise_gameui_api_v1 ui{};
inline bool bindMap() {
    if(ui.map_style_add) return true;
    auto module=GetModuleHandleW(L"vise_core.dll");
    auto query=module?GetProcAddress(module,"vise_core_get_gameui_api"):nullptr;
    using Query=int(VISE_CALL*)(void*,uint32_t);
    return query && std::bit_cast<Query>(query)(&ui,sizeof ui) && ui.map_style_add;
}
struct Legend {
    uint32_t style{},sprite{},label{};
    void init(bool bike) {
        if(style || !bindMap()) return;
        const char* name=bike?"FUN_PERSONAL_MOTORCYCLE":"FUN_PERSONAL_CAR";
        vise_gameui_map_style_v1 desc{};
        desc.size=sizeof desc;
        desc.name=name;
        if(!label && ui.text_key) ui.text_key(ui.ctx,bike?"Jason's Double-T":"Jason's Gauntlet Hellfire",&label);
        // Prefer a title-defined icon for exactly this vehicle class.
        for(auto parent:{bike?"BLIP_STYLE_PERSONAL_BIKE":"BLIP_STYLE_PERSONAL_CAR",
                         bike?"BLIP_STYLE_PLAYER_MOTORCYCLE":"BLIP_STYLE_PLAYER_CAR"}) {
            desc.parent_style=vise::game::joaat32(parent);
            if(ui.map_style_add(ui.ctx,&desc,&style)==VISE_OK && style) return;
        }
        desc.parent_style=0;
        if(!sprite && ui.map_sprite_add) {
            std::array<uint8_t,40*40*4> pixels{};
            for(int y=0;y<40;++y) for(int x=0;x<40;++x) {
                int dx=x-20,dy=y-20;
                auto wheel=[&](int cx){int r=(x-cx)*(x-cx)+(y-25)*(y-25);return r>=12 && r<=34;};
                bool ink=bike?(wheel(9)||wheel(31)||
                    (x>=9 && x<=21 && std::abs(y-(26-(x-9)/2))<2)||
                    (x>=15 && x<=24 && y>=17 && y<=21)||
                    (x>=24 && x<=32 && std::abs(y-(12+(x-24)*2))<2)||
                    (x>=21 && x<=26 && y>=12 && y<=15)):
                    ((std::abs(dx)<=6 && std::abs(dy)<=14)||
                    (std::abs(dx)<=9 && std::abs(dy)<=10)||
                    (std::abs(dx)<=11 && dy>=-4 && dy<=-2));
                if(!bike && std::abs(dx)<6 && (dy==-5 || dy==-4 || dy==7)) ink=false;
                if(ink)std::fill_n(&pixels[4*(y*40+x)],4,255);
            }
            vise_gameui_map_sprite_v1 icon{};
            icon.size=sizeof icon; icon.name=name; icon.rgba=pixels.data();
            icon.width=icon.height=40; icon.shape=VISE_GAMEUI_MAP_SPRITE_FRAME_NONE;
            ui.map_sprite_add(ui.ctx,&icon,&sprite);
        }
        if(sprite) {
            desc.sprite=sprite;
            ui.map_style_add(ui.ctx,&desc,&style);
        }
    }
    void close() {
        if(style && ui.map_style_remove) ui.map_style_remove(ui.ctx,style);
        if(sprite && ui.map_sprite_remove) ui.map_sprite_remove(ui.ctx,sprite);
        if(label && ui.text_key_release) ui.text_key_release(ui.ctx,label);
        *this={};
    }
};
struct Slot {
    uint64_t hash;
    const char* name;
    Handle handle{};
    int blip{},stockMarker{};
    Legend legend{};
    bool locationMarker{},occupiedByJason{},removing{};
    Vec3 markerPosition{};
    bool requested{},hasLast{},waiting{},fromFilter{},wasDriven{},savedSpot{};
    Vec3 last{},expected{},saved{};
    Clock queued{},nextTry{},nextRequest{},lastCheck{},nextMarker{},confirmAt{},lateUntil{};
    int cursor{};
    List before{};
    bool live()const{return handle.valid();}
    bool bike()const{return hash==doubleT;}
    void log(const char* what, Vec3 p)const {
        char line[220];
        std::snprintf(line,sizeof line,"Fun Garage: %s %s (%.2f %.2f %.2f)",name,what,p.x,p.y,p.z);
        host.log(VISE_LOG_INFO,line);
    }
    // Keep only an on-foot parking hint. Never serialize handles or edit a GTA save.
    bool locationPath(wchar_t (&path)[MAX_PATH])const {
        wchar_t root[MAX_PATH]{};
        DWORD len=GetEnvironmentVariableW(L"LOCALAPPDATA",root,MAX_PATH);
        if(!len || len>=MAX_PATH-44)return false;
        std::swprintf(path,MAX_PATH,L"%ls\\FunGarage-%ls-v1.txt",root,bike()?L"double":L"gauntlet4");
        return true;
    }
    void readPark() {
        wchar_t path[MAX_PATH]{};
        if(!locationPath(path))return;
        auto file=_wfopen(path,L"rb");
        if(!file)return;
        int x{},y{},z{};
        int nread=std::fscanf(file,"FUN1 %8d %8d %8d",&x,&y,&z);
        std::fclose(file);
        if(nread!=3)return;
        const Vec3 point{x*.01f,y*.01f,z*.01f};
        if(!finite(point))return;
        last=saved=point;
        hasLast=savedSpot=true;
    }
    void remember(Handle riding, Handle ped) {
        if(!live())return;
        if(riding==handle) {
            if(inv.call<Handle>(n::VEHICLE::GET_PED_IN_VEHICLE_SEAT,handle,-1)==ped)wasDriven=true;
            return;
        }
        if(!wasDriven || !parked(handle))return;
        wasDriven=false;
        if(!finite(last) || (savedSpot && within(last,saved,1.f,1.f)))return;
        saved=last;
        savedSpot=true;
        wchar_t path[MAX_PATH]{},tmp[MAX_PATH]{};
        if(!locationPath(path))return;
        std::swprintf(tmp,MAX_PATH,L"%ls.tmp",path);
        auto file=_wfopen(tmp,L"wb");
        if(!file)return;
        const bool ok=std::fprintf(file,"FUN1 %d %d %d\n",int(std::round(saved.x*100)),
            int(std::round(saved.y*100)),int(std::round(saved.z*100)))>0;
        if(std::fclose(file) || !ok || !MoveFileExW(tmp,path,MOVEFILE_REPLACE_EXISTING))
            DeleteFileW(tmp);
        else log("parked by Jason",saved);
    }
    bool load(Clock now) {
        Streaming stream(inv);
        if(!requested || now>=nextRequest) {
            if(!requested || !stream.has_model_loaded(hash)) {
                requested=stream.request_model(hash);
            }
            nextRequest=now+1600;
        }
        return stream.has_model_loaded(hash);
    }
    void release() {
        if(requested)Streaming(inv).release_model(hash);
        requested=false;
    }
    const char* markerHandoffKey()const {
        return bike()?"FUN_GARAGE_BIKE_MARKER":"FUN_GARAGE_CAR_MARKER";
    }
    void saveMarker() const {
        char data[160]{};
        if(blip)std::snprintf(data,sizeof data,"%d %.5f %.5f %.5f",blip,
                              markerPosition.x,markerPosition.y,markerPosition.z);
        SetEnvironmentVariableA(markerHandoffKey(),blip?data:nullptr);
    }
    void resumeMarker() {
        char data[160]{};
        DWORD length=GetEnvironmentVariableA(markerHandoffKey(),data,sizeof data);
        if(!length || length>=sizeof data)return;
        SetEnvironmentVariableA(markerHandoffKey(),nullptr);
        int id{}; Vec3 p{};
        if(std::sscanf(data,"%d %f %f %f",&id,&p.x,&p.y,&p.z)!=4 || !id || !finite(p))return;
        blip=id;
        markerPosition=p;
        locationMarker=true;
        log("map icon retained on reload",p);
    }
    void markerLog(const char* operation,int id,Vec3 p)const {
        char info[112];
        std::snprintf(info,sizeof info,"%s [id=%d]",operation,id);
        log(info,p);
    }
    void retryRemoval() {
        if(!removing || !blip)return;
        const int id=blip;
        // The native may leave its argument intact in another script context.
        // Never give up our only reference until the global lookup confirms removal.
        int argument=id;
        Map(inv).remove_blip(argument);
        const auto p=markerCoordinates(id);
        if(!p || nonzero(*p))return;
        const auto stillOwned=inv.try_call<bool>(n::MAP::DOES_BLIP_EXIST,id);
        if(!stillOwned || *stillOwned)return;
        blip=0;
        removing=false;
        markerLog("map icon removal confirmed",id,markerPosition);
    }
    void hideMarker() {
        if(!blip || removing)return;
        removing=true;
        retryRemoval();
    }
    void track(Clock now) {
        const auto ped=inv.call<Handle>(n::PLAYER::PLAYER_PED_ID);
        const bool seated=live() && ped.valid() &&
            inv.call<bool>(n::PED::IS_PED_SITTING_IN_VEHICLE,ped,handle);
        if(seated!=occupiedByJason) {
            occupiedByJason=seated;
            nextMarker=0;
            log(seated?"Jason seated, hiding vehicle icon":"Jason left, restoring vehicle icon",last);
        }
        if(seated || knownMarker(stockMarker)) {hideMarker();return;}
        if(now<nextMarker || !hasLast)return;
        nextMarker=now+(live()?450:3500);
        // If Jason gets off before another script released the marker, reuse
        // the existing marker instead of allocating a second one.
        removing=false;
        legend.init(bike());
        if(!legend.style)return;
        if(blip) {
            const auto actual=markerCoordinates(blip);
            if(!actual)return;
            if(nonzero(*actual) || Map(inv).does_blip_exist(blip)) {
                if(!within(*actual,last,.25f,.25f)) {
                    inv.call<bool>(n::MAP::SET_BLIP_COORDS,blip,last);
                    const auto moved=markerCoordinates(blip);
                    if(!moved || !within(*moved,last,.25f,.25f))return;
                    markerPosition=*moved;
                }
                if(locationMarker && live())markerLog("map icon follows parked vehicle",blip,last);
                locationMarker=!live();
                return;
            }
            blip=0;
        }
        locationMarker=!live();
        blip=Map(inv).add_blip_for_coords(legend.style,last);
        if(!blip)return;
        markerPosition=last;
        if(legend.label)inv.invoke_void(n::MAP::_BLIP_SET_TEXT_BY_HASH,blip,legend.label);
        markerLog("map icon created",blip,last);
    }
    void ownership() {
        const auto h=handle;
        const bool owner=inv.invoke_void(n::VEHICLE::SET_VEHICLE_HAS_BEEN_OWNED_BY_PLAYER,h,true);
        const bool clean=inv.invoke_void(n::VEHICLE::SET_VEHICLE_IS_STOLEN,h,false);
        const bool keysOk=inv.invoke_void(n::VEHICLE::SET_VEHICLE_NEEDS_TO_BE_HOTWIRED,h,false);
        const bool unlock=Vehicle(inv,h).set_doors_locked(1);
        const bool tracked=inv.invoke_void(n::VEHICLE::_SET_VEHICLE_TRACKED_FOR_PLAYER,h,true);
        if(!(owner && clean && keysOk && unlock && tracked))
            log("one or more ownership calls unavailable",last);
    }
    void acquire(Handle h,bool created,Clock now) {
        handle=h;
        last=Entity(inv,h).coords();
        hasLast=true;
        waiting=false;
        before.clear();
        cursor=0;
        const Vehicle v(inv,h);
        if(created && parked(h)) {
            v.set_on_ground_properly();
            v.set_engine_on(false,true,false);
        }
        ownership();
        confirmAt=now+2200;
        lateUntil=0;
        log(created?"parking spawn confirmed":(fromFilter?"model replacement confirmed":"existing vehicle matched"),last);
        nextMarker=0;
        track(now);
        if(bike())release();
    }
    void refresh(Clock now) {
        if(!live()){track(now);return;}
        if(model(handle)!=hash || Entity(inv,handle).is_entity_dead()) {
            log("unloaded or destroyed",last);
            handle={};
            wasDriven=false;
            if(savedSpot)last=saved;
            nextTry=now+8000;
            return;
        }
        const auto p=Entity(inv,handle).coords();
        if(finite(p))last=p;
        if(confirmAt && now>=confirmAt) {
            confirmAt=0;
            if(empty(handle))ownership();
        }
        track(now);
    }
    void expect(Vec3 p,Clock now,bool filter) {
        expected=p;
        queued=now;
        lateUntil=0;
        lastCheck=0;
        waiting=true;
        fromFilter=filter;
        if(filter)before.clear();
    }
    void poll(Clock now, Handle riding,Vec3 actor) {
        if(live() || (!waiting && now>=lateUntil) || now<lastCheck)return;
        if(!within(expected,actor,90,25)) {
            waiting=false;
            lateUntil=0;
            before.clear();
            if(bike())release();
            log("out of streaming range, parking query cancelled",expected);
            return;
        }
        lastCheck=now+(waiting?(now-queued<3200?180:750):1600);
        auto vehicles=nearby(expected,4.2f,2);
        if(vehicles)for(auto h:*vehicles) {
            if(model(h)!=hash || Entity(inv,h).is_entity_dead() ||
                std::find(before.begin(),before.end(),h)!=before.end())continue;
            if(h!=riding && !empty(h))continue;
            if(!within(Entity(inv,h).coords(),expected,3.2f,2.4f))continue;
            acquire(h,!fromFilter,now);
            return;
        }
        if(waiting && now-queued>16000) {
            waiting=false;
            log("request not confirmed, backing off",expected);
            lateUntil=nextTry=now+14000;
            if(bike())release();
        }
    }
    bool place(Vec3 center,Vec3 actor,Clock now,uint64_t create,const Vec3* reserved=nullptr) {
        if(live() || waiting || !create || now<nextTry || !load(now))return false;
        // Bound synchronous geometry work to a single candidate each tick.
        auto spot=candidate(center,actor,cursor++,bike());
        if(cursor==32) {
            cursor=0;
            nextTry=now+10000;
            if(!spot)log("no safe space yet, retrying later",center);
        }
        if(!spot || (reserved && within(spot->pos,*reserved,4.6f)))return false;
        auto prior=nearby(spot->pos,12.f,2);
        if(!prior)return false;
        before=std::move(*prior);
        if(inv.call<int>(create,hash,spot->pos,spot->heading)!=1) {
            log("vehicle queue unavailable",spot->pos);
            nextTry=now+3500;
            before.clear();
            return false;
        }
        expect(spot->pos,now,false);
        log("parking requested",spot->pos);
        return true;
    }
};

// If a parked truck was already streamed before VISE initialized, never delete
// it or take a story entity away from a mission. Only temporarily mask an idle,
// marked, non-mission pickup at a known personal parking space once the new
// car exists. Restore its previous state on any change of ownership/context.
struct Original {
    Handle h{};
    bool hidden{},wasFrozen{},hadNoCollision{};
    int storyMarker{};
    void restore() {
        if(hidden && model(h)==ganado) {
            Entity truck(inv,h);
            if(storyMarker && Map(inv).does_blip_exist(storyMarker))
                inv.call<int>(n::MAP::_BLIP_SET_ATTACHED_ENTITY,storyMarker,h,0u,0,false);
            truck.set_entity_collision(!hadNoCollision,true);
            truck.set_visible(true);
            truck.freeze_entity_position(wasFrozen);
        }
        hidden=false;
        storyMarker=0;
    }
    void reset(){restore(); h={};}
    void reconcile(Handle replacement,Handle ped) {
        if(!h.valid())return;
        if(model(h)!=ganado){reset();return;}
        const Entity truck(inv,h);
        int32_t mission=1;
        const bool freeRoam=bindMap() && ui.mission_flag_get &&
            ui.mission_flag_get(ui.ctx,&mission)==VISE_OK && !mission;
        const bool exact=within(truck.coords(),keys,2.4f,1.5f);
        if(!replacement.valid() || !freeRoam || !driveway(truck.coords()) || (!exact && !storyMarker && !marker(h)) ||
            !(hidden?empty(h):parked(h)) ||
            (inv.call<bool>(n::PED::IS_PED_GETTING_INTO_A_VEHICLE,ped) &&
                inv.call<Handle>(n::PED::GET_VEHICLE_PED_IS_ENTERING,ped,false)==h)) {
            restore();
            return;
        }
        if(hidden)return;
        if(!inv.call<bool>(n::ENTITY::IS_ENTITY_VISIBLE,h))return;
        auto frozen=inv.try_call<bool>(n::ENTITY::_IS_ENTITY_FROZEN,h);
        auto noCollision=inv.try_call<bool>(n::ENTITY::GET_ENTITY_COLLISION_DISABLED,h);
        if(!frozen || !noCollision || !truck.freeze_entity_position(true))return;
        wasFrozen=*frozen;
        hadNoCollision=*noCollision;
        hidden=true;
        if(!truck.set_entity_collision(false,true) || !truck.set_visible(false)){restore();return;}
        const int source=marker(h);
        if(source) {
            inv.call<int>(n::MAP::_BLIP_SET_ATTACHED_ENTITY,source,replacement,0u,0,false);
            if(marker(replacement)==source)storyMarker=source;
        }
        host.log(VISE_LOG_INFO,storyMarker?"Fun Garage: story marker transferred from personal Ganado":
            "Fun Garage: parked personal Ganado masked during free roam");
    }
};

struct Fleet {
    Slot car{hellfire,"Gauntlet Hellfire"},bike{doubleT,"Double-T"};
    Original original{};
    uint64_t create{};
    vise_handle_t subscription{};
    Handle protagonist{};
    Vec3 custom{},base{},parking{};
    std::optional<Vec3> storyStart;
    Clock next{},nextPulse{},nextScan{},since{},parkUntil{},resolveAt{};
    bool selected{},haveBase{},subscribed{},triedResolve{},enabled{};

    static void VISE_CALL replaced(void* user,vise_str_view_t,vise_str_view_t msg) {
        if(!msg.data || !msg.len || msg.len>90)return;
        char line[96]{};
        std::memcpy(line,msg.data,msg.len);
        int x{},y{},z{};
        if(std::sscanf(line+(line[0]=='"'),"%d %d %d",&x,&y,&z)!=3)return;
        Vec3 p{x*.01f,y*.01f,z*.01f};
        auto& self=*static_cast<Fleet*>(user);
        if(finite(p) && !self.car.live() && !self.car.waiting)
            self.car.expect(p,GetTickCount64(),true);
    }
    void resume() {
        char hint[320]{};
        // Hot-reload state only lives in this VODKA process. The optional
        // PID-specific handoff is consumed once when upgrading older builds.
        if(!GetEnvironmentVariableA("FUN_GARAGE_HANDOFF",hint,sizeof hint)) {
            wchar_t path[MAX_PATH]{},root[MAX_PATH]{};
            const DWORD size=GetTempPathW(MAX_PATH,root);
            if(!size || size>MAX_PATH-40)return;
            std::swprintf(path,MAX_PATH,L"%lsFunGarage-%lu.resume",root,GetCurrentProcessId());
            auto f=_wfopen(path,L"rb");
            if(!f)return;
            const bool read=std::fgets(hint,sizeof hint,f)!=nullptr;
            std::fclose(f); DeleteFileW(path);
            if(!read)return;
        }
        SetEnvironmentVariableA("FUN_GARAGE_HANDOFF",nullptr);
        int useBase=0,hasCar=0,hasBike=0;
        Vec3 anchor{},c{},b{};
        if(std::sscanf(hint,"%d %f %f %f %d %f %f %f %d %f %f %f",&useBase,&anchor.x,&anchor.y,&anchor.z,
            &hasCar,&c.x,&c.y,&c.z,&hasBike,&b.x,&b.y,&b.z)!=12 || !finite(anchor)||!finite(c)||!finite(b))return;
        if(useBase)arrived(anchor);
        if(hasCar){car.last=c;car.hasLast=true;}
        if(hasBike){bike.last=b;bike.hasLast=true;}
        host.log(VISE_LOG_INFO,"Fun Garage: recovering this session's parked vehicles");
    }
    void handoff() {
        char hint[320]{};
        std::snprintf(hint,sizeof hint,"%d %.3f %.3f %.3f %d %.3f %.3f %.3f %d %.3f %.3f %.3f",
            int(selected),custom.x,custom.y,custom.z,int(car.hasLast),car.last.x,car.last.y,car.last.z,
            int(bike.hasLast),bike.last.x,bike.last.y,bike.last.z);
        SetEnvironmentVariableA("FUN_GARAGE_HANDOFF",hint);
    }
    void start() {
        enabled=true;
        car.readPark();
        bike.readPark();
        resume();
        car.resumeMarker(); bike.resumeMarker();
        if(host.has_events())subscribed=host.subscribe_event("fun:hellfire",replaced,this,&subscription)==VISE_OK;
        host.log(VISE_LOG_INFO,subscribed ? "Fun Garage: listening for story vehicles" :
            "Fun Garage: events unavailable, using parking only");
    }
    void stop() {
        if(!enabled)return;
        handoff();
        if(subscribed) {
            host.emit_event("fun:garage",R"({"v":1,"ready":0})");
            host.unsubscribe_event(subscription);
        }
        original.reset();
        for(auto* s:{&car,&bike}) {
            s->saveMarker();
            s->legend.close();
            s->release();
        }
        enabled=false;
    }
    void arrived(Vec3 p) {
        custom=p;
        selected=true;
        haveBase=false;
        since=nextScan=next=nextPulse=0;
    }
    void pulse(Clock now, Vec3 p, bool ready, bool scene, bool preloaded=false) {
        if(!subscribed || now<nextPulse)return;
        nextPulse=now+400;
        char msg[300];
        std::snprintf(msg,sizeof msg,
            R"({"v":1,"ready":%d,"preloaded":%d,"x":%d,"y":%d,"z":%d,"scene":%d,"starting":%d,"live":%d,"last":%d,"cx":%d,"cy":%d,"cz":%d})",
            int(ready),int(preloaded),int(std::round(p.x)),int(std::round(p.y)),int(std::round(p.z)),
            int(scene),int(!selected && (!since || now<since+8000)),
            int(car.live() || car.waiting),int(car.hasLast),int(std::round(car.last.x)),
            int(std::round(car.last.y)),int(std::round(car.last.z)));
        host.emit_event("fun:garage",msg);
    }
    void resolve(Clock now) {
        if(create || now<resolveAt)return;
        resolveAt=now+7000;
        auto status=host.resolve_native_name("VISE::_CREATE_VEHICLE",&create);
        if(status!=VISE_OK || !create) {
            create=0;
            if(!triedResolve)host.log(VISE_LOG_WARN,"Fun Garage: waiting for vehicle creation native");
        } else host.log(VISE_LOG_INFO,"Fun Garage: parking service online");
        triedResolve=true;
    }
    void discover(Vec3 center,Vec3 p,Handle riding,Clock now,bool home) {
        auto vehicles=nearby(center,home?32.f:22.f,2);
        if(!vehicles)return;
        Handle truck{};
        float best=1e6f;
        for(auto h:*vehicles) {
            const auto m=model(h);
            if(m!=ganado && m!=hellfire && m!=doubleT)continue;
            Vec3 q=Entity(inv,h).coords();
            if(!finite(q) || !within(q,center,home?32.f:22.f,5.f))continue;
            if(m==ganado) {
                if(!parked(h))continue;
                bool known=driveway(q);
                bool marked=marker(h)!=0;
                bool mission=inv.call<bool>(n::ENTITY::IS_ENTITY_A_MISSION_ENTITY,h);
                if(!known && !(marked && mission && within(q,p,18)))continue;
                if(!marked && !mission && !within(q,keys,2.4f))continue;
                float score=gap(q,p)+(marked?0.f:30.f)+(known?0.f:15.f);
                if(score<best){best=score;truck=h;}
                continue;
            }
            Slot& slot=(m==hellfire?car:bike);
            if(slot.live() || slot.waiting || Entity(inv,h).is_entity_dead())continue;
            const bool last=slot.hasLast && within(q,slot.last,1.8f,1.5f);
            // Do not appropriate a passing vehicle, including a borrowed Hellfire.
            const bool personal=marker(h) && (driveway(q) || h==riding || last ||
                (home && within(q,center,21)));
            if((h==riding || parked(h)) && (last || personal) &&
               !inv.call<bool>(n::VEHICLE::IS_VEHICLE_STOLEN,h)) {
                slot.fromFilter=false;
                slot.acquire(h,false,now);
            }
        }
        if(truck.valid()) {
            if(original.h!=truck) {
                original.reset();
                original.h=truck;
                car.log("parked Ganado identified",Entity(inv,truck).coords());
            }
            parking=Entity(inv,truck).coords();
            parkUntil=now+6000;
        }
    }

    void tick(Clock now,bool settled,bool covered=false) {
        if(!enabled)return;
        car.retryRemoval(); bike.retryRemoval();
        if(now<next)return;
        next=now+300;
        resolve(now);
        const auto ped=inv.call<Handle>(n::PLAYER::PLAYER_PED_ID);
        const Entity actor(inv,ped);
        const bool switching=inv.call<bool>(n::STREAMING::IS_PLAYER_SWITCH_IN_PROGRESS);
        const bool scene=inv.call<bool>(n::ANIMSCENE::_IS_CUTSCENE_PLAYING);
        if(!ped.valid() || !actor.exists() || actor.is_entity_dead() || switching ||
            inv.call<uint32_t>(n::INVENTORY::_INVENTORY_GET_INVENTORY_ID_FROM_PED,ped)!=0xC0000003u) {
            original.reset();
            protagonist={};
            storyStart.reset();
            car.wasDriven=bike.wasDriven=false;
            since=0;
            haveBase=false;
            parkUntil=0;
            pulse(now,{},false,false,!ped.valid() && car.load(now));
            return;
        }
        auto p=actor.coords();
        if(!finite(p))return;
        if(ped!=protagonist) {
            protagonist=ped;
            storyStart.reset();
            since=0;
            nextPulse=nextScan=0;
            original.reset();
        }
        const bool loaded=car.load(now);
        pulse(now,p,loaded,scene);
        if(!settled && !original.h.valid() && within(p,keys,35,10) && now>=nextScan) {
            nextScan=now+1500;
            discover(keys,p,{},now,true);
        }
        if(!settled || scene || (!covered && !inv.call<bool>(n::CAMERA::IS_SCREEN_FADED_IN)) ||
            !inv.call<bool>(n::PLAYER::IS_PLAYER_PLAYING,inv.call<int32_t>(n::PLAYER::GET_PLAYER_INDEX)) ||
            !inv.call<bool>(n::ENTITY::HAS_COLLISION_LOADED_AROUND_ENTITY,ped)) {
            original.restore();
            return;
        }
        if(!since)since=now;
        if(!haveBase) {
            base=selected ? custom : (gap(p,keys)<gap(p,house)?keys:house);
            haveBase=true;
        }
        const Handle riding=inv.call<Handle>(n::PED::GET_VEHICLE_PED_IS_USING,ped,false);
        for(auto* slot:{&car,&bike}) {
            slot->refresh(now);
            slot->poll(now,riding,p);
            slot->remember(riding,ped);
        }
        // Continue can start far from the driveway or the last parked car.
        // Remember the first playable exterior once, never the moving player.
        if(!selected && !storyStart && now-since>=1800 &&
            inv.try_call<int>(n::INTERIOR::GET_INTERIOR_FROM_ENTITY,ped).value_or(-1)==0 &&
            !inv.call<bool>(n::ENTITY::IS_ENTITY_IN_AIR,ped)) {
            storyStart=p;
        }
        if(!selected && !bike.live() && !bike.waiting) {
            if(within(p,house,48,13))base=house;
            else if(within(p,keys,48,13))base=keys;
        }
        const bool close=within(p,base,58,14);
        const bool byLast=!selected && car.savedSpot && within(p,car.saved,30,6);
        const bool byStart=!selected && !riding.valid() && storyStart && within(p,*storyStart,45,9);
        const bool byBike=!selected && bike.savedSpot && within(p,bike.saved,30,6);
        if(now>=nextScan) {
            if(!original.h.valid() && within(p,keys,55,12) && !within(base,keys,20))discover(keys,p,riding,now,true);
            nextScan=now+(close ? 1850 : 3200);
            if(close && (!car.live() || !bike.live() || (!selected && !original.h.valid())))discover(base,p,riding,now,true);
            if((!close || !within(p,base,14)) && !car.live() && !car.waiting)discover(p,p,riding,now,false);
            if(byLast && !car.live() && !car.waiting && !within(p,car.saved,16))
                discover(car.saved,p,riding,now,false);
            if(byBike && !bike.live() && !bike.waiting && (!close || !within(base,bike.saved,20)))
                discover(bike.saved,p,riding,now,false);
        }
        original.reconcile(car.handle,ped);
        car.stockMarker=original.storyMarker;
        if(car.stockMarker)car.hideMarker();
        if(car.live() && bike.live() && !original.h.valid())next=now+550;
        if(!close && !byBike && !bike.waiting)bike.release();
        if((!selected && now-since<1800) || !create)return;
        // A successful explicit destination is a one-session garage. Otherwise
        // follow an identified personal truck, or use one of the Keys anchors.
        const bool byTruck=now<parkUntil && within(p,parking,45,9);
        bool tryCar=!car.live() && !car.waiting && now>=car.nextTry && (close || byTruck || byLast || byStart) &&
            (selected || now-since>3500) && model(riding)!=ganado;
        bool tryBike=!bike.live() && !bike.waiting && now>=bike.nextTry && (close || byBike || byStart);
        if(tryCar || tryBike || car.waiting || bike.waiting)next=now+170;
        // A pending scripted car may take several seconds. Keep the second
        // parking space free even when the first vehicle is still invisible.
        if(tryCar && !bike.waiting) {
            const auto center=byTruck?parking:close?base:byLast?car.saved:*storyStart;
            if(car.place(center,p,now,create))return;
        }
        if(tryBike && (!car.waiting || car.fromFilter))
            bike.place(close?base:byBike?bike.saved:*storyStart,p,now,create,car.waiting?&car.expected:nullptr);
    }
};
} // namespace garage
