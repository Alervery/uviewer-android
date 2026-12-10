# Android shares uu_protocol and libdatachannel with the desktop/Switch clients.
set(UU_ANDROID_DEPS "${CMAKE_SOURCE_DIR}/.android-deps" CACHE PATH "Android dependency source directory")
set(CURL_USE_MBEDTLS ON CACHE BOOL "" FORCE)
set(CURL_USE_OPENSSL OFF CACHE BOOL "" FORCE)
set(CURL_USE_LIBPSL OFF CACHE BOOL "" FORCE)
set(CURL_USE_PKGCONFIG OFF CACHE BOOL "" FORCE)
set(CURL_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
set(BUILD_CURL_EXE OFF CACHE BOOL "" FORCE)
set(BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
set(BUILD_LIBCURL_DOCS OFF CACHE BOOL "" FORCE)
set(BUILD_MISC_DOCS OFF CACHE BOOL "" FORCE)
set(BUILD_TESTING OFF CACHE BOOL "" FORCE)
set(HTTP_ONLY ON CACHE BOOL "" FORCE)
set(CURL_CA_BUNDLE "none" CACHE STRING "" FORCE)
set(CURL_CA_PATH "/system/etc/security/cacerts" CACHE STRING "" FORCE)
set(MBEDTLS_INCLUDE_DIR "${CMAKE_SOURCE_DIR}/external/mbedtls/include" CACHE PATH "" FORCE)
set(MBEDTLS_LIBRARY mbedtls CACHE STRING "" FORCE)
set(MBEDX509_LIBRARY mbedx509 CACHE STRING "" FORCE)
set(MBEDCRYPTO_LIBRARY mbedcrypto CACHE STRING "" FORCE)
add_subdirectory("${UU_ANDROID_DEPS}/curl" "${CMAKE_BINARY_DIR}/android-curl" EXCLUDE_FROM_ALL)

add_library(uviewer SHARED
    android/native/jni_core.cpp android/native/android_media.cpp
    source/client.cpp source/transport.cpp source/turn_stream.cpp
    source/stream_stats.cpp source/video_assembler.cpp source/strict_video_receiver.cpp
    source/config_store.cpp source/headset_capture.cpp source/speaker_output.cpp
    source/runtime_profile.cpp source/vibration.cpp source/live_telemetry.cpp)
target_include_directories(uviewer PRIVATE "${CMAKE_SOURCE_DIR}/android/native")
target_compile_definitions(uviewer PRIVATE UU_VERSION="${UU_EFFECTIVE_BUILD_LABEL}" UU_REMB_FEEDBACK=1)
target_link_libraries(datachannel-static PUBLIC uu_runtime)
target_link_libraries(uviewer PRIVATE
    uu_protocol uu_runtime datachannel-static qrcodegen uu_feedback_negotiation
    libcurl_static android mediandk aaudio log)
