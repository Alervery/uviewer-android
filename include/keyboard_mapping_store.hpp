#pragma once

#include "keyboard_bindings.hpp"
#include "protocol.hpp"
#include <optional>

namespace uu {

// Separate from the retired input_mode field, whose old meaning is not
// restored. Only an explicitly confirmed current mode is remembered.
inline int readLastInputMode(const Json &v) {
    if(!v.is_object())return 0;
    const auto it=v.find("last_input_mode");
    if(it==v.end() || !it->is_number_integer())return 0;
    if(it->is_number_unsigned())return it->get<uint64_t>()==1?1:0;
    return it->get<int64_t>()==1?1:0;
}

inline int readDefaultMouseScheme(const Json &v) {
    if(!v.is_object())return kDefaultMouseScheme;
    const auto it=v.find("default_scheme");
    if(it==v.end() || !it->is_number_integer())return kDefaultMouseScheme;
    if(it->is_number_unsigned()){
        const auto n=it->get<uint64_t>();
        return n>=1 && n<=kMouseSchemeCount?int(n):kDefaultMouseScheme;
    }
    const auto n=it->get<int64_t>();
    return n>=1 && n<=kMouseSchemeCount?int(n):kDefaultMouseScheme;
}

inline Json encodeMapping(const BindingProfile &p) {
    auto layers=Json::array();
    for (auto &layer:p.buttons) {
        auto row=Json::array();
        for (const auto &b:layer) {
            auto entry=Json::array({int(b.type)});
            for(auto key:b.keys)if(key)entry.push_back(key);
            row.push_back(std::move(entry));
        }
        layers.push_back(std::move(row));
    }
    return {{"version",1},{"modifier",p.modifier},{"tap",p.tapButton},{"deadzone",p.deadZone},
            {"slow_percent",p.slowPercent},{"fast_percent",p.fastPercent},
            {"sticks",p.sticks},{"buttons",std::move(layers)}};
}

inline std::optional<BindingProfile> decodeMapping(const Json &v) {
    const auto integer=[](const Json &x,int min,int max){
        if(!x.is_number_integer())return false;
        if(x.is_number_unsigned())return max>=0 && x.get<uint64_t>()<=uint64_t(max) &&
            (min<=0 || x.get<uint64_t>()>=uint64_t(min));
        const auto n=x.get<int64_t>();return n>=min && n<=max;
    };
    try {
        if(!v.is_object() || !integer(v.at("version"),1,1) || !integer(v.at("modifier"),-1,PadKeyCount-1) ||
           !integer(v.at("tap"),-1,PadKeyCount-1) || !integer(v.at("deadzone"),5,35))return {};
        BindingProfile p;
        if(v.contains("slow_percent")){
            if(!integer(v.at("slow_percent"),5,95))return {};
            p.slowPercent=v.at("slow_percent").get<int>();
        }
        if(v.contains("fast_percent")){
            if(!integer(v.at("fast_percent"),105,500))return {};
            p.fastPercent=v.at("fast_percent").get<int>();
        }
        p.modifier=v.at("modifier").get<int>();p.tapButton=v.at("tap").get<int>();p.deadZone=v.at("deadzone").get<int>();
        if(p.modifier==Plus || p.tapButton==Plus || (p.modifier>=0 && p.tapButton>=0))return {};
        const auto &buttons=v.at("buttons"), &sticks=v.at("sticks");
        if(!buttons.is_array() || buttons.size()!=2 || !sticks.is_array() || sticks.size()!=2)return {};
        for(int layer=0;layer<2;++layer){
            const auto &row=buttons[layer],&analog=sticks[layer];
            if(!row.is_array() || row.size()!=PadKeyCount || !analog.is_array() || analog.size()!=2)return {};
            for(int i=0;i<2;++i){
                if(!integer(analog[i],0,int(StickMode::Wasd)))return {};
                const auto mode=StickMode(analog[i].get<int>());
                if(!layer && mode==StickMode::Same)return {};
                p.sticks[layer][i]=mode;
            }
            for(int i=0;i<PadKeyCount;++i){
                const auto &entry=row[i];
                if(!entry.is_array() || entry.empty() || entry.size()>6 || !integer(entry[0],0,int(BindType::MicOff)))
                    return {};
                auto &b=p.buttons[layer][i];
                b.type=BindType(entry[0].get<int>());
                if(!layer && b.type==BindType::Same)return {};
                const auto count=entry.size()-1;
                if(b.type==BindType::Mouse){
                    if(count!=1 || !integer(entry[1],1,kMouseMiddle) || !isMouseButton(entry[1].get<int>()))return {};
                }else if(b.type==BindType::Key){
                    if(count!=1)return {};
                }else if(b.type==BindType::Chord){
                    if(count<2)return {};
                }else if(count)return {};
                for(size_t j=0;j<count;++j){
                    if(!integer(entry[j+1],1,254))return {};
                    const auto code=entry[j+1].get<uint8_t>();
                    if(std::find(b.keys.begin(),b.keys.end(),code)!=b.keys.end())return {};
                    b.keys[j]=code;
                }
            }
        }
        return p;
    }catch(...){return {};}
}

} // namespace uu
