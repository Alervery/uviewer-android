#pragma once

#include <algorithm>
#include <array>
#include <bitset>
#include <cmath>
#include <cstdint>
#include <initializer_list>

namespace uu {

// Normalized layout used by libnx and normalizePad().
enum PadKey { A, B, X, Y, L3, R3, L, R, ZL, ZR, Plus, Minus, Left, Up, Right, Down, PadKeyCount };
constexpr uint64_t padBit(int n) { return n < 0 || n >= PadKeyCount ? 0 : uint64_t(1) << n; }
constexpr const char *padKeyNames[] = {"A","B","X","Y","L3","R3","L","R","ZL","ZR","＋","−","←","↑","→","↓"};
constexpr int kMouseSchemeCount = 7, kCustomMouseScheme = 7, kDefaultMouseScheme = 6;
// Stable logical bits (also used by saved profiles and input ownership).
constexpr int kMouseLeft = 1, kMouseRight = 2, kMouseMiddle = 4;
constexpr bool isMouseButton(int value) { return value==kMouseLeft || value==kMouseRight || value==kMouseMiddle; }
// Windows' KeyboardMouseRunner recognizes 16 for MIDDLEDOWN/MIDDLEUP.
constexpr int remoteMouseButton(int logical,bool macHost) {
    return logical==kMouseMiddle && !macHost?16:logical;
}
constexpr bool isNegaiScheme(int scheme) { return scheme >= 4 && scheme <= 6; }

enum class BindType : uint8_t { None, Same, Key, Chord, Mouse, WheelUp, WheelDown, Slow, Fast, Keyboard, MicOff };
enum class StickMode : uint8_t { Off, Pointer, Wheel, Arrows, Same, Wasd };
struct Bind {
    BindType type = BindType::None;
    std::array<uint8_t, 5> keys{};
    friend constexpr bool operator==(const Bind &a,const Bind &b) { return a.type==b.type && a.keys==b.keys; }
};
inline Bind bindKey(int vk) { return {BindType::Key, {uint8_t(vk)}}; }
inline Bind bindMouse(int id) { return {BindType::Mouse, {uint8_t(id)}}; }
inline Bind bindChord(std::initializer_list<int> keys) {
    Bind b{BindType::Chord};
    size_t i=0;for(auto key:keys)if(i<b.keys.size())b.keys[i++]=uint8_t(key);
    return b;
}
struct BindingProfile {
    std::array<std::array<Bind,PadKeyCount>,2> buttons{};
    std::array<std::array<StickMode,2>,2> sticks{{
        {StickMode::Pointer,StickMode::Wheel},{StickMode::Same,StickMode::Same}}};
    int modifier=-1;       // Index of the physical button that switches layers.
    int tapButton=-1;      // Legacy lone L shortcut; wait for release so L+Plus stays local.
    int deadZone=15;       // Percent
    int slowPercent=33,fastPercent=167;
    Bind binding(int index,bool inner) const {
        const auto b=buttons[1][index];
        return inner && b.type!=BindType::Same ? b : buttons[0][index];
    }
    StickMode stick(int index,bool inner) const {
        const auto mode=sticks[1][index];
        return inner && mode!=StickMode::Same ? mode : sticks[0][index];
    }
};

inline BindingProfile presetBindings(int scheme) {
    BindingProfile p;
    p.buttons[1].fill({BindType::Same});
    auto &base=p.buttons[0];
    if(isNegaiScheme(scheme)){
        p.deadZone=20;
        base={bindMouse(kMouseRight),bindChord({17,67}),bindChord({17,86}),bindMouse(kMouseLeft),
              bindKey(8),bindMouse(kMouseMiddle),bindChord({17,9}),bindKey(13),
              scheme==4?bindMouse(kMouseLeft):Bind{BindType::Slow},
              scheme==4?bindMouse(kMouseLeft):Bind{BindType::Fast},bindChord({18,9}),bindChord({17,87}),
              bindKey(37),bindKey(38),bindKey(39),bindKey(40)};
        p.tapButton=L;
        if(scheme==6){
            p.modifier=L;p.tapButton=-1;base[L]={};
            base[L3]=bindKey(16);
            auto &layer=p.buttons[1];
            layer[Minus]=bindChord({17,70});
            layer[Left]=bindKey(27);layer[Right]=bindKey(122);
            layer[Up]=bindChord({91,16,83});layer[Down]=bindChord({91,66});
            layer[L3]=bindKey(17);layer[R3]=bindChord({17,16,78});
            layer[R]=bindKey(8);layer[ZL]=bindKey(32);layer[ZR]=bindKey(165);
            layer[X]=bindChord({17,90});layer[B]=bindChord({17,88});
            layer[Y]=bindChord({17,9});layer[A]=bindChord({17,16,9});
        }
    }else if(scheme==1){
        p.sticks[0][1]=StickMode::Arrows;
        base={bindKey(27),bindKey(13),bindMouse(kMouseRight),bindMouse(kMouseLeft),
              {BindType::Keyboard},bindChord({91,68}),bindKey(18),bindKey(9),
              {BindType::WheelUp},{BindType::WheelDown},{},bindKey(91),
              bindKey(8),bindKey(17),bindKey(46),bindKey(16)};
    }else{
        base={bindKey(27),bindKey(13),bindKey(8),bindKey(32),{BindType::Keyboard},bindKey(16),
              scheme==3?Bind{BindType::Slow}:bindKey(17),scheme==3?Bind{BindType::Fast}:bindKey(18),
              bindMouse(kMouseRight),bindMouse(kMouseLeft),{},bindKey(9),
              bindKey(37),bindKey(38),bindKey(39),bindKey(40)};
    }
    return p;
}

inline float mouseStickAxis(int value,float deadZone) {
    const float axis=std::clamp(value/32767.f,-1.f,1.f);
    return std::abs(axis)>deadZone
        ?std::copysign((std::abs(axis)-deadZone)/(1.f-deadZone),axis):0.f;
}

struct InputMotion { float x=0,y=0,scroll=0; };
enum class MappedEvent { KeyDown,KeyUp,MouseDown,MouseUp,Tap,Local };

// A button keeps the layer it was pressed on until released. Holding or releasing
// the modifier cannot fire the other binding by accident. The outgoing state
// combines owners (e.g. Y and ZL can both hold left click).
class BindingInput {
    uint64_t previous_=0;
    std::array<Bind,PadKeyCount> bound_{};
    std::bitset<256> keys_;
    unsigned mouse_=0;
    bool loneTap_=false;
public:
    template<class Emit>
    InputMotion update(const BindingProfile &p,uint64_t held,bool plusTap,bool enabled,
                       int lx,int ly,int rx,int ry,Emit emit){
        const uint64_t pressed=held&~previous_;
        previous_=held;
        std::array<Bind,PadKeyCount+1> taps{};
        size_t tapCount=0;
        std::bitset<256> keys;
        unsigned mouse=0;
        InputMotion motion;
        if(enabled){
            const auto mod=padBit(p.modifier), legacyTap=padBit(p.tapButton);
            const auto tapMask=mod|legacyTap;
            const bool inner=bool(held&mod);
            if(pressed&tapMask)loneTap_=true;
            if(mod && inner && (held&~mod&((1ULL<<PadKeyCount)-1)))loneTap_=false;
            if(loneTap_ && !(held&tapMask)){
                const int n=p.modifier>=0?p.modifier:p.tapButton;
                if(n>=0)taps[tapCount++]=p.buttons[0][n];
                loneTap_=false;
            }
            if(plusTap)taps[tapCount++]=p.buttons[0][Plus];
            bool slow=false,fast=false;
            // A layer modifier or the legacy L tap may also change pointer
            // speed while held. Its one-shot action is still delayed to release.
            for(int n:{p.modifier,p.tapButton})if(n>=0 && (held&padBit(n))){
                slow=slow || p.buttons[0][n].type==BindType::Slow;
                fast=fast || p.buttons[0][n].type==BindType::Fast;
            }
            for(int i=0;i<PadKeyCount;++i){
                const auto bit=padBit(i);
                auto &b=bound_[i];
                if(!(held&bit) || i==Plus || (tapMask&bit)){b={};continue;}
                if(pressed&bit){
                    b=p.binding(i,inner);
                    if(b.type==BindType::Chord || b.type==BindType::Keyboard || b.type==BindType::MicOff)
                        taps[tapCount++]=b;
                }
                switch(b.type){
                case BindType::Key:keys.set(b.keys[0]);break;
                case BindType::Mouse:mouse|=b.keys[0];break;
                case BindType::WheelUp:motion.scroll+=1.f;break;
                case BindType::WheelDown:motion.scroll-=1.f;break;
                case BindType::Slow:slow=true;break;
                case BindType::Fast:fast=true;break;
                default:break;
                }
            }
            const auto stick=[&](StickMode mode,int ax,int ay){
                const float x=mouseStickAxis(ax,p.deadZone/100.f),y=mouseStickAxis(ay,p.deadZone/100.f);
                if(mode==StickMode::Pointer){motion.x+=x;motion.y-=y;}
                else if(mode==StickMode::Wheel)motion.scroll+=y;
                else if(mode==StickMode::Arrows || mode==StickMode::Wasd){
                    const bool wasd=mode==StickMode::Wasd;
                    if(x<-.5f)keys.set(wasd?'A':37);
                    if(x>.5f)keys.set(wasd?'D':39);
                    if(y<-.5f)keys.set(wasd?'S':40);
                    if(y>.5f)keys.set(wasd?'W':38);
                }
            };
            stick(p.stick(0,inner),lx,ly);stick(p.stick(1,inner),rx,ry);
            // Keep the original ratios for older profiles' defaults.
            const float slowScale=p.slowPercent==33?1.f/3.f:p.slowPercent/100.f;
            const float fastScale=p.fastPercent==167?5.f/3.f:p.fastPercent/100.f;
            const float speed=slow==fast?1.f:slow?slowScale:fastScale;
            motion.x=std::clamp(motion.x,-1.f,1.f)*speed;motion.y=std::clamp(motion.y,-1.f,1.f)*speed;
            motion.scroll=std::clamp(motion.scroll,-1.f,1.f);
        }else{
            bound_.fill({});loneTap_=false;
        }
        if(keys!=keys_) {
            for(int i=1;i<256;++i)if(keys_[i]&&!keys[i])emit(MappedEvent::KeyUp,i,Bind{});
            for(int i=1;i<256;++i)if(keys[i]&&!keys_[i])emit(MappedEvent::KeyDown,i,Bind{});
            keys_=keys;
        }
        for(auto id:{kMouseLeft,kMouseRight,kMouseMiddle})if((mouse_^mouse)&unsigned(id))
            emit((mouse&unsigned(id))?MappedEvent::MouseDown:MappedEvent::MouseUp,id,Bind{});
        mouse_=mouse;
        for(size_t i=0;i<tapCount;++i){
            const auto &b=taps[i];
            if(b.type==BindType::Key || b.type==BindType::Chord)emit(MappedEvent::Tap,0,b);
            else if(b.type==BindType::Mouse && !(mouse&b.keys[0])){
                emit(MappedEvent::MouseDown,b.keys[0],{});emit(MappedEvent::MouseUp,b.keys[0],{});
            }else if(b.type==BindType::Keyboard || b.type==BindType::MicOff)emit(MappedEvent::Local,0,b);
            else if(b.type==BindType::WheelUp || b.type==BindType::WheelDown)
                motion.scroll=b.type==BindType::WheelUp?1.f:-1.f;
        }
        return motion;
    }
};

} // namespace uu
