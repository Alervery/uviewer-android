#include "android_media.hpp"
#include "android_identity.hpp"
#include "client.hpp"
#include "config_store.hpp"
#include "qrcodegen.hpp"
#include <android/native_window_jni.h>
#include <curl/curl.h>
#include <jni.h>
#include <unistd.h>
#include <array>
#include <codecvt>
#include <fstream>
#include <iterator>
#include <locale>
#include <memory>
#include <mutex>

namespace {
using uu::Json;
std::mutex coreMutex;
std::shared_ptr<uu::Media> media;
std::unique_ptr<uu::Client> client;
std::string setupDetail = "请导入本地客户端配置";
std::string utf8(JNIEnv *env, jstring value) {
    if (!value) return {};
    const auto n = env->GetStringLength(value);
    std::u16string s(n, 0);
    if (n) env->GetStringRegion(value, 0, n, reinterpret_cast<jchar*>(&s[0]));
    return std::wstring_convert<std::codecvt_utf8_utf16<char16_t>,char16_t>{}.to_bytes(s);
}
void updateDisplayMetrics(JNIEnv *env) {
    jclass resources=env->FindClass("android/content/res/Resources");
    if (!resources) return;
    const auto system=env->GetStaticMethodID(resources,"getSystem","()Landroid/content/res/Resources;");
    const auto getMetrics=env->GetMethodID(resources,"getDisplayMetrics","()Landroid/util/DisplayMetrics;");
    if (!system || !getMetrics) return;
    jobject instance=env->CallStaticObjectMethod(resources,system);
    if (!instance || env->ExceptionCheck()) return;
    jobject metrics=env->CallObjectMethod(instance,getMetrics);
    if (!metrics || env->ExceptionCheck()) return;
    jclass type=env->GetObjectClass(metrics);
    const auto width=env->GetFieldID(type,"widthPixels","I");
    const auto height=env->GetFieldID(type,"heightPixels","I");
    const auto dpi=env->GetFieldID(type,"densityDpi","I");
    if (width && height && dpi)
        uu::androidDisplayMetrics(env->GetIntField(metrics,width),env->GetIntField(metrics,height),env->GetIntField(metrics,dpi));
}
std::string readKey() {
    std::array<char,25> bytes{};
    std::ifstream in("signing.key", std::ios::binary);
    in.read(bytes.data(), bytes.size());
    return in.gcount()==24 ? std::string(bytes.data(), 24) : std::string{};
}
std::string deviceId() {
    std::string id;
    std::ifstream("client-id") >> id;
    if (id.size()==36) return id;
    id=uu::uuid();
    std::ofstream out("client-id", std::ios::trunc);
    out << id;
    out.close();
    if (!out) throw std::runtime_error("client-id");
    return id;
}
Json publicSnapshot() {
    uu::Snapshot s;
    if (client) s=client->snapshot();
    else {s.stage="setup"; s.detail=setupDetail;}
    if (s.streaming && media) {
        const auto decoded=media->stats();
        if (decoded.width>0 && decoded.height>0) {
            s.width=decoded.width;
            s.height=decoded.height;
        }
    }
    Json devices=Json::array();
    for (const auto &d : s.devices) {
        if (!d.is_object()) continue;
        auto id = d.find("device_id");
        if (id==d.end() || !id->is_string() || id->get_ref<const std::string&>().empty()) continue;
        auto alias = d.find("alias");
        const std::string label = alias!=d.end() && alias->is_string() && !alias->get_ref<const std::string&>().empty() ? alias->get<std::string>() : "电脑";
        devices.push_back({{"index",devices.size()},{"id",*id},{"label",label},{"online", d.value("status",std::string{})!="offline"}});
    }
    return {{"stage",s.stage},{"detail",s.detail},{"qrUrl",s.qrUrl},{"authenticated",s.authenticated},
            {"streaming",s.streaming},{"width",s.width},{"height",s.height},{"devices",devices},
            {"controlChannelReady",s.controlChannelReady},{"activeDeviceId",s.activeDeviceId},
            {"takeoverDeviceId",s.takeoverDeviceId},{"takeoverRevision",s.takeoverRevision}};
}
}

extern "C" JNIEXPORT jboolean JNICALL Java_org_uviewer_android_NativeCore_start(JNIEnv *env,jclass,jstring directory) {
    std::lock_guard<std::mutex> lock(coreMutex);
    if (client) return true;
    try {
        const auto home=utf8(env,directory);
        if (home.empty() || home.front()!='/' || ::chdir(home.c_str())!=0) {
            setupDetail="应用私有目录不可用"; return false;
        }
        updateDisplayMetrics(env);
        if (env->ExceptionCheck()) return false;
        auto key=readKey();
        if (key.empty()) {setupDetail="请导入可用于此客户端的本地签名配置（24 字节）。";return false;}
        static const CURLcode curlStatus=curl_global_init(CURL_GLOBAL_DEFAULT);
        if (curlStatus!=CURLE_OK) {setupDetail="网络组件初始化失败";return false;}
        uu::ConfigStore::instance().reload();
        auto m=std::make_shared<uu::Media>();
        auto c=std::make_unique<uu::Client>(std::move(key), deviceId(), m);
        c->command("startup");
        media=std::move(m);
        client=std::move(c);
        return true;
    } catch (const std::exception &) {
        setupDetail="远程客户端初始化失败，请重新打开应用"; return false;
    }
}
extern "C" JNIEXPORT void JNICALL Java_org_uviewer_android_NativeCore_stop(JNIEnv *,jclass) {
    std::lock_guard<std::mutex> lock(coreMutex);
    client.reset(); media.reset();
}
extern "C" JNIEXPORT jstring JNICALL Java_org_uviewer_android_NativeCore_snapshot(JNIEnv *env,jclass) {
    std::lock_guard<std::mutex> lock(coreMutex);
    try {
        const auto json=publicSnapshot().dump(-1,' ',true,Json::error_handler_t::replace);
        return env->NewStringUTF(json.c_str()); // ASCII JSON with Unicode escapes
    } catch (const std::exception &) {
        return env->NewStringUTF("{\"stage\":\"error\",\"detail\":\"Snapshot unavailable\",\"devices\":[]}");
    }
}
extern "C" JNIEXPORT void JNICALL Java_org_uviewer_android_NativeCore_command(JNIEnv *env,jclass,jstring name,jstring body) {
    std::lock_guard<std::mutex> lock(coreMutex);
    if (!client || !name) return;
    try {
        const auto command=utf8(env,name);
        const auto s=utf8(env,body);
        const Json args=s.empty()?Json::object():Json::parse(s);
        client->command(command,args);
    } catch (const std::exception &) {
        jclass type=env->FindClass("java/lang/IllegalArgumentException");
        if(type) env->ThrowNew(type,"Invalid Uviewer command arguments");
    }
}
extern "C" JNIEXPORT jbooleanArray JNICALL Java_org_uviewer_android_NativeCore_qr(JNIEnv *env,jclass,jstring value) {
    try {
        const auto text=utf8(env,value);
        if (text.empty() || text.size()>3000) return nullptr;
        const auto qr=qrcodegen::QrCode::encodeText(text.c_str(), qrcodegen::QrCode::Ecc::MEDIUM);
        const int n=qr.getSize();
        std::vector<jboolean> bits(n*n);
        for(int y=0;y<n;y++) for(int x=0;x<n;x++) bits[y*n+x]=qr.getModule(x,y);
        auto out=env->NewBooleanArray(n*n);
        if(out) env->SetBooleanArrayRegion(out,0,n*n,bits.data());
        return out;
    } catch (const std::exception &) { return nullptr; }
}
extern "C" JNIEXPORT void JNICALL Java_org_uviewer_android_NativeCore_surface(JNIEnv *env,jclass,jobject surface) {
    auto *w=surface ? ANativeWindow_fromSurface(env,surface):nullptr;
    uu::androidSetVideoSurface(w);
    if(w) ANativeWindow_release(w);
}
