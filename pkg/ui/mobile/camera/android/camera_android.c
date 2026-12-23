/* Android C23/JNI bridge for `pkg/ui/mobile/camera`.
 *
 * Delegates camera permission checks and one-shot CameraX / ML Kit barcode scanning
 * to the host app's `dev.blood.mobile.BloodCameraBridge` class via JNI.
 * Compiles with `aarch64-linux-android28-clang -std=c23 -Wall -Wextra -Werror`.
 */
#include "camera_android.h"

#include <android/log.h>
#include <pthread.h>
#include <stdbool.h>
#include <string.h>

#define BMC_LOG_TAG "BloodMobileCamera"

static pthread_mutex_t g_cam_mu = PTHREAD_MUTEX_INITIALIZER;
static JavaVM *g_cam_vm = NULL;
static jobject g_cam_activity = NULL;
static jclass g_cam_bridge_cls = NULL;

static JNIEnv *bmc_attach(bool *out_detached) {
    *out_detached = false;
    if (!g_cam_vm) return NULL;
    JNIEnv *env = NULL;
    jint rc = (*g_cam_vm)->GetEnv(g_cam_vm, (void **)&env, JNI_VERSION_1_6);
    if (rc == JNI_OK) return env;
    if (rc == JNI_EDETACHED) {
        if ((*g_cam_vm)->AttachCurrentThread(g_cam_vm, &env, NULL) == JNI_OK) {
            *out_detached = true;
            return env;
        }
    }
    return NULL;
}

static void bmc_detach(bool detached) {
    if (detached && g_cam_vm) {
        (*g_cam_vm)->DetachCurrentThread(g_cam_vm);
    }
}

static bool bmc_clear_exc(JNIEnv *env) {
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        return true;
    }
    return false;
}

int32_t blood_mobile_camera_android_init(JavaVM *vm, jobject activity_global_ref) {
    if (!vm || !activity_global_ref) return BLOOD_MOBILE_CAM_ERR_INVALID_ARG;
    pthread_mutex_lock(&g_cam_mu);
    g_cam_vm = vm;
    g_cam_activity = activity_global_ref;
    bool detached = false;
    JNIEnv *env = bmc_attach(&detached);
    if (env) {
        jclass local = (*env)->FindClass(env, "dev/blood/mobile/BloodCameraBridge");
        if (!bmc_clear_exc(env) && local) {
            if (g_cam_bridge_cls) (*env)->DeleteGlobalRef(env, g_cam_bridge_cls);
            g_cam_bridge_cls = (jclass)(*env)->NewGlobalRef(env, local);
            (*env)->DeleteLocalRef(env, local);
        }
    }
    bmc_detach(detached);
    pthread_mutex_unlock(&g_cam_mu);
    return BLOOD_MOBILE_CAM_OK;
}

void blood_mobile_camera_android_shutdown(void) {
    pthread_mutex_lock(&g_cam_mu);
    bool detached = false;
    JNIEnv *env = bmc_attach(&detached);
    if (env && g_cam_bridge_cls) {
        (*env)->DeleteGlobalRef(env, g_cam_bridge_cls);
        g_cam_bridge_cls = NULL;
    }
    bmc_detach(detached);
    g_cam_activity = NULL;
    g_cam_vm = NULL;
    pthread_mutex_unlock(&g_cam_mu);
}

int32_t blood_mobile_camera_permission_status(uint32_t *out_status) {
    if (!out_status) return BLOOD_MOBILE_CAM_ERR_INVALID_ARG;
    pthread_mutex_lock(&g_cam_mu);
    if (!g_cam_vm || !g_cam_activity || !g_cam_bridge_cls) {
        pthread_mutex_unlock(&g_cam_mu);
        return BLOOD_MOBILE_CAM_ERR_UNSUPPORTED;
    }
    bool detached = false;
    JNIEnv *env = bmc_attach(&detached);
    if (!env) {
        pthread_mutex_unlock(&g_cam_mu);
        return BLOOD_MOBILE_CAM_ERR_FAILED;
    }
    jmethodID mid = (*env)->GetStaticMethodID(env, g_cam_bridge_cls, "permissionStatus", "(Landroid/app/Activity;)I");
    int32_t rc = BLOOD_MOBILE_CAM_ERR_FAILED;
    if (!bmc_clear_exc(env) && mid) {
        jint st = (*env)->CallStaticIntMethod(env, g_cam_bridge_cls, mid, g_cam_activity);
        if (!bmc_clear_exc(env) && st >= 0 && st <= 3) {
            *out_status = (uint32_t)st;
            rc = BLOOD_MOBILE_CAM_OK;
        }
    }
    bmc_detach(detached);
    pthread_mutex_unlock(&g_cam_mu);
    return rc;
}

int32_t blood_mobile_camera_request_permission(uint32_t *out_status) {
    if (!out_status) return BLOOD_MOBILE_CAM_ERR_INVALID_ARG;
    pthread_mutex_lock(&g_cam_mu);
    if (!g_cam_vm || !g_cam_activity || !g_cam_bridge_cls) {
        pthread_mutex_unlock(&g_cam_mu);
        return BLOOD_MOBILE_CAM_ERR_UNSUPPORTED;
    }
    bool detached = false;
    JNIEnv *env = bmc_attach(&detached);
    if (!env) {
        pthread_mutex_unlock(&g_cam_mu);
        return BLOOD_MOBILE_CAM_ERR_FAILED;
    }
    jmethodID mid = (*env)->GetStaticMethodID(env, g_cam_bridge_cls, "requestPermission", "(Landroid/app/Activity;)I");
    int32_t rc = BLOOD_MOBILE_CAM_ERR_FAILED;
    if (!bmc_clear_exc(env) && mid) {
        jint st = (*env)->CallStaticIntMethod(env, g_cam_bridge_cls, mid, g_cam_activity);
        if (!bmc_clear_exc(env) && st >= 0 && st <= 3) {
            *out_status = (uint32_t)st;
            rc = BLOOD_MOBILE_CAM_OK;
        }
    }
    bmc_detach(detached);
    pthread_mutex_unlock(&g_cam_mu);
    return rc;
}

int32_t blood_mobile_camera_scan_barcode(
    uint32_t format_mask,
    uint32_t facing,
    uint32_t torch,
    const uint8_t *prompt,
    uint64_t prompt_len,
    uint32_t *out_format,
    uint8_t *out_buf,
    uint64_t out_cap,
    uint64_t *out_len
) {
    if (!out_format || !out_len || format_mask == 0u) return BLOOD_MOBILE_CAM_ERR_INVALID_ARG;
    *out_format = 0u;
    *out_len = 0u;
    if (prompt && prompt_len > 256u) return BLOOD_MOBILE_CAM_ERR_INVALID_ARG;
    if (prompt && prompt_len > 0u && memchr(prompt, 0, (size_t)prompt_len) != NULL) {
        return BLOOD_MOBILE_CAM_ERR_INVALID_ARG;
    }

    pthread_mutex_lock(&g_cam_mu);
    if (!g_cam_vm || !g_cam_activity || !g_cam_bridge_cls) {
        pthread_mutex_unlock(&g_cam_mu);
        return BLOOD_MOBILE_CAM_ERR_UNSUPPORTED;
    }
    bool detached = false;
    JNIEnv *env = bmc_attach(&detached);
    if (!env) {
        pthread_mutex_unlock(&g_cam_mu);
        return BLOOD_MOBILE_CAM_ERR_FAILED;
    }

    jmethodID mid = (*env)->GetStaticMethodID(
        env, g_cam_bridge_cls, "scanBarcode", "(Landroid/app/Activity;IIZ[B[I)[B"
    );
    int32_t rc = BLOOD_MOBILE_CAM_ERR_FAILED;
    if (!bmc_clear_exc(env) && mid) {
        jbyteArray jprompt = NULL;
        if (prompt && prompt_len > 0u) {
            jprompt = (*env)->NewByteArray(env, (jsize)prompt_len);
            if (jprompt) {
                (*env)->SetByteArrayRegion(env, jprompt, 0, (jsize)prompt_len, (const jbyte *)prompt);
            }
        }
        jintArray meta = (*env)->NewIntArray(env, 2); /* [status, matched_format] */
        if (meta) {
            jbyteArray payload = (jbyteArray)(*env)->CallStaticObjectMethod(
                env, g_cam_bridge_cls, mid, g_cam_activity,
                (jint)format_mask, (jint)facing, (jboolean)(torch != 0u), jprompt, meta
            );
            if (!bmc_clear_exc(env)) {
                jint m[2] = { BLOOD_MOBILE_CAM_ERR_FAILED, 0 };
                (*env)->GetIntArrayRegion(env, meta, 0, 2, m);
                rc = (int32_t)m[0];
                if (rc == BLOOD_MOBILE_CAM_OK && payload) {
                    jsize n = (*env)->GetArrayLength(env, payload);
                    if (n < 0 || (uint64_t)n > BLOOD_MOBILE_CAM_MAX_PAYLOAD_BYTES) {
                        rc = BLOOD_MOBILE_CAM_ERR_FAILED;
                    } else {
                        *out_format = (uint32_t)m[1];
                        *out_len = (uint64_t)n;
                        if (!out_buf || out_cap < (uint64_t)n) {
                            rc = BLOOD_MOBILE_CAM_ERR_BUF_TOO_SMALL;
                        } else if (n > 0) {
                            (*env)->GetByteArrayRegion(env, payload, 0, n, (jbyte *)out_buf);
                        }
                    }
                }
            }
            if (payload) (*env)->DeleteLocalRef(env, payload);
            (*env)->DeleteLocalRef(env, meta);
        }
        if (jprompt) (*env)->DeleteLocalRef(env, jprompt);
    } else {
        __android_log_print(ANDROID_LOG_WARN, BMC_LOG_TAG, "BloodCameraBridge.scanBarcode not found");
    }

    bmc_detach(detached);
    pthread_mutex_unlock(&g_cam_mu);
    return rc;
}
