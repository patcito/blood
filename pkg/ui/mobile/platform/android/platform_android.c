/* Android C23/JNI bridge for `pkg/ui/mobile/platform`.
 *
 * Delegates CredentialManager passkeys (+ PRF), FCM remote push, App Links,
 * Chrome Custom Tabs / WebView, ContactsContract picker, and Build device info
 * to `dev.blood.mobile.BloodPlatformBridge` via JNI.
 * Compiles with `aarch64-linux-android28-clang -std=c23 -Wall -Wextra -Werror`.
 */
#include "platform_android.h"

#include <pthread.h>
#include <stdbool.h>
#include <string.h>

static pthread_mutex_t g_plat_mu = PTHREAD_MUTEX_INITIALIZER;
static JavaVM *g_plat_vm = NULL;
static jobject g_plat_activity = NULL;
static jclass g_plat_bridge_cls = NULL;

static JNIEnv *bmp_attach(bool *out_detached) {
    *out_detached = false;
    if (!g_plat_vm) return NULL;
    JNIEnv *env = NULL;
    jint rc = (*g_plat_vm)->GetEnv(g_plat_vm, (void **)&env, JNI_VERSION_1_6);
    if (rc == JNI_OK) return env;
    if (rc == JNI_EDETACHED && (*g_plat_vm)->AttachCurrentThread(g_plat_vm, &env, NULL) == JNI_OK) {
        *out_detached = true;
        return env;
    }
    return NULL;
}

static void bmp_detach(bool detached) {
    if (detached && g_plat_vm) (*g_plat_vm)->DetachCurrentThread(g_plat_vm);
}

static bool bmp_clear_exc(JNIEnv *env) {
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        return true;
    }
    return false;
}

static jbyteArray bmp_new_bytes(JNIEnv *env, const uint8_t *buf, uint64_t len) {
    if (!buf || len == 0u) return NULL;
    jbyteArray arr = (*env)->NewByteArray(env, (jsize)len);
    if (arr) (*env)->SetByteArrayRegion(env, arr, 0, (jsize)len, (const jbyte *)buf);
    return arr;
}

static int32_t bmp_copy_jbytes(JNIEnv *env, jbyteArray arr, uint8_t *out, uint64_t cap, uint64_t *out_len) {
    jsize n = (*env)->GetArrayLength(env, arr);
    if (n < 0 || (uint64_t)n > BLOOD_MOBILE_PLAT_MAX_BUF_BYTES) return BLOOD_MOBILE_PLAT_ERR_FAILED;
    *out_len = (uint64_t)n;
    if (!out || cap < (uint64_t)n) return BLOOD_MOBILE_PLAT_ERR_BUF_TOO_SMALL;
    if (n > 0) (*env)->GetByteArrayRegion(env, arr, 0, n, (jbyte *)out);
    return BLOOD_MOBILE_PLAT_OK;
}

int32_t blood_mobile_platform_android_init(JavaVM *vm, jobject activity_global_ref) {
    if (!vm || !activity_global_ref) return BLOOD_MOBILE_PLAT_ERR_INVALID_ARG;
    pthread_mutex_lock(&g_plat_mu);
    g_plat_vm = vm;
    g_plat_activity = activity_global_ref;
    bool detached = false;
    JNIEnv *env = bmp_attach(&detached);
    if (env) {
        jclass local = (*env)->FindClass(env, "dev/blood/mobile/BloodPlatformBridge");
        if (!bmp_clear_exc(env) && local) {
            if (g_plat_bridge_cls) (*env)->DeleteGlobalRef(env, g_plat_bridge_cls);
            g_plat_bridge_cls = (jclass)(*env)->NewGlobalRef(env, local);
            (*env)->DeleteLocalRef(env, local);
        }
    }
    bmp_detach(detached);
    pthread_mutex_unlock(&g_plat_mu);
    return BLOOD_MOBILE_PLAT_OK;
}

void blood_mobile_platform_android_shutdown(void) {
    pthread_mutex_lock(&g_plat_mu);
    bool detached = false;
    JNIEnv *env = bmp_attach(&detached);
    if (env && g_plat_bridge_cls) {
        (*env)->DeleteGlobalRef(env, g_plat_bridge_cls);
        g_plat_bridge_cls = NULL;
    }
    bmp_detach(detached);
    g_plat_activity = NULL;
    g_plat_vm = NULL;
    pthread_mutex_unlock(&g_plat_mu);
}

int32_t blood_mobile_passkey_create(
    const uint8_t *rp_id, uint64_t rp_id_len,
    const uint8_t *user_name, uint64_t user_name_len,
    const uint8_t *user_id, uint64_t user_id_len,
    const uint8_t *challenge, uint64_t challenge_len,
    const uint8_t *prf_salt, uint64_t prf_salt_len,
    uint8_t *out_json, uint64_t out_cap, uint64_t *out_len
) {
    if (!out_len || !rp_id || rp_id_len == 0u || !user_name || user_name_len == 0u ||
        !user_id || user_id_len == 0u || !challenge || challenge_len < 16u) {
        return BLOOD_MOBILE_PLAT_ERR_INVALID_ARG;
    }
    *out_len = 0u;
    pthread_mutex_lock(&g_plat_mu);
    if (!g_plat_vm || !g_plat_activity || !g_plat_bridge_cls) {
        pthread_mutex_unlock(&g_plat_mu);
        return BLOOD_MOBILE_PLAT_ERR_UNSUPPORTED;
    }
    bool detached = false;
    JNIEnv *env = bmp_attach(&detached);
    int32_t rc = BLOOD_MOBILE_PLAT_ERR_FAILED;
    if (env) {
        jmethodID mid = (*env)->GetStaticMethodID(env, g_plat_bridge_cls, "passkeyCreate", "(Landroid/app/Activity;[B[B[B[B[B[I)[B");
        if (!bmp_clear_exc(env) && mid) {
            jbyteArray jrp = bmp_new_bytes(env, rp_id, rp_id_len);
            jbyteArray jun = bmp_new_bytes(env, user_name, user_name_len);
            jbyteArray juid = bmp_new_bytes(env, user_id, user_id_len);
            jbyteArray jch = bmp_new_bytes(env, challenge, challenge_len);
            jbyteArray jsalt = bmp_new_bytes(env, prf_salt, prf_salt_len);
            jintArray status = (*env)->NewIntArray(env, 1);
            if (jrp && jun && juid && jch && status) {
                jbyteArray res = (jbyteArray)(*env)->CallStaticObjectMethod(env, g_plat_bridge_cls, mid, g_plat_activity, jrp, jun, juid, jch, jsalt, status);
                if (!bmp_clear_exc(env)) {
                    jint st = BLOOD_MOBILE_PLAT_ERR_FAILED;
                    (*env)->GetIntArrayRegion(env, status, 0, 1, &st);
                    rc = (int32_t)st;
                    if (rc == BLOOD_MOBILE_PLAT_OK && res) rc = bmp_copy_jbytes(env, res, out_json, out_cap, out_len);
                }
                if (res) (*env)->DeleteLocalRef(env, res);
            }
            if (status) (*env)->DeleteLocalRef(env, status);
            if (jsalt) (*env)->DeleteLocalRef(env, jsalt);
            if (jch) (*env)->DeleteLocalRef(env, jch);
            if (juid) (*env)->DeleteLocalRef(env, juid);
            if (jun) (*env)->DeleteLocalRef(env, jun);
            if (jrp) (*env)->DeleteLocalRef(env, jrp);
        }
    }
    bmp_detach(detached);
    pthread_mutex_unlock(&g_plat_mu);
    return rc;
}

int32_t blood_mobile_passkey_authenticate(
    const uint8_t *rp_id, uint64_t rp_id_len,
    const uint8_t *challenge, uint64_t challenge_len,
    const uint8_t *prf_salt, uint64_t prf_salt_len,
    uint8_t *out_json, uint64_t out_cap, uint64_t *out_len
) {
    if (!out_len || !rp_id || rp_id_len == 0u || !challenge || challenge_len < 16u) {
        return BLOOD_MOBILE_PLAT_ERR_INVALID_ARG;
    }
    *out_len = 0u;
    pthread_mutex_lock(&g_plat_mu);
    if (!g_plat_vm || !g_plat_activity || !g_plat_bridge_cls) {
        pthread_mutex_unlock(&g_plat_mu);
        return BLOOD_MOBILE_PLAT_ERR_UNSUPPORTED;
    }
    bool detached = false;
    JNIEnv *env = bmp_attach(&detached);
    int32_t rc = BLOOD_MOBILE_PLAT_ERR_FAILED;
    if (env) {
        jmethodID mid = (*env)->GetStaticMethodID(env, g_plat_bridge_cls, "passkeyAuthenticate", "(Landroid/app/Activity;[B[B[B[I)[B");
        if (!bmp_clear_exc(env) && mid) {
            jbyteArray jrp = bmp_new_bytes(env, rp_id, rp_id_len);
            jbyteArray jch = bmp_new_bytes(env, challenge, challenge_len);
            jbyteArray jsalt = bmp_new_bytes(env, prf_salt, prf_salt_len);
            jintArray status = (*env)->NewIntArray(env, 1);
            if (jrp && jch && status) {
                jbyteArray res = (jbyteArray)(*env)->CallStaticObjectMethod(env, g_plat_bridge_cls, mid, g_plat_activity, jrp, jch, jsalt, status);
                if (!bmp_clear_exc(env)) {
                    jint st = BLOOD_MOBILE_PLAT_ERR_FAILED;
                    (*env)->GetIntArrayRegion(env, status, 0, 1, &st);
                    rc = (int32_t)st;
                    if (rc == BLOOD_MOBILE_PLAT_OK && res) rc = bmp_copy_jbytes(env, res, out_json, out_cap, out_len);
                }
                if (res) (*env)->DeleteLocalRef(env, res);
            }
            if (status) (*env)->DeleteLocalRef(env, status);
            if (jsalt) (*env)->DeleteLocalRef(env, jsalt);
            if (jch) (*env)->DeleteLocalRef(env, jch);
            if (jrp) (*env)->DeleteLocalRef(env, jrp);
        }
    }
    bmp_detach(detached);
    pthread_mutex_unlock(&g_plat_mu);
    return rc;
}

static int32_t bmp_poll_bytes(const char *method, uint8_t *out, uint64_t cap, uint64_t *out_len, uint32_t *out_present) {
    if (!out_len) return BLOOD_MOBILE_PLAT_ERR_INVALID_ARG;
    *out_len = 0u;
    if (out_present) *out_present = 0u;
    pthread_mutex_lock(&g_plat_mu);
    if (!g_plat_vm || !g_plat_activity || !g_plat_bridge_cls) {
        pthread_mutex_unlock(&g_plat_mu);
        return BLOOD_MOBILE_PLAT_ERR_UNSUPPORTED;
    }
    bool detached = false;
    JNIEnv *env = bmp_attach(&detached);
    int32_t rc = BLOOD_MOBILE_PLAT_ERR_FAILED;
    if (env) {
        jmethodID mid = (*env)->GetStaticMethodID(env, g_plat_bridge_cls, method, "(Landroid/app/Activity;)[B");
        if (!bmp_clear_exc(env) && mid) {
            jbyteArray res = (jbyteArray)(*env)->CallStaticObjectMethod(env, g_plat_bridge_cls, mid, g_plat_activity);
            if (!bmp_clear_exc(env)) {
                if (!res) {
                    rc = out_present ? BLOOD_MOBILE_PLAT_OK : BLOOD_MOBILE_PLAT_ERR_FAILED;
                } else {
                    if (out_present) *out_present = 1u;
                    rc = bmp_copy_jbytes(env, res, out, cap, out_len);
                    (*env)->DeleteLocalRef(env, res);
                }
            }
        }
    }
    bmp_detach(detached);
    pthread_mutex_unlock(&g_plat_mu);
    return rc;
}

int32_t blood_mobile_push_register_token(uint32_t *out_provider, uint8_t *out_token, uint64_t out_cap, uint64_t *out_len) {
    if (!out_provider) return BLOOD_MOBILE_PLAT_ERR_INVALID_ARG;
    *out_provider = BLOOD_MOBILE_PUSH_FCM;
    return bmp_poll_bytes("pushRegisterToken", out_token, out_cap, out_len, NULL);
}

int32_t blood_mobile_push_poll_message(uint8_t *out_json, uint64_t out_cap, uint64_t *out_len, uint32_t *out_has_msg) {
    if (!out_has_msg) return BLOOD_MOBILE_PLAT_ERR_INVALID_ARG;
    return bmp_poll_bytes("pushPollMessage", out_json, out_cap, out_len, out_has_msg);
}

int32_t blood_mobile_deeplink_poll(uint8_t *out_url, uint64_t out_cap, uint64_t *out_len, uint32_t *out_has_link) {
    if (!out_has_link) return BLOOD_MOBILE_PLAT_ERR_INVALID_ARG;
    return bmp_poll_bytes("pollDeepLink", out_url, out_cap, out_len, out_has_link);
}

int32_t blood_mobile_browser_open_webview(const uint8_t *url, uint64_t url_len) {
    if (!url || url_len < 8u || url_len > BLOOD_MOBILE_PLAT_MAX_URL_BYTES || memcmp(url, "https://", 8u) != 0) {
        return BLOOD_MOBILE_PLAT_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_plat_mu);
    if (!g_plat_vm || !g_plat_activity || !g_plat_bridge_cls) {
        pthread_mutex_unlock(&g_plat_mu);
        return BLOOD_MOBILE_PLAT_ERR_UNSUPPORTED;
    }
    bool detached = false;
    JNIEnv *env = bmp_attach(&detached);
    int32_t rc = BLOOD_MOBILE_PLAT_ERR_FAILED;
    if (env) {
        jmethodID mid = (*env)->GetStaticMethodID(env, g_plat_bridge_cls, "openWebView", "(Landroid/app/Activity;[B)I");
        if (!bmp_clear_exc(env) && mid) {
            jbyteArray ju = bmp_new_bytes(env, url, url_len);
            if (ju) {
                jint st = (*env)->CallStaticIntMethod(env, g_plat_bridge_cls, mid, g_plat_activity, ju);
                if (!bmp_clear_exc(env)) rc = (int32_t)st;
                (*env)->DeleteLocalRef(env, ju);
            }
        }
    }
    bmp_detach(detached);
    pthread_mutex_unlock(&g_plat_mu);
    return rc;
}

int32_t blood_mobile_browser_auth_session(
    const uint8_t *url, uint64_t url_len,
    const uint8_t *callback_scheme, uint64_t scheme_len,
    uint8_t *out_callback_url, uint64_t out_cap, uint64_t *out_len
) {
    if (!out_len || !url || url_len < 8u || url_len > BLOOD_MOBILE_PLAT_MAX_URL_BYTES ||
        memcmp(url, "https://", 8u) != 0 || !callback_scheme || scheme_len == 0u || scheme_len > 64u) {
        return BLOOD_MOBILE_PLAT_ERR_INVALID_ARG;
    }
    *out_len = 0u;
    pthread_mutex_lock(&g_plat_mu);
    if (!g_plat_vm || !g_plat_activity || !g_plat_bridge_cls) {
        pthread_mutex_unlock(&g_plat_mu);
        return BLOOD_MOBILE_PLAT_ERR_UNSUPPORTED;
    }
    bool detached = false;
    JNIEnv *env = bmp_attach(&detached);
    int32_t rc = BLOOD_MOBILE_PLAT_ERR_FAILED;
    if (env) {
        jmethodID mid = (*env)->GetStaticMethodID(env, g_plat_bridge_cls, "startAuthSession", "(Landroid/app/Activity;[B[B[I)[B");
        if (!bmp_clear_exc(env) && mid) {
            jbyteArray ju = bmp_new_bytes(env, url, url_len);
            jbyteArray js = bmp_new_bytes(env, callback_scheme, scheme_len);
            jintArray status = (*env)->NewIntArray(env, 1);
            if (ju && js && status) {
                jbyteArray res = (jbyteArray)(*env)->CallStaticObjectMethod(env, g_plat_bridge_cls, mid, g_plat_activity, ju, js, status);
                if (!bmp_clear_exc(env)) {
                    jint st = BLOOD_MOBILE_PLAT_ERR_FAILED;
                    (*env)->GetIntArrayRegion(env, status, 0, 1, &st);
                    rc = (int32_t)st;
                    if (rc == BLOOD_MOBILE_PLAT_OK && res) rc = bmp_copy_jbytes(env, res, out_callback_url, out_cap, out_len);
                }
                if (res) (*env)->DeleteLocalRef(env, res);
            }
            if (status) (*env)->DeleteLocalRef(env, status);
            if (js) (*env)->DeleteLocalRef(env, js);
            if (ju) (*env)->DeleteLocalRef(env, ju);
        }
    }
    bmp_detach(detached);
    pthread_mutex_unlock(&g_plat_mu);
    return rc;
}

int32_t blood_mobile_contacts_pick(uint8_t *out_json, uint64_t out_cap, uint64_t *out_len, uint32_t *out_has_contact) {
    if (!out_has_contact) return BLOOD_MOBILE_PLAT_ERR_INVALID_ARG;
    return bmp_poll_bytes("pickContact", out_json, out_cap, out_len, out_has_contact);
}

int32_t blood_mobile_device_info(uint8_t *out_json, uint64_t out_cap, uint64_t *out_len) {
    return bmp_poll_bytes("deviceInfo", out_json, out_cap, out_len, NULL);
}
