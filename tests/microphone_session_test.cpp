#include "microphone_session.hpp"
#include <cstdlib>
#include <iostream>

void check(bool ok,const char *name){
    if(!ok){std::cerr<<name<<'\n';std::exit(1);}
}

int main(){
    uu::MicrophoneSession mic;
    check(!mic.ready(100),"microphone starts disabled");
    mic.begin(true);
    check(mic.ready(100),"explicit enable is ready");
    mic.started(100);
    check(mic.tryAgain(130) && !mic.ready(379) && mic.ready(380),"first recovery waits 250 ms");
    check(mic.tryAgain(400) && !mic.ready(1199) && mic.ready(1200),"second recovery waits 800 ms");
    check(mic.tryAgain(1220) && !mic.ready(3419) && mic.ready(3420),"third recovery waits 2200 ms");
    check(mic.tryAgain(3440) && !mic.ready(8439) && mic.ready(8440),"later recovery waits 5000 ms");
    int64_t now=8500;
    for(int i=0;i<100;++i){
        check(mic.tryAgain(now) && mic.wanted(),"repeated host close must preserve user intent");
        check(!mic.ready(now+4999) && mic.ready(now+5000),"retry rate stays capped during persistent failure");
        now+=5100;
    }
    mic.started(now);
    check(mic.tryAgain(now+20000) && mic.ready(now+20250),"stable capture resets recovery delay");
    mic.pause();
    check(mic.wanted(),"foreground loss preserves intent");
    mic.reconnected();
    check(mic.ready(now+20300),"reconnect preserves intent and clears retry timing");
    mic.begin(false);
    mic.pause();mic.reconnected();
    check(!mic.wanted() && !mic.ready(now+90000) && !mic.tryAgain(now+90000),"manual stop blocks later recovery");
    mic.begin(true);
    check(mic.ready(now+90000),"manual enable clears old recovery delays");
    std::cout<<"persistent microphone intent and bounded recovery rate passed\n";
}
