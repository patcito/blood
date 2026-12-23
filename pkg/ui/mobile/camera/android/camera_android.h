/* Android JNI host bridge for `pkg/ui/mobile/camera`.
 *
 * Register the host `JavaVM *` and `android.app.Activity` global reference via
 * `blood_mobile_camera_android_init` during `JNI_OnLoad` or `ANativeActivity_onCreate`.
 */
#pragma once

#include <jni.h>
#include "../camera_abi.h"

#ifdef __cplusplus
extern "C" {
#endif

int32_t blood_mobile_camera_android_init(JavaVM *vm, jobject activity_global_ref);
void blood_mobile_camera_android_shutdown(void);

#ifdef __cplusplus
}
#endif
