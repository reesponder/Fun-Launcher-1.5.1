#pragma once
namespace story {
// Watch confirmed wardrobe additions. A store preview never creates an owned item.
// Build a baseline before offering anything and discard a read if the stock changes mid-pass.
class BagPurchases {
    std::vector<uint32_t> baseline,reading,offers;
    Clock nextCount{},until{};
    uint32_t count{},index{};
    bool known{},inProgress{};
public:
    void reset(){*this=BagPurchases{};}
    uint32_t front(Clock now)const{return now<until&&!offers.empty()?offers.front():0;}
    void consume(uint32_t hash){offers.erase(std::remove(offers.begin(),offers.end(),hash),offers.end());}
    void tick(Inv& api,const BagClothes& clothes,Clock now){
        if(!clothes.count||!clothes.get)return;
        if(!inProgress && now<nextCount)return;
        if(!inProgress){
            nextCount=now+800;
            auto actual=api.try_call<uint32_t>(clothes.count,0xC0000003u);
            if(!actual||!*actual||*actual>4096 || (known&&*actual==count))return;
            count=*actual;index=0;reading.clear();inProgress=true;
        }
        for(unsigned n=0;n<12&&index<count;++n){
            auto id=api.try_call<uint32_t>(clothes.get,0xC0000003u,index++);
            if(!id){inProgress=false;count=0;return;}
            if(garment(*id))reading.push_back(*id);
        }
        if(index<count)return;
        inProgress=false;
        if(api.call<uint32_t>(clothes.count,0xC0000003u)!=count){count=0;return;}
        std::sort(reading.begin(),reading.end());
        reading.erase(std::unique(reading.begin(),reading.end()),reading.end());
        if(known){
            if(now>=until)offers.clear();
            for(auto id:reading){
                if(!std::binary_search(baseline.begin(),baseline.end(),id)&&
                   std::find(offers.begin(),offers.end(),id)==offers.end()&&offers.size()<12){
                    offers.push_back(id);until=now+60000;
                }
            }
        }
        baseline.swap(reading);known=true;
    }
};
}

