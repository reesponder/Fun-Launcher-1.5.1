#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <vise.hpp>
#include <cmath>
#include <cstdio>
#include <cstdint>

// VISE public script API only. No world writes, no save callbacks.
namespace {
vise::Host host(nullptr);
vise_handle_t token{};
HANDLE file = INVALID_HANDLE_VALUE;
uint64_t playerId,coords,vehicleInUse,inSeat,model,heading,hours,minutes,weather,camera;
ULONGLONG nextPoll;

bool query(uint64_t id,vise::NativeCall& c,unsigned count=1) {
    return id && host.invoke_native(id,c)==VISE_OK && c.ctx.return_count>=count;
}
int clockValue(uint64_t id) {
    vise::NativeCall c;
    return query(id,c) ? c.return_i32() : -1;
}
void VISE_CALL tick(void*,double) {
    if(file==INVALID_HANDLE_VALUE) return;
    const auto now=GetTickCount64();
    if(now<nextPoll) return;
    nextPoll=now+480;
    DWORD pid=0;
    GetWindowThreadProcessId(GetForegroundWindow(),&pid);
    const bool fg=pid==GetCurrentProcessId();
    vise::NativeCall c;
    if(!query(playerId,c,2)) return;
    const auto ped=c.return_handle();
    if(!ped.valid()) return;
    c.reset();c.push_handle(ped);c.push_bool(false);
    if(!query(vehicleInUse,c,2)) return;
    const auto car=c.return_handle();
    int mode=0;
    if(car.valid()) {
        c.reset();c.push_handle(car);c.push_i32(-1);
        if(!query(inSeat,c,2)) return;
        mode=(c.return_handle()==ped) ? 1 : 2;
    }
    const auto subject=mode==1 ? car : ped;
    c.reset();c.push_handle(subject);c.push_bool(true);
    if(!query(coords,c,2)) return;
    const auto p=c.return_vec3();
    if(!std::isfinite(p.x)||!std::isfinite(p.y)||!std::isfinite(p.z)) return;
    c.reset();c.push_handle(subject);
    if(!query(model,c)||!c.return_u64()) return;
    auto kind=c.return_u64();
    c.reset();c.push_handle(subject);
    if(!query(heading,c)||!std::isfinite(c.return_f32())) return;
    float angle=c.return_f32();
    int h=clockValue(hours),m=clockValue(minutes);
    const int time=h>=0&&h<24&&m>=0&&m<60 ? h*60+m : -1;
    c.reset();
    auto sky=query(weather,c) ? c.return_u32() : 0u;
    c.reset();
    const bool active=fg && query(camera,c) && c.return_bool();
    FILETIME ft; GetSystemTimePreciseAsFileTime(&ft);
    unsigned long long utc=(static_cast<unsigned long long>(ft.dwHighDateTime)<<32)|ft.dwLowDateTime;
    char line[256];
    // Integer units keep the trace independent of the current numeric locale.
    int n=std::snprintf(line,sizeof(line),"%llu;%d;%016llX;%lld;%lld;%lld;%lld;%d;%08X;%d\n",
        utc,mode,static_cast<unsigned long long>(kind),std::llround(p.x*1000.),std::llround(p.y*1000.),
        std::llround(p.z*1000.),std::llround(angle*1000.),time,sky,int(active));
    DWORD written=0;
    if(n>0 && n<int(sizeof(line))) WriteFile(file,line,DWORD(n),&written,nullptr);
}
}
VISE_PLUGIN_ENTRY(const vise_host_api_v1* api,vise_plugin_info_v1* info) {
    const auto ok=vise::fill_info(info,"Route Trial","1.1.0","Local");
    if(ok!=VISE_OK) return ok;
    wchar_t path[MAX_PATH]{}, data[MAX_PATH]{},selected[MAX_PATH]{};
    DWORD n=GetEnvironmentVariableW(L"GTAVI_TRIAL_DIR",path,MAX_PATH);
    if(!n || n>=MAX_PATH) return VISE_OK;
    DWORD a=GetEnvironmentVariableW(L"LARP_DATA_DIR",data,MAX_PATH);
    DWORD b=GetEnvironmentVariableW(L"GTAVI_TRIAL_DATA",selected,MAX_PATH);
    if(!a || a>=MAX_PATH || b!=a || _wcsicmp(data,selected)!=0) return VISE_ERR_INVALID_ARG;
    vise::Host h(api);
    if(h.check()!=VISE_OK||!h.has_capability("script_tick")) return VISE_ERR_NOT_SUPPORTED;
    auto resolve=[&](const char* name,uint64_t& id){return h.resolve_native_name(name,&id)==VISE_OK && id;};
    if(!resolve("PLAYER::PLAYER_PED_ID",playerId)||!resolve("ENTITY::GET_ENTITY_COORDS",coords)||
       !resolve("PED::GET_VEHICLE_PED_IS_USING",vehicleInUse)||!resolve("VEHICLE::GET_PED_IN_VEHICLE_SEAT",inSeat)||
       !resolve("ENTITY::GET_ENTITY_MODEL",model)||!resolve("ENTITY::GET_ENTITY_HEADING",heading)||
       !resolve("CAMERA::IS_GAMEPLAY_CAM_RENDERING",camera)) {
        h.log(VISE_LOG_ERROR,"Route Trial: missing a required name in VISE");
        return VISE_ERR_NOT_SUPPORTED;
    }
    resolve("CLOCK::GET_CLOCK_HOURS",hours);resolve("CLOCK::GET_CLOCK_MINUTES",minutes);
    resolve("MISC::GET_PREV_WEATHER_TYPE_HASH_NAME",weather);
    if(wcscat_s(path,L"\\route.csv")) return VISE_ERR_INVALID_ARG;
    file=CreateFileW(path,GENERIC_WRITE,FILE_SHARE_READ,nullptr,CREATE_NEW,FILE_ATTRIBUTE_NORMAL,nullptr);
    if(file==INVALID_HANDLE_VALUE) return VISE_ERR_INTERNAL;
    host=h;
    auto status=host.register_tick(tick,nullptr,&token);
    if(status!=VISE_OK) { CloseHandle(file);file=INVALID_HANDLE_VALUE;host=vise::Host(nullptr); }
    return status;
}
VISE_PLUGIN_SHUTDOWN(const vise_host_api_v1* api) {
    if(host.get()!=api || file==INVALID_HANDLE_VALUE) return;
    host.unregister_tick(token);CloseHandle(file);file=INVALID_HANDLE_VALUE;host=vise::Host(nullptr);
}
