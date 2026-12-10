#pragma once
#include "protocol.hpp"
namespace uu {
std::string androidLocale();
std::string androidRegion(const std::string &locale);
void androidDisplayMetrics(int width,int height,int dpi);
Json androidDeviceMetadata(const std::string &installationId);
}
