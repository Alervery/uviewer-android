// Live UI controller. No nested render loop, SDL polling, or presentation here.
namespace tvui {
struct LiveInput {bool confirm=false,cancel=false,up=false,down=false,left=false,right=false,toolbar=false,network=false,qualityMenu=false,keyboard=false,disconnect=false;uint64_t held=0;};
class LiveFrontend {
    uu::Client &client;std::shared_ptr<uu::Media> media;SDL_Renderer *renderer;
    uu::SpeakerOutput &speakerOutput;
    bool speakerOutputPref=false;
    bool warmDisplay=false;
    bool desktopResolutionFollow=false;
    Uint32 audioRoutePollAt=0;
    uint64_t microphoneRouteRevision=0;
    Uint32 volumeButtonsPollAt=0;
    Uint32 audioStatePollAt=0;
    void applyPlaybackVolume(){media->setVolume(speakerOutput.playbackVolume(sound?volume:0));}
    std::vector<Frame> stack;std::vector<Button> buttons;
    int scheme=uu::kDefaultMouseScheme,draft=uu::kDefaultMouseScheme,defaultScheme=uu::kDefaultMouseScheme;
    int fps=60,resolution=720,codec=0,bufferMs=0,touchMode=1,inputMode=0,xboxLayout=1,volume=100,mouseSpeed=1;
    std::array<uu::BindingProfile,uu::kMouseSchemeCount> profiles;
    uu::BindingProfile mappingDraft;
    int previewLayer=0,mappingTarget=uu::kDefaultMouseScheme,mappingLayer=0,mappingButton=0;
    int bindingTab=0,bindingPage=0,bindingKey=0,bindingMods=0;
    static constexpr int modKeys[]={17,16,18,91};
    static constexpr int navigationKeys[]={27,13,9,8,32,37,38,39,40,46,45,36,35,33,34,44,20,19,93,144,145,160,161,162,163,164,165,92,186,187,188,189,190,191,192,219,220,221,222};
    static std::string keyName(int vk){
        if((vk>=48 && vk<=57)||(vk>=65 && vk<=90))return std::string(1,char(vk));
        if(vk>=112 && vk<=135)return "F"+std::to_string(vk-111);
        if(vk>=96 && vk<=105)return "小键盘 "+std::to_string(vk-96);
        switch(vk){
        case 8:return "退格";case 9:return "Tab";case 13:return "回车";
        case 16:return "Shift";case 17:return "Ctrl";case 18:return "Alt";
        case 19:return "Pause";case 20:return "大写锁定";case 27:return "Esc";case 32:return "空格";
        case 33:return "PgUp";case 34:return "PgDn";case 35:return "End";case 36:return "Home";
        case 37:return "←";case 38:return "↑";case 39:return "→";case 40:return "↓";
        case 44:return "PrtSc";case 45:return "Insert";case 46:return "Delete";
        case 91:return "Win";case 92:return "右 Win";case 93:return "菜单";
        case 144:return "NumLock";case 145:return "ScrLock";
        case 160:return "左 Shift";case 161:return "右 Shift";case 162:return "左 Ctrl";case 163:return "右 Ctrl";
        case 164:return "左 Alt";case 165:return "右 Alt";
        case 186:return ";";case 187:return "=";case 188:return ",";case 189:return "−";case 190:return ".";
        case 191:return "/";case 192:return "`";case 219:return "[";case 220:return "\\";case 221:return "]";case 222:return "'";
        default:return "VK "+std::to_string(vk);
        }
    }
    static std::string bindingName(const uu::Bind &b){
        switch(b.type){
        case uu::BindType::None:return "未分配";
        case uu::BindType::Same:return "沿用表按键";
        case uu::BindType::Mouse:return b.keys[0]==uu::kMouseLeft?"鼠标左键":b.keys[0]==uu::kMouseRight?"鼠标右键":"鼠标中键";
        case uu::BindType::Slow:return "鼠标减速";
        case uu::BindType::Fast:return "鼠标加速";
        case uu::BindType::WheelUp:return "滚轮向上";
        case uu::BindType::WheelDown:return "滚轮向下";
        case uu::BindType::Keyboard:return "打开键盘";
        case uu::BindType::MicOff:return "关闭耳麦";
        case uu::BindType::Key:case uu::BindType::Chord:{
            std::string name;
            for(auto k:b.keys)if(k){if(!name.empty())name+="+";name+=keyName(k);}
            return name;
        }
        }
        return {};
    }
    static const char *stickName(uu::StickMode mode){
        constexpr const char *names[]={"关闭","移动鼠标","上下滚轮","方向键","沿用表层","WASD"};
        return names[int(mode)];
    }
    void selectPreviewScheme(int selected){
        if(draft!=selected){draft=selected;previewLayer=0;}
    }
    void useScheme(int selected){
        scheme=selected;client.command("release");draining=true;
    }
    static uu::BindingProfile defaultProfileFor(int n){
        return uu::presetBindings(n==uu::kCustomMouseScheme?uu::kDefaultMouseScheme:n);
    }
    void editBinding(int index){
        mappingButton=index;bindingMods=0;bindingKey=0;bindingPage=0;bindingTab=0;
        const auto b=mappingDraft.buttons[mappingLayer][index];
        if(b.type==uu::BindType::Key)bindingKey=b.keys[0];
        else if(b.type==uu::BindType::Chord){
            auto end=std::find(b.keys.begin(),b.keys.end(),0);
            bindingKey=*std::prev(end);
            for(auto k=b.keys.begin();k!=std::prev(end);++k){
                const auto mod=std::find(std::begin(modKeys),std::end(modKeys),*k);
                if(mod!=std::end(modKeys))bindingMods|=1<<(mod-std::begin(modKeys));
            }
        }else if(b.type==uu::BindType::Mouse || b.type==uu::BindType::WheelUp || b.type==uu::BindType::WheelDown ||
                 b.type==uu::BindType::Slow || b.type==uu::BindType::Fast)bindingTab=1;
        else if(b.type==uu::BindType::Keyboard || b.type==uu::BindType::MicOff)bindingTab=2;
        push(Page::MappingKeys);
    }
    void finishBinding(const uu::Bind &b){mappingDraft.buttons[mappingLayer][mappingButton]=b;back();}
    int vibration=uu::vibration::kDefaultStrength;
    int selectedController=0,draftInputMode=1;
    bool guideRemote=false;
    std::array<int,2> controllerIllustrations{};
    std::array<uu::PadLayout,2> controllerLayouts{};
    std::array<bool,2> controllerConnected{},controllerFixedSwitch{};
    static constexpr const char *legendNames[]={"Switch","Xbox 360","PS4 DualShock 4"};
    uu::PadLegend legendFor(int index)const{
        if(controllerLayouts[index]!=uu::PadLayout::Full || controllerFixedSwitch[index])return uu::PadLegend::Switch;
        return static_cast<uu::PadLegend>(controllerIllustrations[index]);
    }
    std::string controllerTitle(int index)const{
        if(!controllerConnected[index])return "未连接";
        if(controllerLayouts[index]==uu::PadLayout::LeftJoy)return "左 Joy-Con（横握）";
        if(controllerLayouts[index]==uu::PadLayout::RightJoy)return "右 Joy-Con（横握）";
        if(controllerFixedSwitch[index])return controllerNames[index];
        return std::string("完整手柄 · ")+legendNames[controllerIllustrations[index]]+"图示";
    }
    std::string faceName(int index,int source)const{
        if(controllerLayouts[index]!=uu::PadLayout::Full){
            static constexpr const char *left[]={"→","↓","↑","←"},*right[]={"X","A","Y","B"};
            return controllerLayouts[index]==uu::PadLayout::LeftJoy?left[source]:right[source];
        }
        static constexpr const char *keys[3][4]={{"A","B","X","Y"},{"B","A","Y","X"},{"○","×","△","□"}};
        return keys[static_cast<int>(legendFor(index))][source];
    }
    std::string outputName(int source)const{
        static constexpr const char *targets[]={"不发送","Xbox A","Xbox B","Xbox X","Xbox Y","LB","RB","LT","RT","L3","R3","Start","Back","方向↑","方向↓","方向←","方向→"};
        return targets[uu::padTarget(source,remoteSwitchHabit(selectedController),controllerLayouts[selectedController])];
    }
    int selectedDevice=0,deviceOffset=0,touchTarget=-1,touchStartY=0,hit=-1,pointerX=0,pointerY=0;
    uu::DeviceSelection deviceSelection;
    uint64_t deviceListRevision=UINT64_MAX;
    std::string resolvedDeviceId;
    bool vsyncFailed=false;
    bool vsync=false,sound=true,autoUnlock=false,autoLock=false,remoteMute=true,restoreSound=true;
    bool controllerSetupRequested=false;std::array<std::string,2> controllerNames{{"未连接","未连接"}};
    bool nativeMultitouch=true;Uint32 modeNoticeUntil=0;
    bool microphoneOfferPref=false,microphoneAutoPref=false;
    bool sentMicInputForce=false;
    std::optional<int> lastPrivacyMode;
    bool keyboardEditRequested=false,sendingText=false,customQuality=false;
    uu::Json safetyProfiles=uu::Json::object();std::string safetyDevice;bool safetyQueued=false;
    uint64_t textRevisionAtSend=0;
    uint64_t shownTakeoverRevision=0;
    uu::RuntimeProfile runtimeProfile;
    bool resetTouchZoom=false,touchDown=false,wasStreaming=false,wasAuthenticated=false,draining=false;
    Uint32 settingsSentAt=0,connectedAt=0;int requestedCap=0,sourceQuality=3,customMbps=30;
    std::string device,keyboardText,draftDevice,pendingShortcut,notice,saveError;
    static constexpr const char *prefsPath=
#ifdef __SWITCH__
        "sdmc:/switch/UURemote-ns/ui-state.json";
#else
        "ui-state.json";
#endif
    static std::string mappingPath(int n){
        const std::string name=n==uu::kCustomMouseScheme?"custom-mapping.json":"scheme-"+std::to_string(n)+".json";
#ifdef __SWITCH__
        return "sdmc:/switch/UURemote-ns/"+name;
#else
        return name;
#endif
    }
    static constexpr int vibrationLevels[]={0,30,60,100};
    static constexpr const char *vibrationNames[]={"关闭","弱 30%","中 60%","强 100%"};
    std::string vibrationName()const{
        static constexpr const char *shortNames[]={"关闭","弱","中","强"};
        for(int i=0;i<4;++i)if(vibration==vibrationLevels[i])return shortNames[i];
        return std::to_string(vibration)+"%";
    }
    static std::string number(double value){if(value<0)return "--";char out[32];std::snprintf(out,sizeof out,"%.1f",value);return out;}
    enum class DeviceState {Online,Offline};
    // TV 3.5.0 MyDevice.a(): only exact raw status "CONNECTED" is online;
    // all other/missing/non-string statuses take the original DISCONNECTED fallback.
    static DeviceState deviceState(const uu::Json &device){
        if(!device.is_object()) return DeviceState::Offline;
        const auto it=device.find("status");
        if(it==device.end() || !it->is_string()) return DeviceState::Offline;
        return it->get<std::string>()=="CONNECTED"?DeviceState::Online:DeviceState::Offline;
    }
    static const char *deviceStateText(DeviceState state){
        return state==DeviceState::Online?"在线":"离线";
    }
    static bool deviceConnectable(DeviceState state){return state==DeviceState::Online;}
    static bool connectableDevice(const uu::Json &device){
        if(!deviceConnectable(deviceState(device))) return false;
        const auto id=device.find("device_id");
        return id!=device.end() && id->is_string() && !id->get<std::string>().empty();
    }
    static bool readPrefs(const std::string &path,uu::Json &p){
        try{
            std::ifstream file(path,std::ios::binary);if(!file)return false;
            std::string data((std::istreambuf_iterator<char>(file)),{});
            if(file.bad() || data.size()>4096)return false;
            auto value=uu::Json::parse(data);if(!value.is_object())return false;
            if(value.contains("schema_version")){
                const auto &version=value["schema_version"];
                if(!version.is_number_integer() || version.get<int>()<1 || version.get<int>()>1)return false;
            }else{
                // Older prefs had no schema marker; current fields are
                // backward-compatible, so migrate in memory and persist on the
                // next save.
                value["schema_version"]=1;
            }
            for(const char *key:{"network_overlay","sound","multitouch","auto_lock","remote_mute","restore_sound","microphone_offer","microphone_auto","speaker_output"})
                if(value.contains(key)&&!value[key].is_boolean())return false;
            for(const char *key:{"volume","mouse_speed","touch_mode","scheme","xbox_layout","vibration"})
                if(value.contains(key)&&!value[key].is_number_integer())return false;
            if(value.contains("controller_illustrations")){
                const auto &values=value["controller_illustrations"];
                if(!values.is_array() || values.size()!=2)return false;
                for(const auto &v:values)if(!v.is_number_integer() || v<0 || v>2)return false;
            }
            if(value.contains("last_device_id") &&
               (!value["last_device_id"].is_string() || value["last_device_id"].get_ref<const std::string&>().size()>256))return false;
            if(value.contains("safety_devices")){
                const auto &profiles=value["safety_devices"];
                if(!profiles.is_object() || profiles.size()>16)return false;
                for(auto it=profiles.begin();it!=profiles.end();++it){
                    if(it.key().empty() || it.key().size()>256 || !it.value().is_object())return false;
                    for(auto setting=it.value().begin();setting!=it.value().end();++setting){
                        if(setting.key()=="privacy_mode"){
                            if(!setting.value().is_number_integer() || setting.value().get<int>()<1 || setting.value().get<int>()>3)return false;
                        }else if((setting.key()!="auto_lock" && setting.key()!="remote_mute" && setting.key()!="restore_sound" && setting.key()!="privacy_screen") || !setting.value().is_boolean())return false;
                    }
                }
            }
            p=std::move(value);return true;
        }catch(...){return false;}
    }
    static bool commitPrefs(){
#ifdef __SWITCH__
        return R_SUCCEEDED(fsdevCommitDevice("sdmc"));
#else
        return true;
#endif
    }
    static std::optional<uu::BindingProfile> readMapping(const std::string &path){
        try{
            std::ifstream f(path,std::ios::binary|std::ios::ate);
            if(!f || f.tellg()<0 || f.tellg()>4096)return {};
            std::string data(size_t(f.tellg()),'\0');f.seekg(0);
            if(!f.read(data.data(),data.size()))return {};
            return uu::decodeMapping(uu::Json::parse(data));
        }catch(...){return {};}
    }
    template<class Valid>
    static bool writePreferences(const std::string &path,const std::string &data,Valid valid){
        const std::string tmp=path+".tmp",backup=path+".previous";
        try{
            if(data.size()>4096)return false;
            FILE *file=std::fopen(tmp.c_str(),"wb");if(!file)return false;
            bool ok=std::fwrite(data.data(),1,data.size(),file)==data.size();
            ok=std::fflush(file)==0&&ok;ok=std::fclose(file)==0&&ok;
            if(!ok || !commitPrefs())return false;
            struct stat st{};const bool hadOriginal=stat(path.c_str(),&st)==0;
            bool movedValidOriginal=false;
            if(hadOriginal){
                if(valid(path)){
                    if(stat(backup.c_str(),&st)==0 && std::remove(backup.c_str())!=0)return false;
                    if(std::rename(path.c_str(),backup.c_str())!=0)return false;
                    movedValidOriginal=true;
                }else{
                    // Keep a valid recovery copy while quarantining the corrupt primary.
                    std::string invalid;unsigned suffix=0;
                    do{invalid=path+".invalid-"+std::to_string(suffix++);}
                    while(stat(invalid.c_str(),&st)==0 && suffix<1024);
                    if(stat(invalid.c_str(),&st)==0 || std::rename(path.c_str(),invalid.c_str())!=0)return false;
                }
            }
            if(std::rename(tmp.c_str(),path.c_str())!=0){
                if(movedValidOriginal)std::rename(backup.c_str(),path.c_str());
                commitPrefs();return false;
            }
            if(!commitPrefs())return false; // Preserve recovery copy on uncertain commit.
            std::remove(backup.c_str()); // A cleanup failure does not invalidate committed data.
            return true;
        }catch(...){return false;}
    }
    bool save(){
        try{
            auto preferences=uu::Json{{"schema_version",1},{"network_overlay",networkOverlay},{"sound",sound},{"volume",volume},{"mouse_speed",mouseSpeed},{"touch_mode",1},{"scheme",defaultScheme},{"default_scheme",defaultScheme},{"xbox_layout",xboxLayout},{"controller_illustrations",controllerIllustrations},{"multitouch",nativeMultitouch},{"vibration",vibration}};
            preferences["last_input_mode"]=inputMode;
            if(microphoneOfferPref)preferences["microphone_offer"]=true;
            if(microphoneAutoPref)preferences["microphone_auto"]=true;
            if(speakerOutputPref)preferences["speaker_output"]=true;
            if(warmDisplay)preferences["warm_display"]=true;
            if(desktopResolutionFollow)preferences["desktop_resolution_follow"]=true;
            if(!safetyProfiles.empty())preferences["safety_devices"]=safetyProfiles;
            if(!deviceSelection.recent().empty())preferences["last_device_id"]=deviceSelection.recent();
            if(writePreferences(prefsPath,preferences.dump(2),[](const auto &path){uu::Json prev;return readPrefs(path,prev);})){
                saveError.clear();return true;
            }
        }catch(...){}
        saveError="设置保存失败；本次仍生效，重启后可能恢复旧设置";return false;
    }
    void applyMicPreferences(){
        sentMicInputForce=speakerOutput.forced();
        client.command("microphone-settings",{{"offer",microphoneOfferPref},{"automatic",microphoneAutoPref},{"force_input",sentMicInputForce}});
    }
    static bool mayStartSession(const uu::Snapshot &s){return s.stage=="idle" || s.stage=="error";}
    void stopKeyboard(){
        SDL_StopTextInput();keyboardEditRequested=false;
        if(sendingText)client.command("text-input-cancel");
        sendingText=false;
    }
    void loadSafety(const std::string &id){
        safetyDevice=id;safetyQueued=false;
        lastPrivacyMode.reset();
        const auto profile=safetyProfiles.find(id);
        if(profile!=safetyProfiles.end() && profile->is_object()){
            const auto mode=profile->find("privacy_mode");
            if(mode!=profile->end())lastPrivacyMode=mode->get<int>();
            else {
                const auto value=profile->find("privacy_screen");
                if(value!=profile->end())lastPrivacyMode=value->get<bool>()?2:1;
            }
        }
        const auto settings=uu::safetySettingsFor(safetyProfiles,id);
        autoLock=settings.autoLock;remoteMute=settings.remoteMute;restoreSound=settings.restoreSound;
    }
    bool setSafety(const char *key,bool value,const uu::Snapshot &s){
        if(!s.streaming || !s.controlChannelReady || s.activeDeviceId.empty() || s.activeDeviceId!=safetyDevice){notice="电脑控制通道尚未就绪，请稍后重试";return false;}
        if(!safetyProfiles.contains(safetyDevice) && safetyProfiles.size()>=16){notice="已保存16台电脑的安全设置，未添加新设置";return false;}
        safetyProfiles[safetyDevice][key]=value;save();return true;
    }
    void safetyAction(unsigned action,const uu::Snapshot &s,std::optional<bool> enabled={},bool quiet=false){
        uu::Json data={{"action",action},{"deviceId",s.activeDeviceId},{"retrySafety",true}};
        if(enabled)data["enabled"]=*enabled;
        if(quiet)data["quiet"]=true;
        client.command("system-action",std::move(data));
    }
    void applyRemoteSound(const uu::Snapshot &s,bool quiet=false){
        for(auto action:uu::remoteSoundActions(remoteMute,restoreSound))
            safetyAction(action,s,std::nullopt,quiet);
    }
    bool shouldRestoreRemoteSound(const uu::Snapshot &s) const {
        return remoteMute && restoreSound && s.streaming && !s.activeDeviceId.empty();
    }
    void push(Page p){touchTarget=-1;touchDown=false;hit=-1;stack.push_back({p,0});notice.clear();}
    void back(){
        if(!stack.empty() && stack.back().page==Page::Keyboard){
            stopKeyboard();
        }
        touchTarget=-1;touchDown=false;hit=-1;if(stack.size()>1)stack.pop_back();else if(wasStreaming){stack.clear();draining=true;}
    }
    void loadSettings(const uu::Snapshot &s){
        fps=s.fps;resolution=s.height;codec=s.hevc;vsync=s.vsync;bufferMs=s.playoutDelayMs;requestedCap=s.maxBitrateMbps;sourceQuality=s.quality;
        if(s.quality==6 && s.maxBitrateMbps>0 && s.maxBitrateMbps<=100){
            customQuality=true;customMbps=s.maxBitrateMbps;
        }else{
            // Preserve saved native/unknown settings until an explicit choice.
            customQuality=false;
        }
    }
    std::string qualitySummary() const {
        if(customQuality)return "最高 "+std::to_string(customMbps)+" Mbps";
        return "当前设置";
    }
    void applyQuality(const uu::Snapshot &s,bool resolutionSelected=false){
        if(s.qualityPending){notice="正在应用上一次设置，请稍候";loadSettings(s);return;}
        // Shortcuts and the custom page share this one value and Q6 path.
        // Client applies route protection without overwriting the saved cap.
        int requestedQuality=sourceQuality;
        int requestedBitrate=requestedCap;
        if(customQuality){
            requestedQuality=6;requestedBitrate=customMbps;
        }
        uu::Json settings{{"width",resolution==540?960:resolution==1080?1920:1280},{"height",resolution},{"fps",fps},
            {"quality",requestedQuality},{"vsync",vsync},{"hevc",bool(codec)},{"playout_delay_ms",bufferMs},{"max_bitrate_mbps",requestedBitrate}};
        if(resolutionSelected)settings["desktop_follow"]=desktopResolutionFollow;
        client.command("quality-settings",std::move(settings));
        settingsSentAt=SDL_GetTicks();notice="正在应用设置；部分设置需要重新连接";
    }
    void chord(std::initializer_list<int> keys){client.command("input",{{"action","kbd_chord"},{"keys",uu::Json(keys)}});}
    bool canOpenComputerKeyboard(const uu::Snapshot &s)const{
        return s.streaming && s.controlChannelReady && !sendingText && !s.textPending;
    }
    bool dispatchWindowsShortcut(const uu::Snapshot &s,const std::string &name){
        if(!s.streaming) return false;
        if(name=="显示桌面") client.command("system-action",{{"action",2}});
        else if(name=="任务管理器") client.command("system-action",{{"action",13}});
        else if(name=="切换窗口") chord({18,9});
        else if(name=="锁定桌面") client.command("system-action",{{"action",10}});
        else if(name=="重启电脑") client.command("system-action",{{"action",9}});
        else if(name=="关机") client.command("system-action",{{"action",12}});
        else return false;
        return true;
    }
    void action(int a,const uu::Snapshot &s){
        if(a>=1000 && a<1100){
            if(deviceSelection.choose(s.devices,a-1000)){selectedDevice=a-1000;back();}
            return;
        }
        if(a>=2000 && a<2200){if(keyboardText.size()<256)keyboardText+=char(a-2000);return;}
        const auto page=stack.back().page;
        if(page==Page::Schemes && a>=3400 && a<3400+uu::kMouseSchemeCount){selectPreviewScheme(a-3399);return;}
        if(page==Page::MappingEditor && a>=3420 && a<3420+uu::PadKeyCount){editBinding(a-3420);return;}
        if(page==Page::MappingModifier && a>=3500 && a<=3500+uu::PadKeyCount){
            mappingDraft.modifier=a-3501;mappingDraft.tapButton=-1;
            if(mappingDraft.modifier<0)mappingLayer=0;
            back();return;
        }
        if(page==Page::MappingSeed && a>=3520 && a<3520+uu::kCustomMouseScheme-1){
            mappingDraft=defaultProfileFor(a-3519);mappingLayer=0;back();notice="已复制预设，保存后生效";return;
        }
        if(page==Page::MappingKeys){
            if(a>=4000 && a<4255){bindingKey=a-4000;return;}
            if(a>=3580 && a<=3582){bindingTab=a-3580;return;}
            if(a>=3590 && a<=3593){bindingPage=a-3590;return;}
            if(a>=3570 && a<3574){bindingMods^=1<<(a-3570);return;}
            if(a==3560 && bindingKey){
                auto b=uu::bindKey(bindingKey);size_t n=0;
                b.keys={};
                for(int i=0;i<4;++i)if((bindingMods&(1<<i)) && modKeys[i]!=bindingKey)b.keys[n++]=uint8_t(modKeys[i]);
                b.keys[n]=uint8_t(bindingKey);
                if(n)b.type=uu::BindType::Chord;
                finishBinding(b);return;
            }
            if(a>=3600 && a<=3607){
                const uu::Bind choices[]={uu::bindMouse(uu::kMouseLeft),uu::bindMouse(uu::kMouseRight),uu::bindMouse(uu::kMouseMiddle),
                    {uu::BindType::WheelUp},{uu::BindType::WheelDown},{uu::BindType::Slow},{uu::BindType::Fast},{uu::BindType::Keyboard}};
                finishBinding(choices[a-3600]);return;
            }
            if(a==3608 || a==3610 || a==3611){
                finishBinding({a==3608?uu::BindType::MicOff:a==3610?uu::BindType::None:uu::BindType::Same});return;
            }
        }
        if(a==900 || a==901){selectedController=a-900;return;}
        if(page==Page::ControllerLegend && a>=910 && a<=912){
            if(!controllerConnected[selectedController] || controllerFixedSwitch[selectedController] || controllerLayouts[selectedController]!=uu::PadLayout::Full)return;
            controllerIllustrations[selectedController]=a-910;
            client.command("release");draining=true;save();return;
        }
        if(page==Page::Resolution && a==440){
            desktopResolutionFollow=!desktopResolutionFollow;
            client.command("desktop-follow-settings",{{"enabled",desktopResolutionFollow}});
            save();return;
        }
        if(page==Page::Resolution && (a==940 || a==1120 || a==1480)){
            if(a==940 && !desktopResolutionFollow){
                notice="540p 需开启电脑桌面跟随";return;
            }
            resolution=a-400;applyQuality(s,true);return;
        }
        if(page==Page::Codec && a!=99){codec=a-500;applyQuality(s);back();return;}
        if(page==Page::QualityPreset && a>=510 && a<510+uu::qualityPresetCount){
            const auto choice=uu::qualityPresetRequest(a-510);
            customMbps=choice.maxBitrateMbps;requestedCap=customMbps;
            customQuality=true;applyQuality(s);back();return;
        }
        if(page==Page::Playout && a!=99){bufferMs=a-550;applyQuality(s);back();return;}
        if(page==Page::Touch && (a==610 || a==611)){touchMode=1;nativeMultitouch=false;client.command("release");resetTouchZoom=true;draining=true;save();return;}
        if(page==Page::Mouse && a>=620 && a<=623){mouseSpeed=a-620;save();back();return;}
        if(page==Page::Audio && a>=665){volume=a-640;applyPlaybackVolume();save();return;}
        if(page==Page::Vibration && a>=780 && a<=783){
            vibration=vibrationLevels[a-780];uu::vibration::setStrength(vibration);
            if(!vibration)uu::vibration::stop();
            save();return;
        }
        if(page==Page::Takeover && (a==99 || a==9300 || a==9301)){
            if(s.stage=="takeover" && !s.takeoverDeviceId.empty())
                client.command(a==9301?"takeover-connect":"takeover-cancel",
                    {{"deviceId",s.takeoverDeviceId},{"revision",s.takeoverRevision}});
            stack.clear();push(Page::Home);draining=true;return;
        }
        switch(a){
        case 99:case 80:back();break;
        case 10:push(Page::Devices);break;case 11:push(Page::Account);break;
        case 12:
            if(mayStartSession(s) && selectedDevice>=0 && selectedDevice<int(s.devices.size()) &&
               connectableDevice(s.devices[selectedDevice])){
                scheme=defaultScheme;
                client.command("connect",{{"deviceId",s.devices[selectedDevice]["device_id"]},
                    {"desktop_follow",desktopResolutionFollow}});
            }
            break;
        case 13:push(Page::Gamepad);break;case 14:push(Page::Toolbar);break;
        case 20:push(Page::Disconnect);break;case 21:loadSettings(s);push(Page::Display);break;case 22:push(Page::Safety);break;case 757:push(Page::ScreenProtection);break;
        case 23:push(Page::Peripherals);break;case 24:case 70:push(Page::More);break;case 25:push(Page::Windows);break;
        case 30:loadSettings(s);push(Page::Quality);break;case 31:loadSettings(s);push(Page::Picture);break;
        case 32:warmDisplay=!warmDisplay;save();break;
        case 40:fps=60;applyQuality(s);break;case 41:fps=30;applyQuality(s);break;
        case 43:push(Page::QualityPreset);break;
        case 44:push(Page::Resolution);break;case 45:push(Page::Codec);break;
        case 46:vsync=!vsync;applyQuality(s);break;case 47:push(Page::Playout);break;case 48:push(Page::Audio);break;
        case 50:draft=scheme;previewLayer=0;push(Page::Schemes);stack.back().focus=draft-1;break;
        case 51:push(Page::Guide);break;case 52:case 58:push(Page::Logout);break;case 53:draftInputMode=inputMode;push(Page::InputMode);break;
        case 54:push(Page::Touch);break;case 55:SDL_StopTextInput();push(Page::Keyboard);break;
        case 56:push(Page::Stats);break;case 57:push(Page::About);break;case 59:push(Page::Mouse);break;
        case 856:
            runtimeProfile=uu::readRuntimeProfile();
            if(page!=Page::DecodeProfile)push(Page::DecodeProfile);
            break;
        case 62:useScheme(draft);back();break;
        case 3408:mappingTarget=draft;mappingDraft=profiles[draft-1];mappingLayer=previewLayer;push(Page::MappingEditor);break;
        case 3409:{
            const int prior=defaultScheme;
            defaultScheme=draft;
            if(save())notice=std::string("下次连接默认使用")+shortSchemeName(defaultScheme);
            else {defaultScheme=prior;saveError="默认方案未保存，请检查 SD 卡后重试";}
            break;
        }
        case 3410:case 3411:previewLayer=a-3410;break;
        case 3440:case 3441:mappingLayer=a-3440;break;
        case 3442:case 3443:{
            auto &mode=mappingDraft.sticks[mappingLayer][a-3442];
            using Mode=uu::StickMode;
            if(mode==Mode::Arrows)mode=Mode::Wasd;
            else if(mode==Mode::Wasd)mode=mappingLayer?Mode::Same:Mode::Off;
            else if(mode==Mode::Same)mode=Mode::Off;
            else mode=Mode(int(mode)+1);
            break;
        }
        case 3444:push(Page::MappingModifier);break;
        case 3445:mappingDraft.deadZone=mappingDraft.deadZone>=35?5:mappingDraft.deadZone+5;break;
        case 3449:{
            constexpr int speeds[]={5,10,20,33,50,67,80,95};
            auto next=std::upper_bound(std::begin(speeds),std::end(speeds),mappingDraft.slowPercent);
            mappingDraft.slowPercent=next==std::end(speeds)?speeds[0]:*next;break;
        }
        case 3450:{
            constexpr int speeds[]={105,125,150,167,200,250,300,350,400,500};
            auto next=std::upper_bound(std::begin(speeds),std::end(speeds),mappingDraft.fastPercent);
            mappingDraft.fastPercent=next==std::end(speeds)?speeds[0]:*next;break;
        }
        case 3446:push(Page::MappingSeed);break;
        case 3448:mappingDraft=defaultProfileFor(mappingTarget);mappingLayer=0;notice="已恢复预设，保存后生效";break;
        case 3447:
            if(!writePreferences(mappingPath(mappingTarget),uu::encodeMapping(mappingDraft).dump(),[](const auto &path){return bool(readMapping(path));})){
                saveError="按键未保存，请检查 SD 卡后重试";break;
            }
            profiles[mappingTarget-1]=mappingDraft;saveError.clear();
            if(scheme==mappingTarget){client.command("release");draining=true;}
            previewLayer=mappingDraft.modifier>=0?mappingLayer:0;
            back();notice="按键已保存";break;
        case 602:case 603:xboxLayout=a-602;client.command("release");draining=true;save();break;
        case 614:nativeMultitouch=true;client.command("release");resetTouchZoom=true;draining=true;save();break;
        case 612:resetTouchZoom=true;notice="画面缩放已重置";break;
        case 613:
            if(legendFor(selectedController)==uu::PadLegend::Switch)push(Page::XboxLayout);
            else {guideRemote=true;push(Page::ControllerGuide);stack.back().focus=3;}break;
        case 617:push(Page::ControllerLegend);break;
        case 618:guideRemote=false;push(Page::ControllerGuide);stack.back().focus=selectedController;break;
        case 906:guideRemote=false;break;case 907:guideRemote=true;break;
        case 784:push(Page::Vibration);break;
        case 615:client.command("release");controllerSetupRequested=true;draining=true;break;
        case 600:case 601:draftInputMode=a-600;break;
        case 604:
            if(draftInputMode!=inputMode){
                inputMode=draftInputMode;client.command("release");draining=true;
                save();
                uu::diagnostic(inputMode?"input-mode-gamepad-confirmed":"input-mode-keyboard-confirmed");
                modeNoticeUntil=SDL_GetTicks()+1800;
            }
            back();break;
        case 605:back();break;
        case 71:case 72:case 73:{
            const char *name=a==71?"显示桌面":a==72?"任务管理器":"切换窗口";
            if(!dispatchWindowsShortcut(s,name)){notice="请先连接电脑";break;}
            stack.clear();draining=true;notice="已提交操作请求，等待电脑端结果";break;
        }
        case 74:case 75:case 76:pendingShortcut=a==74?"锁定桌面":a==75?"重启电脑":"关机";push(Page::WindowsConfirm);break;
        case 630:sound=!sound;applyPlaybackVolume();save();break;
        case 631:push(Page::AudioOutput);break;
        case 632:case 633:
            speakerOutputPref=a==633;speakerOutput.setEnabled(speakerOutputPref);
            audioRoutePollAt=0;applyMicPreferences();save();break;
        case 751:
            if(!setSafety("auto_lock",!autoLock,s))break;
            autoLock=!autoLock;safetyAction(19,s,autoLock);notice.clear();break;
        case 752:
            if(!setSafety("remote_mute",!remoteMute,s))break;
            remoteMute=!remoteMute;applyRemoteSound(s);notice.clear();break;
        case 753:
            if(!setSafety("restore_sound",!restoreSound,s))break;
            restoreSound=!restoreSound;
            if(remoteMute)safetyAction(uu::remoteSoundAction(remoteMute,restoreSound),s);
            notice=remoteMute?"":"已保存；开启电脑静音后生效";break;
        case 754:networkOverlay=!networkOverlay;save();break;
        case 755:case 756:
            if(s.streaming && s.textChannelReady && !s.privacyPending){
                const int current=s.privacyKnown?int(s.privacyMode):0;
                const int selected=a==755?2:3;
                client.command("privacy-screen",{{"deviceId",s.activeDeviceId},{"mode",current==selected?1:selected}});
            }
            break;
        case 759:
            if(s.streaming && s.textChannelReady && !s.cursorCapturePending){
                client.command("cursor-capture",{{"deviceId",s.activeDeviceId}});
                stack.clear();draining=true;
            }
            break;
        case 760:
            if(!dispatchWindowsShortcut(s,pendingShortcut)){notice="请先连接电脑";break;}
            stack.clear();draining=true;notice="已提交操作请求，等待电脑端结果";break;
        case 770:client.command("logout");client.command("login");stack.clear();draining=true;break;
        case 81:client.command("disconnect",{{"restoreSound",shouldRestoreRemoteSound(s)},{"deviceId",s.activeDeviceId}});stack.clear();draining=true;break;
        case 90:client.command("refresh");break;
        case 2300:if(!sendingText && !keyboardText.empty()){auto n=keyboardText.size()-1;while(n && (static_cast<unsigned char>(keyboardText[n])&0xc0)==0x80)--n;keyboardText.resize(n);}break;
        case 2301:if(!sendingText && keyboardText.size()<2048)keyboardText+=' ';break;case 2302:if(!sendingText)keyboardText.clear();break;
        case 2303:
            if(!s.streaming){notice="请先连接电脑";break;}
            if(keyboardText.empty()){notice="请先输入文字";break;}
            if(sendingText || s.textPending)break;
            textRevisionAtSend=s.textRevision;sendingText=true;client.command("text-input",{{"text",keyboardText}});notice="正在发送文字…";break;
        case 2304:
            if(!sendingText){SDL_StopTextInput();keyboardEditRequested=true;}break;
        case 2350:push(Page::Microphone);break;
        case 2351:
            if(!s.streaming && mayStartSession(s)){
                microphoneOfferPref=!microphoneOfferPref;
                if(!microphoneOfferPref)microphoneAutoPref=false;
                applyMicPreferences();save();
            }
            break;
        case 2352:
            if(s.microphoneWanted || s.microphoneActive || s.microphonePending)client.command("microphone-stop");
            else if(s.streaming && s.microphoneCompatible)client.command("microphone-enable");
            break;
        case 2354:
            if(s.streaming?s.microphoneCompatible:mayStartSession(s)){
                microphoneAutoPref=!microphoneAutoPref;
                if(microphoneAutoPref)microphoneOfferPref=true;
                applyMicPreferences();save();
                if(microphoneAutoPref && s.streaming && !s.microphoneWanted)client.command("microphone-enable");
            }
            break;
        case 2353:
            if(s.streaming && s.microphoneActive && s.controlChannelReady){
                chord({91,72}); // Win+H recognises speech on Windows, not on the Switch.
                stack.clear();draining=true;
            }
            break;
        case 2355:
            if(s.streaming && (s.microphoneCompatible || s.microphoneWanted || s.microphoneActive))
                client.command("microphone-toggle");
            else push(Page::Microphone);
            break;
        case 2310:chord({13});break;case 2311:chord({9});break;case 2312:chord({27});break;
        case 2313:chord({8});break;case 2314:chord({17,65});break;case 2315:chord({17,86});break;
        case 2316:
            if(!canOpenComputerKeyboard(s))break;
            chord({91,17,79}); // Win + Ctrl + O: Windows On-Screen Keyboard.
            stopKeyboard();
            stack.clear();
            draining=true;
            break;
        default:notice="此功能尚未支持";break;
        }
    }
public:
    bool networkOverlay=false;
    SDL_Color videoTint()const{return warmDisplay?SDL_Color{255,226,182,255}:SDL_Color{255,255,255,255};}
    bool restoreRemoteSoundOnDisconnect(const uu::Snapshot &s)const{return shouldRestoreRemoteSound(s);}
    explicit LiveFrontend(uu::Client &c,std::shared_ptr<uu::Media> m,SDL_Renderer *r,uu::SpeakerOutput &output)
        :client(c),media(std::move(m)),renderer(r),speakerOutput(output){
        uu::Json p;
        if(readPrefs(prefsPath,p) || readPrefs(std::string(prefsPath)+".previous",p)){
            networkOverlay=p.value("network_overlay",false);sound=p.value("sound",true);volume=std::clamp(p.value("volume",100),0,100);
            microphoneOfferPref=p.value("microphone_offer",false);
            microphoneAutoPref=microphoneOfferPref && p.value("microphone_auto",false);
            speakerOutputPref=p.value("speaker_output",false);
            const auto warmth=p.find("warm_display");
            warmDisplay=warmth!=p.end() && warmth->is_boolean() && warmth->get<bool>();
            const auto follow=p.find("desktop_resolution_follow");
            desktopResolutionFollow=follow!=p.end() && follow->is_boolean() && follow->get<bool>();
            mouseSpeed=std::clamp(p.value("mouse_speed",1),0,3);touchMode=std::clamp(p.value("touch_mode",0),0,1);xboxLayout=std::clamp(p.value("xbox_layout",1),0,1);nativeMultitouch=p.value("multitouch",true);
            defaultScheme=uu::readDefaultMouseScheme(p);
            inputMode=uu::readLastInputMode(p);
            draftInputMode=inputMode;
            vibration=std::clamp(p.value("vibration",uu::vibration::kDefaultStrength),0,100);
            // Old input_mode and gamepad_bindings are intentionally ignored.
            if(p.contains("controller_illustrations"))controllerIllustrations=p["controller_illustrations"].get<decltype(controllerIllustrations)>();
            touchMode=1;
            safetyProfiles=p.value("safety_devices",uu::Json::object());
            deviceSelection.restore(p.value("last_device_id",std::string{}));
        }
        for(int n=1;n<=uu::kMouseSchemeCount;++n){
            const auto path=mappingPath(n);
            auto saved=readMapping(path);
            if(!saved)saved=readMapping(path+".previous");
            profiles[n-1]=saved.value_or(defaultProfileFor(n));
        }
        scheme=defaultScheme;
        speakerOutput.setEnabled(speakerOutputPref);
        applyMicPreferences();
        applyPlaybackVolume();
        uu::vibration::setStrength(vibration);
    }
    ~LiveFrontend(){speakerOutput.setStreaming(false);SDL_StopTextInput();}
    bool active()const{return !stack.empty();}
    bool atHome()const{return !stack.empty() && stack.back().page==Page::Home;}
    bool captures()const{return active()||draining;}
    int mapping()const{return scheme;}
    const uu::BindingProfile &bindings()const{return profiles[scheme-1];}
    static const char *shortSchemeName(int n){
        static constexpr const char *names[]={"方案一","方案二","方案三","方案四","方案五","方案六","自定义"};
        return names[std::clamp(n,1,uu::kMouseSchemeCount)-1];
    }
    static const char *schemeName(int n){
        static constexpr const char *names[]={"方案一","方案二","方案三 · Moonlight","方案四 · negai_copy","方案五 · negai 调速","方案六 · 表／里","自定义方案"};
        return names[std::clamp(n,1,uu::kMouseSchemeCount)-1];
    }
    bool trackpad()const{return touchMode==1;}
    bool multitouch()const{return nativeMultitouch;}
    bool takeKeyboardEdit(std::string &value){
        if(!keyboardEditRequested)return false;
        keyboardEditRequested=false;value=keyboardText;return true;
    }
    void finishKeyboardEdit(const std::optional<std::string> &value){
        SDL_StopTextInput();if(value && value->size()<=2048)keyboardText=*value;
        touchTarget=hit=-1;touchDown=false;draining=true;
    }
    bool gamepadMode()const{return inputMode==1;}
    void controllers(std::array<std::string,2> names,std::array<uu::PadLayout,2> layouts,
                     std::array<bool,2> connected,std::array<bool,2> fixedSwitch){
        controllerNames=std::move(names);controllerLayouts=layouts;controllerConnected=connected;controllerFixedSwitch=fixedSwitch;
    }
    bool takeControllerSetup(){return std::exchange(controllerSetupRequested,false);}
    bool remoteSwitchHabit(int index)const{return legendFor(index)==uu::PadLegend::Switch && xboxLayout==1;}
    bool takeZoomReset(){const bool result=resetTouchZoom;resetTouchZoom=false;return result;}
    float pointerSpeed()const{const float speeds[]={.4f,.7f,1.f,1.4f};return speeds[mouseSpeed];}
    void sync(const uu::Snapshot &s,bool displayVsyncFailed){
        speakerOutput.setStreaming(s.streaming);
        const Uint32 audioNow=SDL_GetTicks();
        if(s.streaming && (!audioStatePollAt || Uint32(audioNow-audioStatePollAt)>=5000)){
            audioStatePollAt=audioNow;
            media->logAudioState();
        }else if(!s.streaming)audioStatePollAt=0;
        if(microphoneRouteRevision!=s.microphoneRouteRevision){
            microphoneRouteRevision=s.microphoneRouteRevision;
            speakerOutput.refreshRoute();
        }
        if(sentMicInputForce!=speakerOutput.forced())applyMicPreferences();
        if(!volumeButtonsPollAt || Uint32(SDL_GetTicks()-volumeButtonsPollAt)>=20){
            volumeButtonsPollAt=SDL_GetTicks();speakerOutput.pollVolumeButtons(volumeButtonsPollAt);
        }
        if(!audioRoutePollAt || Uint32(SDL_GetTicks()-audioRoutePollAt)>=500){
            audioRoutePollAt=SDL_GetTicks();speakerOutput.poll();
        }
        applyPlaybackVolume();
        vsyncFailed=displayVsyncFailed;
        // Remember only a stream that actually connected, including one ended
        // by HOME/forced close. A failed attempt never replaces the recent PC.
        if(s.streaming && deviceSelection.connected(s.activeDeviceId))save();
        if(!s.authenticated && wasAuthenticated){keyboardText.clear();draftDevice.clear();}
        if(!s.activeDeviceId.empty() && s.activeDeviceId!=draftDevice){
            if(!draftDevice.empty()){stopKeyboard();keyboardText.clear();}
            draftDevice=s.activeDeviceId;
        }
        if(s.activeDeviceId!=safetyDevice)loadSafety(s.activeDeviceId);
        if(s.streaming && s.privacyKnown && !s.activeDeviceId.empty() &&
           (!lastPrivacyMode || *lastPrivacyMode!=int(s.privacyMode))){
            lastPrivacyMode=int(s.privacyMode);
            if(safetyProfiles.contains(s.activeDeviceId) || safetyProfiles.size()<16){
                safetyProfiles[s.activeDeviceId]["privacy_mode"]=int(s.privacyMode);
                safetyProfiles[s.activeDeviceId].erase("privacy_screen");save();
            }else saveError="已保存16台电脑的安全设置，本次隐私状态无法保存";
        }
        if(s.streaming!=wasStreaming || s.authenticated!=wasAuthenticated){stack.clear();buttons.clear();touchTarget=-1;hit=-1;touchDown=false;draining=true;
            if(s.authenticated && !s.streaming)push(Page::Home);
            stopKeyboard();
            if(s.streaming){
                connectedAt=SDL_GetTicks();
            }
        }
        if(!s.streaming)safetyQueued=false;
        if(s.streaming && s.controlChannelReady && !s.activeDeviceId.empty() && !safetyQueued){
            // Apply the full effective policy, including unsaved defaults. A
            // restore-only saved profile must still select temporary mute.
            safetyAction(19,s,autoLock,true);
            applyRemoteSound(s,true);
            safetyQueued=true;
        }
        if(sendingText && s.textRevision>textRevisionAtSend && !s.textPending && s.textResult>=2){
            sendingText=false;notice=s.textNotice;
            if(s.textResult==2){keyboardText.clear();SDL_StopTextInput();stack.clear();draining=true;}
        }
        wasStreaming=s.streaming;wasAuthenticated=s.authenticated;
        if(s.authenticated && !s.streaming && stack.empty())push(Page::Home);
        if(s.authenticated && !s.streaming && s.stage=="takeover" && !s.takeoverDeviceId.empty() &&
           shownTakeoverRevision!=s.takeoverRevision){
            stopKeyboard();stack.clear();buttons.clear();push(Page::Takeover);
            shownTakeoverRevision=s.takeoverRevision;draining=true;
        }else if(!stack.empty() && stack.back().page==Page::Takeover &&
                 (s.stage!="takeover" || s.takeoverDeviceId.empty())){
            stack.clear();buttons.clear();push(Page::Home);draining=true;
        }
        if(!s.qualityPending && Uint32(SDL_GetTicks()-settingsSentAt)>1000)loadSettings(s);
        if(deviceListRevision!=s.devicesRevision || resolvedDeviceId!=deviceSelection.selected()) {
            selectedDevice=deviceSelection.resolve(s.devices);
            device=s.devices.empty()?"尚未发现电脑":s.devices[selectedDevice].value("alias",std::string("电脑"));
            deviceListRevision=s.devicesRevision;
            resolvedDeviceId=deviceSelection.selected();
        }
    }
    void pointer(bool down,int x,int y){
        if(!active() || draining)return;
        if(down){pointerX=x;pointerY=y;}SDL_Point point{pointerX,pointerY};
        if(down && !touchDown){touchTarget=-1;touchStartY=y;for(size_t i=0;i<buttons.size();++i)if(buttons[i].enabled&&SDL_PointInRect(&point,&buttons[i].box)){touchTarget=int(i);stack.back().focus=int(i);}}
        if(down && touchTarget>=0 && !SDL_PointInRect(&point,&buttons[touchTarget].box))touchTarget=-1;
        if(down && stack.back().page==Page::Devices && std::abs(y-touchStartY)>40){deviceOffset=std::max(0,deviceOffset+(y<touchStartY?1:-1));touchTarget=-1;touchStartY=y;}
        if(!down && touchDown && touchTarget>=0 && SDL_PointInRect(&point,&buttons[touchTarget].box))hit=touchTarget;
        touchDown=down;if(!down)touchTarget=-1;
    }
    void event(const SDL_Event &e){if(!active()||draining)return;
        if(e.type==SDL_MOUSEBUTTONDOWN && e.button.button==SDL_BUTTON_LEFT)pointer(true,e.button.x,e.button.y);
        if(e.type==SDL_MOUSEBUTTONUP && e.button.button==SDL_BUTTON_LEFT)pointer(false,e.button.x,e.button.y);
        if(e.type==SDL_MOUSEMOTION && touchDown)pointer(true,e.motion.x,e.motion.y);
        if(stack.back().page==Page::Keyboard && !sendingText && e.type==SDL_TEXTINPUT && keyboardText.size()+std::string(e.text.text).size()<=2048)keyboardText+=e.text.text;
        if(stack.back().page==Page::Keyboard && !sendingText && SDL_IsTextInputActive() &&
           e.type==SDL_KEYDOWN && e.key.keysym.sym==SDLK_BACKSPACE && !keyboardText.empty()){
            size_t end=keyboardText.size()-1;
            while(end && (static_cast<unsigned char>(keyboardText[end])&0xc0)==0x80)--end;
            keyboardText.resize(end);
        }
        if(e.type==SDL_MOUSEWHEEL && stack.back().page==Page::Devices)deviceOffset=std::max(0,deviceOffset-e.wheel.y);
    }
    bool input(const LiveInput &in,const uu::Snapshot &s,bool touchHeld){
        const bool before=captures();
        if(draining){if(!in.held && !touchHeld && !in.confirm && !in.cancel && !in.toolbar && !in.network && !in.qualityMenu && !in.keyboard && !in.disconnect)draining=false;return true;}
        if(s.streaming && (in.toolbar || in.network || in.qualityMenu || in.keyboard || in.disconnect)){
            stopKeyboard();
            client.command("release");if(in.toolbar && active()){stack.clear();buttons.clear();draining=true;return true;}
            SDL_StopTextInput();stack.clear();push(in.network?Page::More:in.qualityMenu?Page::Quality:in.keyboard?Page::Keyboard:in.disconnect?Page::Disconnect:Page::Toolbar);loadSettings(s);return true;
        }
        if(!active())return before;
        if(in.cancel){if(stack.back().page==Page::Takeover)action(9300,s);else back();return true;}
        auto &frame=stack.back();if(frame.focus<0 || frame.focus>=int(buttons.size()))frame.focus=0;
        const int dx=int(in.right)-int(in.left),dy=int(in.down)-int(in.up);
        if((dx||dy) && !buttons.empty()){
            const auto origin=buttons[frame.focus].box;double best=1e9;int next=frame.focus;
            for(size_t i=0;i<buttons.size();++i)if(buttons[i].enabled && int(i)!=frame.focus){auto b=buttons[i].box;double x=b.x+b.w*.5-origin.x-origin.w*.5,y=b.y+b.h*.5-origin.y-origin.h*.5;
                double forward=dx?x*dx:y*dy,side=dx?std::abs(y):std::abs(x);if(forward>1&&forward+side*3<best){best=forward+side*3;next=int(i);}}
            frame.focus=next;if(frame.page==Page::Schemes && next<uu::kMouseSchemeCount)selectPreviewScheme(next+1);
        }
        if(hit>=0 && hit<int(buttons.size())){frame.focus=hit;hit=-1;if(buttons[frame.focus].enabled)action(buttons[frame.focus].action,s);}
        else if(in.confirm && !buttons.empty() && buttons[frame.focus].enabled)action(buttons[frame.focus].action,s);
        return true;
    }
    void draw(SDL_Renderer *r,Fonts &f,const uu::Snapshot &snapshot,const uu::StreamStatsSnapshot &stats){
        if(!active()){
            if(snapshot.streaming && int32_t(modeNoticeUntil-SDL_GetTicks())>0){
                rounded(r,{430,78,420,54},panel,12);
                aligned(r,f.small,inputMode?"手柄直连":"键鼠映射",{430,78,420,54},ink,true);
            }return;
        }
        auto &frame=stack.back(); const auto page=frame.page;
        buttons.clear();
        auto add=[&](int x,int y,int w,int h,std::string title,int action,bool enabled=true,bool chosen=false,std::string value="",Kind kind=Kind::Button){
            buttons.push_back({{x,y,w,h},std::move(title),action,enabled,chosen,std::move(value),kind});
        };
        auto row=[&](int n,std::string title,int action,bool enabled=true,bool chosen=false,std::string value=""){
            add(848,176+n*76,376,64,std::move(title),action,enabled,chosen,std::move(value),Kind::Menu);
        };
        auto info=[&](int n,const std::string &name,const std::string &value){
            aligned(r,f.small,name,{848,176+n*62,210,50},label);
            aligned(r,f.small,value,{1064,176+n*62,160,50},ink);
            rect(r,848,226+n*62,376,1,SDL_Color{63,67,74,255});
        };

        const bool drawer=page!=Page::Home && page!=Page::Devices && page!=Page::Gamepad &&
            page!=Page::Schemes && page!=Page::MappingEditor && page!=Page::MappingKeys && page!=Page::MappingSeed &&
            page!=Page::MappingModifier && page!=Page::Guide && page!=Page::Login && page!=Page::Keyboard && page!=Page::About && page!=Page::More && page!=Page::Network && page!=Page::Logout && page!=Page::StreamPreview && page!=Page::DecodeProfile && page!=Page::ControllerGuide && page!=Page::Takeover;
        if(!snapshot.streaming || !drawer)backdrop(r);
        if(drawer) {

            rect(r,0,0,1280,720,{0,0,0,216});rounded(r,{824,32,424,624},panel,13);
        }
        std::string title;
        switch(page) {
        case Page::Takeover: {
            title="接管电脑";
            std::string name="这台电脑";
            for(const auto &entry:snapshot.devices){
                if(entry.value("device_id",std::string{})==snapshot.takeoverDeviceId){
                    name=entry.value("alias",name);break;
                }
            }
            centered(r,f.normal,fit(f.normal,name,1040),190);
            centered(r,f.small,"电脑正在被另一台设备远控。",270,label);
            centered(r,f.small,"接管后，对方的远控连接会断开。",320,label);
            add(280,430,320,72,"取消",9300);
            add(640,430,360,72,"接管并连接",9301);
            centered(r,f.hint,"请在60秒内确认；按 B 可取消",548,label);
            break;
        }
        case Page::Home: {
            brand(r,f);
            add(736,48,176,48,"切换设备",10);add(928,48,128,48,"刷新",90);add(1072,48,144,48,"账号",11);
            const bool hasDevice=!snapshot.devices.empty() && selectedDevice>=0 &&
                                  selectedDevice<int(snapshot.devices.size());
            const auto selectedState=hasDevice?deviceState(snapshot.devices[selectedDevice]):DeviceState::Offline;
            // Only confirmed Online gets green; all non-CONNECTED states are offline/muted.
            const auto chipBg=selectedState==DeviceState::Online?SDL_Color{40,62,52,255}:panel;
            const auto chipFg=selectedState==DeviceState::Online?SDL_Color{150,213,172,255}:label;
            rounded(r,{65,142,96,36},chipBg,18);
            aligned(r,f.small,deviceStateText(selectedState),{65,142,96,36},chipFg,true);
            aligned(r,f.normal,device,{177,142,1038,36},ink);
            add(65,202,650,356,"进入桌面",12,hasDevice && mayStartSession(snapshot) &&
                connectableDevice(snapshot.devices[selectedDevice]),false,"",Kind::Tile);

            aligned(r,f.normal,"连接前设置",{775,208,420,42},ink);
            add(homePictureRow.x,homePictureRow.y,homePictureRow.w,homePictureRow.h,"画面预设",21,
                mayStartSession(snapshot),false,std::to_string(snapshot.height)+"p · "+std::to_string(snapshot.fps)+"帧",Kind::Menu);
            add(homeInputModeRow.x,homeInputModeRow.y,homeInputModeRow.w,homeInputModeRow.h,"输入模式",53,
                true,false,inputMode?"手柄直连":"键鼠映射",Kind::Menu);
#ifdef __SWITCH__
            add(homeMicrophoneRow.x,homeMicrophoneRow.y,homeMicrophoneRow.w,homeMicrophoneRow.h,"耳麦直连",2350,true,false,
                microphoneAutoPref?"自动开启":snapshot.microphoneOffer?"手动开启":"关闭",Kind::Menu);
#endif
            homeHotkeys(r,f);
            break;
        }
        case Page::StreamPreview:
            centered(r,f.normal,"串流画面预览",286);
            centered(r,f.small,"正在连接电脑",340,label);
            add(1030,48,184,52,"工具栏",14);
            break;
        case Page::Devices:
            title="我的电脑";
            for(size_t i=size_t(deviceOffset);i<std::min<size_t>(snapshot.devices.size(),size_t(deviceOffset+5));++i) {
                const auto &d=snapshot.devices[i];const auto state=deviceState(d);
                std::string label=d.value("alias",std::string("电脑"));label+=" · ";label+=deviceStateText(state);
                add(80,160+(int(i)-deviceOffset)*85,1090,72,std::move(label),1000+int(i),connectableDevice(d));
            }
            if(snapshot.devices.empty())text(r,f.normal,"暂未发现电脑，请返回原界面登录或刷新",100,210,label);
            break;
        case Page::Toolbar:{
            auto shortcut=[&](int i,const char *name,int id,bool enabled=true,bool selected=false){
                const auto b=toolbarShortcut(i);
                add(b.x,b.y,b.w,b.h,name,id,enabled,selected,"",Kind::Shortcut);
            };
            shortcut(0,"退出",20);
            shortcut(1,"键盘",2316,canOpenComputerKeyboard(snapshot));
            shortcut(2,sound?"声音":"已静音",48);
            shortcut(3,"麦克风",2355,true,snapshot.microphoneActive || snapshot.microphoneWanted);
            rect(r,848,160,376,1,{73,78,85,255});
            const char *names[]={"输入模式","键鼠映射方案","显示","安全","外设","更多","Windows 快捷操作"};
            constexpr int actions[]={53,50,21,22,23,24,25};
            static_assert(std::size(actions)==toolbarRowCount && std::size(names)==toolbarRowCount);
            for(int i=0;i<toolbarRowCount;++i){
                const auto b=toolbarRow(i);
                add(b.x,b.y,b.w,b.h,names[i],actions[i],true,false,
                    i==0?(inputMode?"手柄直连":"键鼠映射"):i==1?shortSchemeName(scheme):"",Kind::Menu);
            }
            break;}
        case Page::Display:
            title="显示";
            row(0,"画质与帧率",30,true,false,std::to_string(fps)+" FPS");
            row(1,"画面设置",31,true,false,std::to_string(resolution)+"p");
            row(2,"护眼暖色",32,true,false,warmDisplay?"开启":"关闭");
            break;
        case Page::Quality:title="画质与帧率";
            row(0,"60 帧",40,true,fps==60);row(1,"30 帧",41,true,fps==30);
            row(2,"画质档位",43,true,false,qualitySummary());
            row(3,"播放缓冲",47,true,false,std::to_string(bufferMs)+" ms");break;
        case Page::Picture:title="画面设置";row(0,"分辨率",44,true,false,std::to_string(resolution)+"p");row(1,"视频编码",45,true,false,codec?"H.265":"H.264");row(2,"垂直同步",46,true,false,vsyncFailed?"未能应用":vsync?"开启":"关闭");break;
        case Page::Resolution:
            title="串流分辨率";
            row(0,"960 × 540",400+540,desktopResolutionFollow,
                resolution==540,desktopResolutionFollow?"":"需桌面跟随");
            row(1,"1280 × 720",400+720,true,resolution==720);
            row(2,"1920 × 1080",400+1080,true,resolution==1080);
            add(848,404,376,64,"电脑桌面跟随",440,true,desktopResolutionFollow,"",Kind::Toggle);
            aligned(r,f.hint,desktopResolutionFollow?"连接或选分辨率时尝试调整电脑":
                "视频缩放最低720p；540p需桌面跟随",{848,478,376,36},label);
            multilineHint(r,f.hint,snapshot.desktopResolutionNotice,{848,521,376,72},label);
            aligned(r,f.hint,!snapshot.streaming?"连接后核对实际视频尺寸":stats.width>0 && stats.height>0?
                "实际视频 "+std::to_string(stats.width)+"×"+std::to_string(stats.height):"实际视频：待接收",
                {848,601,376,28},label);
            break;
        case Page::Codec:title="视频编码";row(0,"H.264",500,true,codec==0);row(1,"H.265",501,true,codec==1);break;
        case Page::QualityPreset:title="画质";{
            const int activePreset=customQuality?uu::qualityPresetIndexForMbps(customMbps):-1;
            for(int i=0;i<uu::qualityPresetCount;++i)row(i,uu::qualityPresets[i].name,510+i,true,activePreset==i,
                "最高 "+std::to_string(uu::qualityPresets[i].maxBitrateMbps)+" Mbps");
            aligned(r,f.hint,"卡顿时先核对实际视频尺寸与帧率",{848,560,376,28},label);
            }break;
        case Page::Bitrate:break; // Reserved page ID while the custom entry is hidden.
        case Page::Playout:title="播放缓冲";{int values[]={0,8,16,24,35};for(int i=0;i<5;++i)row(i,std::to_string(values[i])+" ms",550+values[i],true,bufferMs==values[i]);}
            aligned(r,f.small,"缓冲越低越跟手；网络不稳时更易卡顿",{848,556,376,60},label);break;
        case Page::Peripherals:title="外设";row(0,"手柄设备",13);row(1,"Switch 文字输入",55);row(2,"触屏操作",54,true,false,nativeMultitouch?"平板多点触控":"手机鼠标指针");row(3,"鼠标设置",59);row(4,"手柄震动",784,true,false,vibrationName());
#ifdef __SWITCH__
            row(5,"耳麦直连",2350,true,false,snapshot.microphoneActive?"已开启":snapshot.microphoneWanted?"正在恢复":"已关闭");
#endif
            break;
        case Page::Microphone:{
            title="耳麦直连";
            auto micRow=[&](int n,std::string text,int action,bool enabled,std::string value=""){
                const auto box=microphoneRow(n);
                add(box.x,box.y,box.w,box.h,std::move(text),action,enabled,false,std::move(value),Kind::Menu);
            };
            micRow(0,"下次连接协商耳麦",2351,!snapshot.streaming && mayStartSession(snapshot),
                microphoneOfferPref?"已开启":"已关闭");
            micRow(1,"连接时自动开启",2354,snapshot.streaming?snapshot.microphoneCompatible:mayStartSession(snapshot),
                microphoneAutoPref?"已开启":"已关闭");
            micRow(2,snapshot.microphoneActive?"关闭耳麦":snapshot.microphoneWanted?"取消耳麦恢复":"开启耳麦",2352,
                snapshot.streaming && (snapshot.microphoneWanted || snapshot.microphoneCompatible),
                snapshot.microphoneActive?"电平 "+std::to_string(snapshot.microphoneLevel)+"%":"");
            micRow(3,"打开 Windows 听写",2353,
                snapshot.streaming && snapshot.microphoneActive && snapshot.controlChannelReady);
            aligned(r,f.small,"先点电脑输入框，再打开听写",microphoneHelp(0),label);
            aligned(r,f.small,"电脑选择 UU 虚拟麦克风",microphoneHelp(1),label);
            multilineHint(r,f.hint,snapshot.microphoneNotice.empty()
                ?"离开应用会暂停采集":snapshot.microphoneNotice,microphoneNotice,label);
            break;}
        case Page::Vibration:title="手柄震动";
            for(int i=0;i<4;++i)row(i,vibrationNames[i],780+i,true,vibration==vibrationLevels[i]);
            aligned(r,f.small,"仅手柄直连模式生效",{848,490,376,36},label);
            aligned(r,f.small,"由电脑游戏发出震动；菜单打开时暂停",{848,528,376,60},label);break;
        case Page::Gamepad:{
            title="手柄设备";text(r,f.normal,"已连接手柄",90,180,ink);
            for(int i=0;i<2;++i)add(85,235+i*94,510,74,"玩家 "+std::to_string(i+1)+" · "+controllerTitle(i),900+i,true,selectedController==i,"",Kind::Menu);
            add(85,438,510,66,"连接手柄／调整顺序",615,true,false,"",Kind::Menu);
            add(680,230,490,64,"远程按键布局",613,inputMode && controllerConnected[selectedController],false,legendFor(selectedController)==uu::PadLegend::Switch?(xboxLayout?"按字母":"按位置"):"标准位置",Kind::Menu);
            add(680,318,490,64,"操作说明",618,controllerConnected[selectedController],false,"玩家 "+std::to_string(selectedController+1),Kind::Menu);
            const bool canChoose=controllerConnected[selectedController] && !controllerFixedSwitch[selectedController] && controllerLayouts[selectedController]==uu::PadLayout::Full;
            add(680,406,490,64,"手柄图示",617,canChoose,false,canChoose?(controllerIllustrations[selectedController]==0?"Switch":controllerIllustrations[selectedController]==1?"Xbox 360":"PS4"):controllerConnected[selectedController]?"Joy-Con 自动识别":"未连接",Kind::Menu);
            }break;
        case Page::Schemes: {
            title=std::string("键鼠映射方案  /  ")+schemeName(draft);
            for(int i=0;i<uu::kMouseSchemeCount;++i){
                const auto tab=std::string(defaultScheme==i+1?"★ ":"")+shortSchemeName(i+1);
                add(59+168*i,112,154,49,tab,3400+i,true,draft==i+1,"",Kind::Tab);
            }
            const auto &p=profiles[draft-1];
            add(69,184,196,48,"表按键",3410,true,previewLayer==0,"",Kind::Tab);
            add(276,184,196,48,"里按键",3411,p.modifier>=0,previewLayer==1,"",Kind::Tab);
            const auto sticks=std::string("左摇杆  ")+stickName(p.stick(0,previewLayer!=0))+
                "     右摇杆  "+stickName(p.stick(1,previewLayer!=0));
            aligned(r,f.small,sticks,{502,184,707,48},label);
            constexpr int keys[]={uu::A,uu::B,uu::X,uu::Y,uu::L,uu::R,uu::ZL,uu::ZR,
                uu::Left,uu::Up,uu::Right,uu::Down,uu::L3,uu::R3,uu::Minus,uu::Plus};
            int slot=0;
            for(int key:keys){
                if(previewLayer && (key==p.modifier || key==uu::Plus))continue;
                auto name=std::string(uu::padKeyNames[key]);
                if(previewLayer)name=std::string(uu::padKeyNames[p.modifier])+" + "+name;
                else if(key==p.modifier || key==uu::Plus || key==p.tapButton){
                    const auto type=p.buttons[0][key].type;
                    name+=(type==uu::BindType::Slow || type==uu::BindType::Fast)?" 按住":" 短按";
                }
                auto value=bindingName(p.binding(key,previewLayer!=0));
                if(!previewLayer && key==p.modifier && p.buttons[0][key].type==uu::BindType::None)
                    value="按住切到里按键";
                const int x=69+(slot%4)*288,y=252+(slot/4)*62;++slot;
                rounded(r,{x,y,275,49},panel,8);
                aligned(r,f.hint,name,{x+14,y,120,49},label);
                aligned(r,f.hint,value,{x+135,y,127,49},ink);
            }
            aligned(r,f.hint,"L + ＋ 打开菜单    ·    菜单顶部点麦克风即可开关",{70,502,1139,42},label);
            add(69,567,370,56,draft==scheme?"当前方案":"使用此方案",62,draft!=scheme);
            add(454,567,370,56,draft==defaultScheme?"★ 连接默认":"☆ 设为默认",3409,true,draft==defaultScheme);
            add(839,567,370,56,"编辑此方案",3408);
            break;}
        case Page::MappingEditor:{
            title=std::string("编辑  /  ")+schemeName(mappingTarget);
            add(69,118,210,52,"表按键",3440,true,!mappingLayer,"",Kind::Tab);
            add(290,118,210,52,"里按键",3441,mappingDraft.modifier>=0,mappingLayer!=0,"",Kind::Tab);
            const std::string modifier=mappingDraft.modifier<0?"未设置":uu::padKeyNames[mappingDraft.modifier];
            add(511,118,298,52,"里键修饰： "+modifier,3444);
            add(820,118,190,52,"从预设复制",3446);
            add(1021,118,188,52,"恢复预设",3448);
            constexpr int keys[]={uu::A,uu::B,uu::X,uu::Y,uu::L,uu::R,uu::ZL,uu::ZR,
                uu::Left,uu::Up,uu::Right,uu::Down,uu::L3,uu::R3,uu::Minus,uu::Plus};
            for(int i=0;i<uu::PadKeyCount;++i){
                const int key=keys[i];
                const bool reserved=key==uu::Plus || key==mappingDraft.modifier;
                auto name=std::string(uu::padKeyNames[key]);
                if((reserved || key==mappingDraft.tapButton) && !mappingLayer){
                    const auto type=mappingDraft.buttons[0][key].type;
                    name+=(type==uu::BindType::Slow || type==uu::BindType::Fast)?" 按住":" 短按";
                }
                name+="  ·  "+bindingName(mappingDraft.buttons[mappingLayer][key]);
                add(69+(i%4)*288,194+(i/4)*64,275,54,std::move(name),3420+key,!mappingLayer || !reserved);
            }
            add(69,474,275,56,std::string("左摇杆：")+stickName(mappingDraft.sticks[mappingLayer][0]),3442);
            add(357,474,275,56,std::string("右摇杆：")+stickName(mappingDraft.sticks[mappingLayer][1]),3443);
            add(645,474,275,56,"死区 "+std::to_string(mappingDraft.deadZone)+"%",3445);
            add(933,474,275,56,"保存修改",3447);
            add(69,548,419,52,"减速时："+std::to_string(mappingDraft.slowPercent)+"%",3449);
            add(501,548,419,52,"加速时："+std::to_string(mappingDraft.fastPercent)+"%",3450);
            aligned(r,f.hint,"点击切换倍率；两种调速同时按时为原速",{933,548,275,52},label);
            break;}
        case Page::MappingSeed:
            title="从预设复制";
            for(int i=0;i<uu::kCustomMouseScheme-1;++i)
                add(116+(i%2)*542,177+(i/2)*100,500,76,schemeName(i+1),3520+i);
            aligned(r,f.small,"复制到编辑草稿，保存后应用",{116,508,1040,58},label,true);
            break;
        case Page::MappingModifier:{
            title="选择里键修饰键";
            add(70,145,270,64,"不用里按键",3500,true,mappingDraft.modifier<0);
            int next=1;
            for(int i=0;i<uu::PadKeyCount;++i)if(i!=uu::Plus){
                const int n=next++;
                add(70+(n%4)*288,145+(n/4)*87,270,64,uu::padKeyNames[i],3501+i,true,mappingDraft.modifier==i);
            }
            aligned(r,f.small,"按住切换里按键；也可为这颗键绑定按住调速。",{70,510,1140,58},label);
            break;}
        case Page::MappingKeys:{
            title=std::string(mappingLayer?"里按键  /  ":"表按键  /  ")+uu::padKeyNames[mappingButton];
            const char *tabs[]={"键盘","鼠标","串流"};
            for(int i=0;i<3;++i)add(70,136+68*i,216,54,tabs[i],3580+i,true,bindingTab==i,"",Kind::Tab);
            add(70,416,216,54,"未分配",3610);
            if(mappingLayer)add(70,484,216,54,"沿用表按键",3611);
            if(!bindingTab){
                const char *groups[]={"字母数字","功能键","方向／编辑","符号／小键盘"};
                for(int i=0;i<4;++i)add(315+i*224,132,207,48,groups[i],3590+i,true,bindingPage==i,"",Kind::Tab);
                auto key=[&](int index,int vk){
                    add(315+(index%9)*100,203+(index/9)*57,92,48,keyName(vk),4000+vk,true,bindingKey==vk);
                };
                if(bindingPage==0){
                    for(int i=0;i<26;++i)key(i,65+i);
                    for(int i=0;i<10;++i)key(26+i,48+i);
                }else if(bindingPage==1){
                    for(int i=0;i<24;++i)key(i,112+i);
                    for(int i=0;i<4;++i)key(24+i,modKeys[i]);
                }else if(bindingPage==2){
                    for(int i=0;i<28;++i)key(i,navigationKeys[i]);
                }else{
                    for(int i=28;i<int(std::size(navigationKeys));++i)key(i-28,navigationKeys[i]);
                    for(int i=0;i<10;++i)key(int(std::size(navigationKeys))-28+i,96+i);
                }
                for(int i=0;i<4;++i)add(315+122*i,453,110,47,keyName(modKeys[i]),3570+i,true,bindingMods&(1<<i),"",Kind::Tab);
                aligned(r,f.small,"加修饰键组成快捷键",{811,453,388,47},label);
                std::string shortcut;
                for(int i=0;i<4;++i)if((bindingMods&(1<<i)) && bindingKey!=modKeys[i])shortcut+=keyName(modKeys[i])+"+";
                if(bindingKey)shortcut+=keyName(bindingKey);
                else shortcut="选择一个键";
                aligned(r,f.small,shortcut,{315,527,475,58},ink);
                add(808,527,398,58,"确认绑定",3560,bindingKey!=0);
            }else if(bindingTab==1){
                const char *choices[]={"鼠标左键","鼠标右键","鼠标中键","滚轮向上","滚轮向下","按住减速","按住加速"};
                const bool canHold=mappingButton!=uu::Plus;
                for(int i=0;i<7;++i)add(322+(i%2)*433,145+(i/2)*86,405,68,choices[i],3600+i,i<5 || canHold);
                if(mappingButton==mappingDraft.modifier || mappingButton==mappingDraft.tapButton)
                    aligned(r,f.hint,"调速在按住时生效；保留原有里按键切换。",{322,518,838,42},label);
            }else{
                add(322,145,405,68,"关闭耳麦",3608);
                add(755,145,405,68,"打开键盘",3607);
            }
            break;}

        case Page::XboxLayout:title="远程按键布局";
            row(0,"按位置",602,true,xboxLayout==0);row(1,"按字母",603,true,xboxLayout==1);
            aligned(r,f.small,"只改变电脑收到的游戏按键",{848,350,376,36},ink);
            aligned(r,f.small,"按位置：下侧键 → Xbox A",{848,399,376,36},label);
            aligned(r,f.small,"按字母：逻辑 A → Xbox A",{848,439,376,36},label);
            aligned(r,f.small,"本地仍为右侧确认、下侧返回",{848,495,376,36},label);
            aligned(r,f.hint,"所有 Switch / Joy-Con 玩家共用",{848,550,376,36},label);break;
        case Page::InputMode:title="输入模式";
            row(0,"手柄直连",601,true,draftInputMode==1);row(1,"键鼠映射",600,true,draftInputMode==0);
            aligned(r,f.small,"确认后记住，下次连接继续使用",{848,350,376,52},label);
            aligned(r,f.small,"键鼠仅由玩家 1 操作",{848,410,376,36},label);
            row(4,"确认切换",604,draftInputMode!=inputMode);row(5,"取消",605);break;
        case Page::ControllerLegend:title="完整手柄图示";
            for(int i=0;i<3;++i)row(i,legendNames[i],910+i,controllerConnected[selectedController] && !controllerFixedSwitch[selectedController] && controllerLayouts[selectedController]==uu::PadLayout::Full,controllerIllustrations[selectedController]==i);
            aligned(r,f.small,"玩家 "+std::to_string(selectedController+1)+"：按实际手柄选择",{848,430,376,40},label);
            aligned(r,f.small,"Xbox / PS 按标准位置发送",{848,480,376,36},label);
            aligned(r,f.hint,"电脑输出：Xbox 360 兼容手柄",{848,526,376,36},label);break;
        case Page::ControllerGuide:{
            title="手柄操作说明";
            for(int i=0;i<2;++i)add(85+i*255,114,235,48,"玩家 "+std::to_string(i+1)+(selectedController==i?" · 当前":""),900+i,true,selectedController==i,"",Kind::Tab);
            add(680,114,235,48,"本地菜单",906,true,!guideRemote,"",Kind::Tab);
            add(935,114,235,48,"远程游戏",907,true,guideRemote,"",Kind::Tab);
            aligned(r,f.normal,controllerTitle(selectedController),{90,177,510,42},ink);
            if(!controllerConnected[selectedController]){aligned(r,f.small,"该玩家尚未连接手柄",{90,285,510,60},label);break;}
            const auto layout=controllerLayouts[selectedController];const auto legend=legendFor(selectedController);
            controllerDiagram(r,f,layout,legend);
            aligned(r,f.small,layout==uu::PadLayout::Full?"正面按键 · 简化图":"横握：摇杆在左，面键在右",{90,585,510,36},label,true);
            if(!guideRemote){
                aligned(r,f.small,"本地菜单 · 按 Switch 位置操作",{680,205,490,44},label);
                for(int i=0;i<2;++i){
                    const SDL_Rect card{680+i*255,275,235,72};rounded(r,card,panel,10);
                    aligned(r,f.small,std::string(i==0?"右侧 ":"下侧 ")+faceName(selectedController,i)+(i==0?" → 确认":" → 返回"),card,ink,true);
                }
                aligned(r,f.small,layout==uu::PadLayout::Full?"摇杆或方向键移动选项":"横握 Joy-Con 使用摇杆移动",{680,385,490,44},label);
                aligned(r,f.small,"本地规则固定，不随远程布局改变",{680,431,490,44},label);
                const char *menu=layout==uu::PadLayout::LeftJoy?"本地菜单：触屏或另一只手柄的组合键":layout==uu::PadLayout::RightJoy?"按住 SL，再按 ＋ 打开或收起菜单":legend==uu::PadLegend::Xbox?"按住 LB，再按 Start 打开或收起菜单":legend==uu::PadLegend::PlayStation?"按住 L1，再按 OPTIONS 打开或收起菜单":"按住 L，再按 ＋ 打开或收起菜单";
                aligned(r,f.small,menu,{680,493,490,60},label);
            }else if(!gamepadMode()){
                aligned(r,f.normal,"当前为键鼠映射",{680,205,490,44},ink);
                aligned(r,f.small,"仅玩家 1 操作电脑",{680,275,490,44},label);
                aligned(r,f.small,"按键随当前键鼠方案发送",{680,335,490,44},label);
                aligned(r,f.small,"在 L + ＋ 菜单打开键鼠映射方案",{680,420,490,64},label);
            }else{
                const char *layoutName=legend==uu::PadLegend::Switch?(xboxLayout?"远程游戏 · 按字母":"远程游戏 · 按位置"):"远程游戏 · 标准布局";
                aligned(r,f.small,layoutName,{680,205,490,44},label);
                static constexpr int sources[]={2,3,0,1};
                static constexpr const char *positions[]={"右侧 ","下侧 ","上侧 ","左侧 "};
                for(int i=0;i<4;++i){
                    const int source=sources[i];const SDL_Rect card{680+(i%2)*255,265+(i/2)*76,235,64};rounded(r,card,panel,10);
                    aligned(r,f.small,std::string(positions[source])+faceName(selectedController,source)+" → "+outputName(source),card,ink,true);
                }
                if(layout!=uu::PadLayout::Full){
                    aligned(r,f.small,"SL / SR → LB / RB",{680,430,490,32},label);
                    aligned(r,f.small,layout==uu::PadLayout::LeftJoy?"L / ZL → LT / RT":"R / ZR → LT / RT",{680,466,490,32},label);
                    aligned(r,f.small,layout==uu::PadLayout::LeftJoy?"− → Start":"＋ 短按 → Start",{680,502,490,32},label);
                    aligned(r,f.hint,"单摇杆；没有独立十字键和第二摇杆",{680,540,490,26},label);
                }else if(legend==uu::PadLegend::PlayStation){
                    aligned(r,f.small,"L1 / R1 → LB / RB；L2 / R2 → LT / RT",{680,430,490,36},label);
                    aligned(r,f.small,"摇杆、方向键按标准布局发送",{680,472,490,36},label);
                    aligned(r,f.small,"OPTIONS / SHARE → Start / Back",{680,514,490,36},label);
                }else{
                    aligned(r,f.small,"摇杆、方向键、肩键按标准布局发送",{680,436,490,44},label);
                    aligned(r,f.small,legend==uu::PadLegend::Xbox?"START / BACK → Start / Back":"＋ / − → Start / Back",{680,500,490,36},label);
                }
                aligned(r,f.hint,"电脑输出：Xbox 360 兼容手柄",{680,575,490,26},label);
                if(legend==uu::PadLegend::PlayStation)aligned(r,f.hint,"触摸板点击 / 滑动尚未接入",{680,601,490,30},label);
            }
            }break;
        case Page::Touch:title="触屏操作";
            row(0,"平板多点触控",614,true,nativeMultitouch);
            row(1,"手机鼠标指针",610,true,!nativeMultitouch);
            aligned(r,f.small,nativeMultitouch?"像平板一样，直接触摸电脑画面":"滑动画面移动指针，轻点执行左键",{848,365,376,45},label);
            aligned(r,f.small,nativeMultitouch?"支持多指操作，由电脑应用响应":"按住左键按钮，再用另一指拖动",{848,415,376,45},label);
            aligned(r,f.small,nativeMultitouch?"适合触屏应用与多点手势":"右侧滑动条滚动，旁边按钮为中键",{848,465,376,45},label);break;
        case Page::Mouse:title="鼠标设置";{
            const char *names[]={"慢速","标准","快速","很快"};for(int i=0;i<4;++i)row(i,names[i],620+i,true,mouseSpeed==i);
            row(4,snapshot.cursorCapturePending?"等待电脑确认…":"恢复鼠标指针",759,
                snapshot.streaming && snapshot.textChannelReady && !snapshot.cursorCapturePending);
            aligned(r,f.hint,snapshot.cursorCaptureNotice.empty()?"点击后返回画面，查看指针是否恢复":snapshot.cursorCaptureNotice,{848,580,376,64},label);
            }break;
        case Page::Audio:title="声音";
            row(0,"播放声音",630,true,false,sound?"开启":"关闭");
            row(1,"输出设备",631,true,false,speakerOutputPref?"内置扬声器":"系统自动");
            {int values[]={25,50,75,100};for(int i=0;i<4;++i)row(i+2,"串流音量 "+std::to_string(values[i])+"%",640+values[i],true,volume==values[i]);}
            break;
        case Page::AudioOutput:{
            title="输出设备";
            row(0,"系统自动",632,true,!speakerOutputPref);
            row(1,"内置扬声器",633,true,speakerOutputPref);
            aligned(r,f.small,"耳机选系统自动；单独麦克风选扬声器",{848,354,376,58},label);
            {
                const auto level=speakerOutput.volumeLevel();
                const std::string hint=!speakerOutputPref?"音量键跟随系统当前输出设备":
                    level<0 && speakerOutput.volumeError()?"扬声器音量暂不可读":
                    speakerOutput.volumeButtonsAvailable() && level==0?"机身扬声器音量 0/15 · 串流已静音":
                    speakerOutput.volumeButtonsAvailable()?"机身扬声器音量 "+std::to_string(level)+"/"+std::to_string(speakerOutput.volumeMaximum())+" · 使用音量键调节":
                    speakerOutput.volumeError()?"机身音量键暂不可用":"连接后可用机身音量键调节";
                aligned(r,f.small,hint,{848,419,376,58},label);
            }
            using State=uu::SpeakerOutput::State;
            const auto status=speakerOutput.state();
            const char *message=status==State::Automatic?"跟随耳机／扬声器自动切换":
                status==State::Waiting?"连接且回到应用后生效":
                status==State::Active?"系统已确认扬声器输出":
                status==State::Unconfirmed?"输出设备被系统更改，可重选重试":
                status==State::Failed?"切换失败，可重选重试":"已请求内置扬声器输出";
            aligned(r,f.hint,message,{848,493,376,56},status==State::Failed?SDL_Color{255,170,140,255}:label);
            if(status==State::Failed || speakerOutput.error() || speakerOutput.volumeError()){
                const auto code=speakerOutput.error()?speakerOutput.error():speakerOutput.volumeError();
                char error[48];std::snprintf(error,sizeof error,"错误码 0x%X",code);
                aligned(r,f.hint,error,{848,555,376,32},label);
            }
            break;}
        case Page::Guide:title="操作说明";
            rounded(r,{90,160,1100,420},panel,12);
            {const char *left[]={"首页退出","串流菜单","游戏菜单","触屏操作","切换模式"};
             const char *right[]={"在首页长按 ＋，退出应用并返回启动器","按住 L，再按 ＋ 打开或收起菜单；两种模式通用","手柄直连时单独按 ＋，操作电脑游戏的菜单","外设中可选平板多点触控，或手机鼠标指针","进入外设的输入模式页面，选择后确认切换"};
             for(int i=0;i<5;++i){aligned(r,f.normal,left[i],{120,185+i*72,200,56},ink);aligned(r,f.small,right[i],{355,185+i*72,800,56},label);}}break;
        case Page::More:
        case Page::Network:title=page==Page::More?"更多 · 网络信息":"网络信息";{
            aligned(r,f.normal,"网络延迟  "+(stats.rttMs>=0?std::to_string(stats.rttMs)+" ms":"--"),{90,130,700,60},
                    streamHealthColor(stats.health.latency,ink));
            aligned(r,f.hint,"连接信息",{90,194,510,25},label);aligned(r,f.hint,"播放性能",{660,194,510,25},label);
            const char *names[]={"连接通道","被控端地址","控制端地址","客户端版本","客户端系统","解码耗时","显示帧率","视频码率","包缺口","连接时间"};
            const std::string values[]={stats.transport,stats.remoteEndpoint,stats.localEndpoint,UU_VERSION,"Nintendo Switch",
                formatMillis(stats.decodeMs),number(stats.presentFps)+" FPS",formatMbps(stats.video.bitrateMbps),formatPercent(stats.video.initialGapPercent),
                snapshot.streaming?std::to_string((SDL_GetTicks()-connectedAt)/1000)+" 秒":"--"};
            for(int i=0;i<10;++i){
                const int col=i/5,line=i%5,x=90+col*570,y=220+line*53;
                aligned(r,f.small,names[i],{x,y,160,42},label);
                if(i==1 || i==2)endpointValue(r,f,values[i],{x+180,y-3,330,50});
                else aligned(r,f.small,values[i],{x+180,y,330,42},
                    i==6?streamHealthColor(stats.health.playback,ink):i==8?
                    streamHealthColor(uu::initialGapHealth(stats.video.initialGapPercent),ink):ink);
            }
            rect(r,90,502,1100,1,{63,67,74,255});
            const char *codecNames[]={"视频编码 / 实际尺寸","编码器信息","解码器"};
            const std::string codecValues[]={stats.codec+(stats.width>0 && stats.height>0?
                " · "+std::to_string(stats.width)+"×"+std::to_string(stats.height):""),stats.encoder,stats.decoder};
            for(int i=0;i<3;++i){const int x=90+i*370;aligned(r,f.hint,codecNames[i],{x,510,340,26},label);aligned(r,f.small,codecValues[i],{x,538,340,34},ink);}
            add(875,130,315,60,"常驻网络信息",754,true,networkOverlay,"",Kind::Toggle);
            add(930,579,260,48,"详细运行统计",56);
            }break;
        case Page::Stats:title="运行统计";
            info(0,"解码 / 显示 FPS",number(stats.decodeFps)+" / "+number(stats.presentFps));
            info(1,"解码耗时",formatMillis(stats.decodeMs));info(2,"包缺口",formatPercent(stats.video.initialGapPercent));
            info(3,"NACK / RTX",std::to_string(stats.nackSent)+" / "+std::to_string(stats.rtxRecovered));
            info(4,"解码错误 / 丢帧",std::to_string(stats.decodeErrors)+" / "+std::to_string(stats.droppedFrames));
            add(848,556,376,64,"解码耗时分析",856);break;
        case Page::DecodeProfile:title="解码耗时分析";{
#ifndef UU_LEAN_STATS
            const auto stages=uu::LiveTelemetry::decodeStages();
#endif
            auto precise=[](double value){char text[48];std::snprintf(text,sizeof text,"%.3f ms",value);return std::string(text);};
            auto cell=[&](int col,int line,const std::string &name,const std::string &value){
                const int x=90+col*570,y=178+line*58;
                aligned(r,f.small,name,{x,y,200,48},label);
                aligned(r,f.small,value,{x+210,y,300,48},ink);
            };
            cell(0,0,"解码总耗时",precise(stats.decodeMs));
#ifdef UU_LEAN_STATS
            cell(0,1,"提交与码流解析","未采集");
            cell(0,2,"取帧与完成等待","未采集");
            cell(0,3,"帧整理与发布","未采集");
#else
            cell(0,1,"提交与码流解析",precise(stages.sendUs/1000.0));
            cell(0,2,"取帧与完成等待",precise(stages.receiveUs/1000.0));
            cell(0,3,"帧整理与发布",precise(stages.publishUs/1000.0));
#endif
            cell(0,4,"CPU回传 / 原生发布",std::to_string(stats.cpuTransfers)+" / "+std::to_string(stats.nativePublished));
            cell(0,5,"解码器",stats.decoder);
            const char *modules[]={"CPU 频率","GPU 频率","内存频率","NVDEC 频率"};
            for(unsigned i=0;i<4;++i){
                std::string value;
                if(!runtimeProfile.sampled)value="尚未读取";
                else if(runtimeProfile.clockResults[i]){
                    char error[40];std::snprintf(error,sizeof error,"不可读 (0x%X)",runtimeProfile.clockResults[i]);value=error;
                }else value=number(double(runtimeProfile.clockHz[i])/1000000.0)+" MHz";
                cell(1,int(i),modules[i],value);
            }
            cell(1,4,"启动方式",runtimeProfile.isNso?"完整 NSP / NSO":"NRO");
            cell(1,5,"显示输出",uu::display::active()?"原生 deko3d":"SDL 回退");
#ifdef UU_LEAN_STATS
            aligned(r,f.hint,"精简统计已启用，分段计时关闭；总耗时含软件处理与等待",{90,542,1100,32},label);
#else
            aligned(r,f.hint,"分段值为近似平均；总耗时含软件处理与等待，并非纯硬件运算时间",{90,542,1100,32},label);
#endif
            add(90,590,320,56,"刷新频率读数",856);
            aligned(r,f.hint,"频率仅在打开本页或点刷新时读取，不会调整",{440,592,750,52},label);
            }break;
        case Page::Safety:{title="安全";
            add(848,176,376,64,"自动解锁（尚未开放）",750,false,autoUnlock,"",Kind::Toggle);
            add(848,252,376,64,"断开后锁定电脑",751,snapshot.streaming,autoLock,"",Kind::Toggle);
            add(848,328,376,64,"串流时电脑静音",752,snapshot.streaming,remoteMute,"",Kind::Toggle);
            add(848,404,376,64,"结束后恢复电脑声音",753,true,restoreSound,"",Kind::Toggle);
            const std::string current=snapshot.privacyPending?"等待确认":!snapshot.privacyKnown?"未确认":
                snapshot.privacyMode==uu::PrivacyMode::ScreenOff?"显示屏关闭":
                snapshot.privacyMode==uu::PrivacyMode::Normal?"隐私保护":"关闭";
            row(4,"屏幕保护",757,true,false,current);
            break;}
        case Page::ScreenProtection:{title="屏幕保护";
            const int mode=snapshot.privacyKnown?int(snapshot.privacyMode):0;
            const bool ready=snapshot.streaming && snapshot.textChannelReady && !snapshot.privacyPending;
            const std::string status=snapshot.privacyPending?"（等待电脑）":snapshot.privacyKnown?"":"（未确认）";
            add(848,176,376,64,"隐私保护"+status,755,ready,mode==2,"",Kind::Toggle);
            aligned(r,f.hint,"遮蔽电脑画面，远程操作继续",{868,248,336,44},label);
            add(848,320,376,64,"关闭显示屏"+status,756,ready,mode==3,"",Kind::Toggle);
            aligned(r,f.hint,"使用电脑端增强隐私功能",{868,392,336,44},label);
            std::string stateText=snapshot.privacyNotice;
            if(stateText.empty())stateText=!snapshot.streaming?"连接电脑后可设置":!snapshot.privacyKnown?
                "电脑当前状态未确认，请选择要设置的模式":"状态由电脑端报告";
            // Status is internal UTF-8 text; wrap within the reserved three-line
            // area rather than truncating an important fallback/error message.
            size_t offset=0;
            for(int line=0;line<3 && offset<stateText.size();++line){
                size_t end=offset;
                while(end<stateText.size()){
                    size_t next=end+1;
                    while(next<stateText.size() && (uint8_t(stateText[next])&0xc0)==0x80)++next;
                    int width=0,height=0;
                    TTF_SizeUTF8(f.hint,stateText.substr(offset,next-offset).c_str(),&width,&height);
                    if(width>376)break;
                    end=next;
                }
                aligned(r,f.hint,stateText.substr(offset,end-offset),{848,448+line*26,376,26},label);
                offset=end;
            }
            break;}
        case Page::Windows:title="Windows 快捷操作";
            row(0,"锁定桌面",74);row(1,"重启电脑",75);row(2,"关机",76);
            row(3,"任务管理器",72);row(4,"显示桌面",71);row(5,"切换窗口",73);break;
        case Page::WindowsConfirm:title=pendingShortcut;
            aligned(r,f.small,pendingShortcut=="重启电脑"?"确认重启当前连接的电脑？":pendingShortcut=="关机"?"确认关闭当前连接的电脑？":"确认锁定当前连接的电脑？",{848,180,376,72},label);row(2,"取消",80);row(3,"确认操作",760);break;
        case Page::AppLaunch:title=pendingShortcut;
            aligned(r,f.small,"示例应用入口",{848,180,376,64},ink);
            aligned(r,f.small,"连接电脑后可读取真实应用列表",{848,258,376,96},label);row(3,"返回",80);break;
        case Page::Account:
            title="账号";
            rounded(r,{1000,166,72,72},blue,36);image(r,"account",{1020,186,32,32});
            aligned(r,f.normal,snapshot.nickname.empty()?"已登录账号":snapshot.nickname,{848,254,376,48},ink,true);
            aligned(r,f.small,"与电脑端使用同一账号",{848,303,376,40},label,true);
            add(848,374,376,64,"重新登录",52,true,false,"",Kind::Menu);
            add(848,450,376,64,"关于",57,true,false,"",Kind::Menu);
            add(848,526,376,64,"退出账号",58,true,false,"",Kind::Menu);break;
        case Page::Login:
            centered(r,f.normal,"手机扫码登录 Uviewer-crafting switch ver.",116);
            centered(r,f.small,"登录与电脑端相同的 UU远程账号",162,label);
            rounded(r,{506,227,268,268},panel,12);
            rounded(r,{520,241,240,240},{238,240,243,255},6);
            image(r,"device",{616,300,48,48});
            aligned(r,f.small,"二维码占位",{535,373,210,42},{70,76,85,255},true);
            centered(r,f.small,"二维码由实际登录流程生成",507,label);
            centered(r,f.small,"请使用手机 App 扫码并确认",548,label);break;
        case Page::Logout:
            centered(r,f.large,"是否确定退出登录？",260);
            centered(r,f.small,"退出后需要重新扫码登录",332,label);
            add(330,438,290,72,"退出",770);add(660,438,290,72,"取消",80);break;
        case Page::About:title="关于";
            aboutInformation(r,f);
            add(980,574,180,48,"重新登录",52);break;
        case Page::Keyboard:title="键盘输入";
            aligned(r,f.small,"先在电脑选中输入框，再编辑文字",{90,132,1100,42},label);
            add(90,190,1100,92,keyboardText.empty()?"点这里输入文字":keyboardText,2304,!sendingText);
            add(90,304,220,58,"编辑文字",2304,!sendingText);
            add(330,304,180,58,"清空草稿",2302,!sendingText && !keyboardText.empty());
            add(530,304,364,58,"电脑屏幕键盘",2316,canOpenComputerKeyboard(snapshot));
            add(914,304,276,58,sendingText?"发送中…":"发送到电脑",2303,!sendingText && !keyboardText.empty());
            aligned(r,f.small,"常用按键",{90,402,400,40},ink);
            {const char *keys[]={"回车","Tab","Esc","退格","全选","粘贴"};
             for(int i=0;i<6;++i)add(90+i*186,458,170,58,keys[i],2310+i,snapshot.streaming && !sendingText);}
            aligned(r,f.hint,"文字会同步到电脑剪贴板，确认后自动粘贴；失败时保留草稿",{90,552,1100,36},label);
            aligned(r,f.small,sendingText?"正在等待电脑确认…":snapshot.textNotice,{90,593,1100,36},label);break;
        case Page::Disconnect:title="退出远控？";aligned(r,f.small,"退出后返回电脑首页",{848,180,376,72},label);row(2,"继续远控",80);row(3,"返回首页",81);break;
        }
        if(!title.empty()) {

            aligned(r,f.normal,title,{drawer?904:124,40,drawer?320:1000,64},ink);
            if(drawer)rect(r,848,136,376,1,{73,78,85,255});
        }
        if(page==Page::Toolbar)add(toolbarBack.x,toolbarBack.y,toolbarBack.w,toolbarBack.h,"返回",99);
        else if(page!=Page::Home)add(drawer?840:59,48,48,48,"",99,true,false,"",Kind::Icon);
        // Toolbar shortcuts occupy this band; only titled drawers have room for the hint.
        if(snapshot.streaming && drawer && page!=Page::Toolbar)
            aligned(r,f.hint,"本地菜单 · 游戏操作已暂停",{848,110,376,22},label);
        if(snapshot.streaming && !drawer && page!=Page::Home)
            aligned(r,f.hint,"本地菜单 · 摇杆移动 · 右侧键确认 / 下侧键返回 · 远程按键暂停",{85,666,1110,30},label);
        for(auto &button:buttons) {
            const int a=button.action;
            const bool pendingSetting=snapshot.qualityPending && (a==40||a==41||a==46||(a>=510&&a<510+uu::qualityPresetCount)||(page==Page::Bitrate&&a!=99)||(page==Page::Resolution&&a!=99)||(page==Page::Codec&&a!=99)||(page==Page::Playout&&a!=99));
            const bool unsupported=a==750;
            const bool needsStream=(a>=71&&a<=76)||a==2303||(a>=751&&a<=753);
            if(pendingSetting || unsupported || (needsStream&&!snapshot.streaming) ||
               (a>=751 && a<=753 && !snapshot.controlChannelReady))button.enabled=false;
            if(unsupported && button.kind==Kind::Menu)button.value="暂未支持";
        }
        deviceOffset=std::clamp(deviceOffset,0,std::max(0,int(snapshot.devices.size())-5));
        if(frame.focus<0 || frame.focus>=int(buttons.size()))frame.focus=0;
        for(size_t i=0;i<buttons.size();++i) {
            const auto &b=buttons[i];const bool focused=int(i)==frame.focus;
            const auto fill=!b.enabled?SDL_Color{36,36,41,255}:(touchDown && touchTarget==int(i))?SDL_Color{96,151,255,255}:focused?blue:b.chosen?SDL_Color{71,72,79,255}:panel;
            rounded(r,b.box,fill,10);const char *asset=buttonIcon(b.action,b.title);
            const auto tint=b.enabled?(focused?ink:label):SDL_Color{118,121,128,255};
            if(b.kind==Kind::Tile) {
                for(int n=0;n<12;++n)rect(r,b.box.x+5,b.box.y+5+n*24,b.box.w-10,24,{Uint8(33-n),Uint8(57-n),Uint8(89-n),255});
                image(r,"device",{b.box.x+277,b.box.y+100,96,96});
                aligned(r,f.normal,"进入桌面",{b.box.x+28,b.box.y+b.box.h-72,b.box.w-100,40},ink);
                aligned(r,f.small,"远程访问你的电脑",{b.box.x+28,b.box.y+b.box.h-32,b.box.w-100,30},label);
                image(r,"arrow",{b.box.x+b.box.w-54,b.box.y+b.box.h-55,28,28});
            }else if(b.kind==Kind::Shortcut) {
                if(asset)image(r,asset,{b.box.x+(b.box.w-30)/2,b.box.y+13,30,30});
                if(b.action==2355){
                    const int x=b.box.x+b.box.w/2,y=b.box.y+13;
                    const SDL_Color micColor=snapshot.microphoneActive?accent:tint;
                    rounded(r,{x-11,y+8,22,16},micColor,8);
                    rounded(r,{x-8,y+6,16,15},fill,6);
                    rounded(r,{x-5,y,10,18},micColor,5);
                    rect(r,x-1,y+23,2,6,micColor);
                    rounded(r,{x-6,y+28,12,2},micColor,1);
                    if(b.chosen)
                        rounded(r,{b.box.x+b.box.w-16,b.box.y+9,7,7},
                            snapshot.microphoneActive?accent:SDL_Color{255,191,109,255},3);
                }
                aligned(r,f.small,b.title,{b.box.x+8,b.box.y+51,b.box.w-16,30},tint,true);
            }else if(b.kind==Kind::Toggle) {
                const int sx=b.box.x+b.box.w-68,sy=b.box.y+(b.box.h-28)/2;
                rounded(r,{sx,sy,48,28},b.chosen?SDL_Color{41,185,184,255}:SDL_Color{99,104,113,255},14);
                rounded(r,{sx+(b.chosen?23:3),sy+3,22,22},ink,11);
                const auto split=b.title.find('\n');
                if(split==std::string::npos)aligned(r,f.small,b.title,{b.box.x+20,b.box.y,b.box.w-100,b.box.h},tint);
                else {aligned(r,f.small,b.title.substr(0,split),{b.box.x+20,b.box.y+b.box.h/2-27,b.box.w-100,27},tint);
                    aligned(r,f.small,b.title.substr(split+1),{b.box.x+20,b.box.y+b.box.h/2,b.box.w-100,27},tint);}
            }else if(b.kind==Kind::Icon) {
                if(asset)image(r,asset,{b.box.x+(b.box.w-24)/2,b.box.y+(b.box.h-24)/2,24,24});
            }else if(b.kind==Kind::Button || b.kind==Kind::Tab) {
                int tw=0,th=0;const auto display=fit(f.small,b.title,b.box.w-(asset?62:32));TTF_SizeUTF8(f.small,display.c_str(),&tw,&th);
                const int total=tw+(asset?36:0),x=b.box.x+(b.box.w-total)/2;
                if(asset)image(r,asset,{x,b.box.y+(b.box.h-24)/2,24,24});
                aligned(r,f.small,display,{x+(asset?36:0),b.box.y,tw,b.box.h},tint);
            }else {
                const bool arrow=opensPage(b.action);const int left=asset?64:20;
                const bool radio=page==Page::Quality?(b.action==40 || b.action==41):
                    page==Page::Bitrate || page==Page::Resolution || page==Page::Codec || page==Page::QualityPreset || page==Page::Playout || page==Page::AudioOutput || (page==Page::InputMode && (b.action==600 || b.action==601)) || page==Page::ControllerLegend || (page==Page::XboxLayout && (b.action==602 || b.action==603)) || (page==Page::Touch && b.action!=612) || (page==Page::Mouse && b.action>=620 && b.action<=623) || page==Page::Vibration || (page==Page::Audio && b.action>=665);
                int right=(arrow||radio)?48:20,vw=0,vh=0;TTF_SizeUTF8(f.small,b.value.c_str(),&vw,&vh);vw=std::min(vw,140);
                if(asset)image(r,asset,{b.box.x+20,b.box.y+(b.box.h-26)/2,26,26});
                if(vw)aligned(r,f.small,b.value,{b.box.x+b.box.w-right-vw,b.box.y,vw,b.box.h},tint);
                aligned(r,f.small,b.title,{b.box.x+left,b.box.y,b.box.w-left-right-(vw?vw+16:0),b.box.h},tint);
                if(arrow)image(r,"arrow",{b.box.x+b.box.w-36,b.box.y+(b.box.h-22)/2,22,22});
                if(radio)image(r,b.chosen?"radio":"radio_empty",{b.box.x+b.box.w-38,b.box.y+(b.box.h-26)/2,26,26});
            }
        }

        if(!saveError.empty())aligned(r,f.small,saveError,{65,638,710,32},SDL_Color{255,170,140,255});
        else if(!snapshot.qualitySaveError.empty())aligned(r,f.small,snapshot.qualitySaveError,{65,638,710,32},SDL_Color{255,170,140,255});
        else if(snapshot.qualitySavePending)aligned(r,f.small,"正在保存画质设置…",{65,638,710,32},label);
        else if((page==Page::Quality || page==Page::Bitrate) && !snapshot.routeBitrateNotice.empty())aligned(r,f.small,snapshot.routeBitrateNotice,{65,638,710,32},label);
        else if(page==Page::Safety && notice.empty() && !snapshot.safetyNotice.empty())aligned(r,f.small,snapshot.safetyNotice,{65,638,710,32},label);
        else if(!snapshot.videoScaleNotice.empty())aligned(r,f.small,snapshot.videoScaleNotice,{65,638,710,32},label);
        else if(notice.empty())aligned(r,f.small,snapshot.qualityNotice.empty()?snapshot.detail:snapshot.qualityNotice,{65,638,710,32},label);
        else aligned(r,f.small,notice,{65,638,710,32},SDL_Color{149,191,255,255});


    }
};
} // namespace tvui
