// Copyright (C) 2022 Michael Goffioul
// Copyright (C) 2025 KonstaKANG
// SPDX-License-Identifier: Apache-2.0

#define LOG_TAG "android.hardware.media.c2@1.2-service-ffmpeg"

#include "C2FFMPEGComponentStore.h"

#include <android-base/logging.h>
#include <binder/ProcessState.h>
#include <codec2/hidl/1.2/ComponentStore.h>
#include <hidl/HidlTransportSupport.h>
#include <minijail.h>

int main() {
    signal(SIGPIPE, SIG_IGN);
    android::SetUpMinijail(
            "/vendor/etc/seccomp_policy/android.hardware.media.c2-default-seccomp_policy",
            "/vendor/etc/seccomp_policy/android.hardware.media.c2-ffmpeg.policy");

    android::ProcessState::initWithDriver("/dev/vndbinder");
    android::ProcessState::self()->startThreadPool();
    android::hardware::configureRpcThreadpool(8, true /* callerWillJoin */);

    using Store = android::hardware::media::c2::V1_2::utils::ComponentStore;
    auto store = android::sp<Store>::make(std::make_shared<android::C2FFMPEGComponentStore>());
    // Return to init on failure. Joining without registering would strand clients.
    if (store->status() != C2_OK || store->registerAsService("default1") != android::OK) {
        LOG(ERROR) << "Cannot start FFmpeg Codec2 store default1";
        return EXIT_FAILURE;
    }
    android::hardware::joinRpcThreadpool();
    return EXIT_FAILURE;
}
