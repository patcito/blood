/* Android JNI host bridge for `pkg/ui/mobile/platform`. */
#pragma once

#include <jni.h>
#include "../platform_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

int32_t blood_mobile_platform_android_init(JavaVM *vm, jobject activity_global_ref);
void blood_mobile_platform_android_shutdown(void);

#ifdef __cplusplus
}
#endif
