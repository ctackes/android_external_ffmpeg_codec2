// SPDX-License-Identifier: Apache-2.0
#define LOG_TAG "FFmpegAudioHidl"

#include "C2FFMPEGComponentStore.h"
#include <android-base/logging.h>
#include <binder/ProcessState.h>
#include <codec2/hidl/1.0/ComponentStore.h>
#include <hidl/HidlTransportSupport.h>
#include <minijail.h>
#include <utils/Errors.h>

#include <csignal>
#include <cstdlib>
#include <memory>

int main() {
    using Store = android::hardware::media::c2::V1_0::utils::ComponentStore;
    std::signal(SIGPIPE, SIG_IGN);
    android::SetUpMinijail(
            "/vendor/etc/seccomp_policy/android.hardware.media.c2-default-seccomp_policy",
            "/vendor/etc/seccomp_policy/ffmpeg-audio-hidl.policy");
    android::ProcessState::initWithDriver("/dev/vndbinder");
    android::ProcessState::self()->startThreadPool();
    android::hardware::configureRpcThreadpool(8, true);

    auto store = std::make_shared<android::C2FFMPEGComponentStore>();
    auto service = android::sp<Store>::make(store);
    auto status = service->registerAsService("default1");
    if (status != android::OK) {
        LOG(ERROR) << "Failed to register FFmpeg audio default1: " << status;
        return EXIT_FAILURE;
    }
    LOG(INFO) << "Registered FFmpeg audio default1";
    android::hardware::joinRpcThreadpool();
    return EXIT_FAILURE;
}
