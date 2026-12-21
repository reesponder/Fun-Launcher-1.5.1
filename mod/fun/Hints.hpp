#pragma once
#include <windows.h>
#include <cstdint>
#include <cstdio>

namespace funkeys {
inline constexpr char bag='J', patrol='J', crew='G', unlock='U', report='P', trunk='T', pocket='H';
struct Hint {
    char key{};
    const char* text{};
    explicit operator bool() const { return key && text && *text; }
};
// Both ASIs run in the same game. Pass only a short-lived display flag, never
// game handles or callbacks. A reload cannot strand an old scanner prompt.
struct PhoneHint {
    const char* name;
    ULONGLONG updated{};
    void show(){
        auto t=GetTickCount64();
        if(updated&&t-updated<240)return;
        char s[32]{};std::snprintf(s,sizeof s,"%llu",(unsigned long long)t);
        if(SetEnvironmentVariableA(name,s))updated=t;
    }
    void clear(){
        if(updated)SetEnvironmentVariableA(name,nullptr);
        updated=0;
    }
    bool live(ULONGLONG now)const{
        char s[32]{};auto length=GetEnvironmentVariableA(name,s,sizeof s);
        if(!length||length>=sizeof s)return false;
        unsigned long long at{};
        return std::sscanf(s,"%llu",&at)==1&&at<=now&&now-at<780;
    }
};
inline PhoneHint vehicle{"STORYFUN_HINT_SCAN_U"};
inline PhoneHint person{"STORYFUN_HINT_REPORT_P"};
inline Hint phone(ULONGLONG now){
    if(person.live(now))return {report,"Report to police"};
    if(vehicle.live(now))return {unlock,"Unlock silently"};
    return {};
}
}
