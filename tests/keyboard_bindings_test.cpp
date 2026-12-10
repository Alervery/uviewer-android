#include "gamepad_input.hpp"
#include "keyboard_mapping_store.hpp"
#include <cmath>
#include <cstdlib>
#include <iostream>
#include <vector>

namespace {
void check(bool ok,const char *name){
    if(!ok){std::cerr<<name<<'\n';std::exit(1);}
}
using namespace uu;
struct Output { MappedEvent event;int value;Bind bind; };
struct TestPad {
    const BindingProfile p;
    BindingInput input;
    std::vector<Output> output;
    InputMotion scan(uint64_t held,bool plusTap=false,bool enabled=true,int lx=0,int ly=0,int ry=0) {
        output.clear();
        return input.update(p,held,plusTap,enabled,lx,ly,0,ry,
            [&](auto e,int v,const Bind &b){output.push_back({e,v,b});});
    }
    void event(MappedEvent kind,int value) const {
        check(output.size()==1 && output[0].event==kind && output[0].value==value,"unexpected discrete event");
    }
    void tap(Bind b) const {event(MappedEvent::Tap,0);check(output[0].bind==b,"unexpected shortcut keys");}
};
}

int main(){
    using namespace uu;
    TestPad four{presetBindings(4)};
    four.scan(padBit(R3));four.event(MappedEvent::MouseDown,4);
    four.scan(0);four.event(MappedEvent::MouseUp,4);
    four.scan(padBit(Up));four.event(MappedEvent::KeyDown,38);
    four.scan(0);four.event(MappedEvent::KeyUp,38);
    four.scan(padBit(Down));four.event(MappedEvent::KeyDown,40);
    four.scan(0);four.event(MappedEvent::KeyUp,40);
    four.scan(padBit(Y));four.event(MappedEvent::MouseDown,1);
    four.scan(padBit(Y)|padBit(ZL));check(four.output.empty(),"shared left click duplicates press");
    four.scan(padBit(ZL));check(four.output.empty(),"shared left click released while still held");
    four.scan(0);four.event(MappedEvent::MouseUp,1);

    TestPad six{presetBindings(6)};
    const auto Lbit=padBit(L);
    six.scan(Lbit);check(six.output.empty(),"layer key by itself must not send Ctrl+Tab");
    six.scan(Lbit|padBit(Minus));six.tap(bindChord({17,70}));
    six.scan(padBit(Minus));check(six.output.empty(),"releasing L must not close the Windows tab");
    six.scan(0);
    six.scan(padBit(Minus));six.tap(bindChord({17,87}));six.scan(0);
    six.scan(padBit(L3));six.event(MappedEvent::KeyDown,16);
    six.scan(0);six.event(MappedEvent::KeyUp,16);

    for(const auto &[button,chord]:std::initializer_list<std::pair<int,Bind>>{
            {Up,bindChord({91,16,83})},{Down,bindChord({91,66})},{R3,bindChord({17,16,78})},
            {X,bindChord({17,90})},{B,bindChord({17,88})},{Y,bindChord({17,9})},{A,bindChord({17,16,9})}}){
        six.scan(Lbit|padBit(button));six.tap(chord);
        six.scan(Lbit|padBit(button));check(six.output.empty(),"held shortcut must not retrigger");
        six.scan(0);check(six.output.empty(),"shortcut release must not fire the base binding");
    }
    for(const auto &[button,key]:std::initializer_list<std::pair<int,int>>{
            {Left,27},{Right,122},{L3,17},{R,8},{ZL,32},{ZR,165}}){
        six.scan(Lbit|padBit(button));six.event(MappedEvent::KeyDown,key);
        six.scan(padBit(button));check(six.output.empty(),"old layer's held key must survive release of L");
        six.scan(0);six.event(MappedEvent::KeyUp,key);
    }
    auto motion=six.scan(padBit(ZL),false,true,32767);
    check(six.output.empty() && std::abs(motion.x-1.f/3)<.001f,"ZL should slow without clicking");
    six.scan(0);
    motion=six.scan(padBit(ZR),false,true,32767);
    check(six.output.empty() && std::abs(motion.x-5.f/3)<.001f,"ZR should speed up without clicking");
    six.scan(0);
    motion=six.scan(Lbit|padBit(ZL),false,true,32767);
    check(motion.x==1.f,"space must not also slow the mouse");
    six.scan(Lbit|padBit(ZL),false,false);six.event(MappedEvent::KeyUp,32);
    six.scan(Lbit|padBit(ZL));check(six.output.empty(),"menu exit must not resend a key held through it");
    six.scan(0);

    PadMenuChord menu;
    check(menu.update(Lbit|padBit(Plus),Lbit|padBit(Plus),true)==2,"L + Plus is reserved for the menu");
    check(menu.update(0,0,true)==0,"menu chord release must not submit a Plus tap");
    check(menu.update(padBit(Plus),padBit(Plus),true)==0 && menu.update(0,0,true)==1,"lone Plus remains available");
    six.scan(0,true);six.tap(bindChord({18,9}));

    auto custom=presetBindings(6);
    custom.modifier=R;custom.buttons[0][R]=bindKey(13);
    custom.buttons[0][R3]=bindKey(46);custom.buttons[1][R3]=bindMouse(kMouseMiddle);
    custom.sticks[0]={StickMode::Off,StickMode::Pointer};
    custom.sticks[1]={StickMode::Arrows,StickMode::Same};
    custom.deadZone=25;
    const auto serialized=encodeMapping(custom);
    const auto loaded=decodeMapping(Json::parse(serialized.dump()));
    check(bool(loaded),"saved custom profile failed to load");
    TestPad personal{*loaded};
    personal.scan(padBit(R3));personal.event(MappedEvent::KeyDown,46);
    personal.scan(0);personal.event(MappedEvent::KeyUp,46);
    personal.scan(padBit(R)|padBit(R3));personal.event(MappedEvent::MouseDown,4);
    personal.scan(0);personal.event(MappedEvent::MouseUp,4);
    personal.scan(padBit(R));personal.scan(0);personal.tap(bindKey(13));
    check(personal.scan(0,false,true,32767,0,8191).y==0.f,"configured dead zone or default stick source lost");
    check(personal.scan(0,false,true,0,0,32767).y==-1.f,"custom right stick pointer did not survive reload");
    personal.scan(padBit(R),false,true,32767);personal.event(MappedEvent::KeyDown,39);
    auto wasdProfile=custom;
    wasdProfile.sticks[0][0]=StickMode::Wasd;
    const auto wasdSaved=decodeMapping(encodeMapping(wasdProfile));
    check(wasdSaved && wasdSaved->sticks[0][0]==StickMode::Wasd,"WASD mode persists");
    TestPad wasd{*wasdSaved};
    wasd.scan(0,false,true,-32767,32767);
    check(wasd.output.size()==2 && wasd.output[0].event==MappedEvent::KeyDown &&
          wasd.output[0].value=='A' && wasd.output[1].event==MappedEvent::KeyDown &&
          wasd.output[1].value=='W',"diagonal stick holds A and W");
    wasd.scan(0,false,true,-32767);wasd.event(MappedEvent::KeyUp,'W');
    wasd.scan(0,false,false);wasd.event(MappedEvent::KeyUp,'A');
    wasd.scan(0,false,true,32767,-32767);
    check(wasd.output.size()==2 && wasd.output[0].event==MappedEvent::KeyDown &&
          wasd.output[0].value=='D' && wasd.output[1].event==MappedEvent::KeyDown &&
          wasd.output[1].value=='S',"opposite diagonal holds D and S");
    auto corrupt=serialized;corrupt["modifier"]=Plus;
    check(!decodeMapping(corrupt),"reserved menu key accepted as layer modifier");
    corrupt=serialized;corrupt["buttons"][1][R3][1]=3;
    check(!decodeMapping(corrupt),"invalid legacy middle button accepted");
    corrupt=serialized;corrupt["buttons"][0][R3][1]=UINT64_MAX;
    check(!decodeMapping(corrupt),"overflowing key code accepted");
    check(readDefaultMouseScheme(Json{{"scheme",5}})==6,"legacy last-used selection must not override the new default");
    for(int n=1;n<=kMouseSchemeCount;++n)
        check(readDefaultMouseScheme(Json{{"default_scheme",n}})==n,"star selection must survive a restart");
    check(readDefaultMouseScheme(Json{{"default_scheme",UINT64_MAX}})==6 &&
          readDefaultMouseScheme(Json{{"default_scheme","4"}})==6,"invalid preference must keep scheme six");
    check(readLastInputMode(Json::object())==0 && readLastInputMode(Json{{"input_mode",1}})==0,
          "legacy input mode must not override a newly remembered mode");
    for(int mode:{0,1}){
        const auto preferences=Json::parse(Json{{"last_input_mode",mode},{"default_scheme",4}}.dump());
        check(readLastInputMode(preferences)==mode && readDefaultMouseScheme(preferences)==4,
              "confirmed input mode and mapping preference must survive JSON persistence independently");
    }
    for(const Json invalid:{Json(nullptr),Json(true),Json(1.5),Json("1"),Json(-1),Json(2),Json(UINT64_MAX)})
        check(readLastInputMode(Json{{"last_input_mode",invalid}})==0,"invalid remembered mode must be ignored");
    check(remoteMouseButton(kMouseMiddle,false)==16 &&
          remoteMouseButton(kMouseMiddle,true)==4 &&
          remoteMouseButton(kMouseLeft,false)==1 && remoteMouseButton(kMouseRight,false)==2,
          "middle button must use the Windows wire ID without changing profile IDs or other clicks");
    auto slowFast=presetBindings(6);
    slowFast.buttons[0][L]={BindType::Slow};
    slowFast.buttons[0][R]={BindType::Fast};
    slowFast.slowPercent=20;slowFast.fastPercent=350;
    TestPad tune{slowFast};
    check(std::abs(tune.scan(padBit(L),false,true,32767).x-.2f)<.0001f,"the layer modifier must slow while held");
    tune.scan(padBit(L)|padBit(Y));tune.tap(bindChord({17,9}));
    tune.scan(0);check(tune.output.empty(),"releasing modifier speed must not emit a tap or a key");
    check(std::abs(tune.scan(padBit(R),false,true,32767).x-3.5f)<.0001f,"R must apply the configured fast speed");
    check(tune.scan(padBit(L)|padBit(R),false,true,32767).x==1.f,"both speeds must cancel to normal");
    tune.scan(0);
    auto legacy=presetBindings(4);legacy.buttons[0][L]={BindType::Slow};
    TestPad legacyTune{legacy};
    check(std::abs(legacyTune.scan(padBit(L),false,true,32767).x-1.f/3)<.001f,"legacy lone-L tap slot must support held speed");
    legacyTune.scan(0);check(legacyTune.output.empty(),"held speed must not become a tap on release");
    auto file=encodeMapping(slowFast);
    auto speedLoaded=decodeMapping(file);
    check(speedLoaded && speedLoaded->slowPercent==20 && speedLoaded->fastPercent==350,"custom speeds must persist");
    file.erase("slow_percent");file.erase("fast_percent");
    speedLoaded=decodeMapping(file);
    check(speedLoaded && speedLoaded->slowPercent==33 && speedLoaded->fastPercent==167,"old profiles must keep original speeds");
    for(const auto invalid:Json::array({nullptr,"fast",-1,0,96,UINT64_MAX})){
        file=encodeMapping(slowFast);file["slow_percent"]=invalid;
        check(!decodeMapping(file),"invalid speed must not corrupt the input state");
    }
    std::cout<<"keyboard bindings OK\n";
}
