#include "android_identity.hpp"
#include "android_app_build.hpp"
#include <sys/system_properties.h>
#include <algorithm>
#include <cctype>
#include <mutex>

namespace uu {
namespace {
std::mutex metricsMutex;
int widthPx=0,heightPx=0,densityDpi=0;

std::string property(const char *name) {
    const auto *info=__system_property_find(name);
    std::string value;
    if(info) __system_property_read_callback(info, [](void *dst,const char*,const char *s,uint32_t) {
        static_cast<std::string*>(dst)->assign(s);
    }, &value);
    return value;
}
}

std::string androidLocale() {
    auto locale=property("persist.sys.locale");
    if(locale.empty()) locale=property("ro.product.locale");
    std::replace(locale.begin(), locale.end(), '_', '-');
    if(locale.size()>48 || !std::all_of(locale.begin(),locale.end(),[](unsigned char c){
        return (c>='A' && c<='Z') || (c>='a' && c<='z') || (c>='0' && c<='9') || c=='-';
    })) return {};
    return locale;
}
std::string androidRegion(const std::string &locale) {
    auto start=locale.find('-');
    while(start!=std::string::npos) {
        const auto next=locale.find('-',start+1);
        auto part=locale.substr(start+1,next==std::string::npos ? next : next-start-1);
        if(part.size()==2 && std::all_of(part.begin(),part.end(),[](unsigned char c){return std::isalpha(c)!=0;})) {
            for(auto &c:part) c=static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
            return part;
        }
        if(part.size()==1) break; // BCP 47 extension or private-use sequence
        start=next;
    }
    return {};
}
void androidDisplayMetrics(int w,int h,int dpi) {
    std::lock_guard<std::mutex> lock(metricsMutex);
    widthPx=w; heightPx=h; densityDpi=dpi;
}
Json androidDeviceMetadata(const std::string &installationId) {
    Json info={{"name","Uviewer Android"},{"client_id",installationId},{"system_id",installationId},
        {"install_id",installationId},{"system_version",property("ro.build.version.release")},
        {"build_fingerprint",property("ro.build.fingerprint")},{"brand",property("ro.product.brand")},
        {"manufacturer",property("ro.product.manufacturer")},{"model",property("ro.product.model")},
        {"product",property("ro.product.name")},{"rom",property("ro.build.display.id")},
        {"abi",androidbuild::abi},{"gaid",""}};
    std::lock_guard<std::mutex> lock(metricsMutex);
    if(widthPx>0 && heightPx>0)
        info["resolution"]=std::to_string(widthPx)+"x"+std::to_string(heightPx);
    if(densityDpi>0) info["dpi"]=densityDpi;
    return info;
}
}
