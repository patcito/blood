/* Android C23/JNI bridge for `pkg/ui/mobile/device`.
 *
 * Delegates Keystore, BiometricPrompt, NotificationManager, ClipboardManager, and
 * VibrationEffect calls to `dev.blood.mobile.BloodDeviceBridge` via JNI.
 * Compiles with `aarch64-linux-android28-clang -std=c23 -Wall -Wextra -Werror`.
 */
#include "device_android.h"

#include <pthread.h>
#include <stdbool.h>
#include <string.h>

static pthread_mutex_t g_dev_mu = PTHREAD_MUTEX_INITIALIZER;
static JavaVM *g_dev_vm = NULL;
static jobject g_dev_activity = NULL;
static jclass g_dev_bridge_cls = NULL;

static JNIEnv *bmd_attach(bool *out_detached) {
    *out_detached = false;
    if (!g_dev_vm) return NULL;
    JNIEnv *env = NULL;
    jint rc = (*g_dev_vm)->GetEnv(g_dev_vm, (void **)&env, JNI_VERSION_1_6);
    if (rc == JNI_OK) return env;
    if (rc == JNI_EDETACHED && (*g_dev_vm)->AttachCurrentThread(g_dev_vm, &env, NULL) == JNI_OK) {
        *out_detached = true;
        return env;
    }
    return NULL;
}

static void bmd_detach(bool detached) {
    if (detached && g_dev_vm) (*g_dev_vm)->DetachCurrentThread(g_dev_vm);
}

static bool bmd_clear_exc(JNIEnv *env) {
    if ((*env)->ExceptionCheck(env)) {
        (*env)->ExceptionClear(env);
        return true;
    }
    return false;
}

static jbyteArray bmd_new_bytes(JNIEnv *env, const uint8_t *buf, uint64_t len) {
    if (!buf || len == 0u) return NULL;
    jbyteArray arr = (*env)->NewByteArray(env, (jsize)len);
    if (arr) (*env)->SetByteArrayRegion(env, arr, 0, (jsize)len, (const jbyte *)buf);
    return arr;
}

int32_t blood_mobile_device_android_init(JavaVM *vm, jobject activity_global_ref) {
    if (!vm || !activity_global_ref) return BLOOD_MOBILE_DEV_ERR_INVALID_ARG;
    pthread_mutex_lock(&g_dev_mu);
    g_dev_vm = vm;
    g_dev_activity = activity_global_ref;
    bool detached = false;
    JNIEnv *env = bmd_attach(&detached);
    if (env) {
        jclass local = (*env)->FindClass(env, "dev/blood/mobile/BloodDeviceBridge");
        if (!bmd_clear_exc(env) && local) {
            if (g_dev_bridge_cls) (*env)->DeleteGlobalRef(env, g_dev_bridge_cls);
            g_dev_bridge_cls = (jclass)(*env)->NewGlobalRef(env, local);
            (*env)->DeleteLocalRef(env, local);
        }
    }
    bmd_detach(detached);
    pthread_mutex_unlock(&g_dev_mu);
    return BLOOD_MOBILE_DEV_OK;
}

void blood_mobile_device_android_shutdown(void) {
    pthread_mutex_lock(&g_dev_mu);
    bool detached = false;
    JNIEnv *env = bmd_attach(&detached);
    if (env && g_dev_bridge_cls) {
        (*env)->DeleteGlobalRef(env, g_dev_bridge_cls);
        g_dev_bridge_cls = NULL;
    }
    bmd_detach(detached);
    g_dev_activity = NULL;
    g_dev_vm = NULL;
    pthread_mutex_unlock(&g_dev_mu);
}

int32_t blood_mobile_secure_get(
    const uint8_t *svc, uint64_t svc_len,
    const uint8_t *acct, uint64_t acct_len,
    uint8_t *out, uint64_t out_cap,
    uint64_t *out_len
) {
    if (!out_len || !svc || svc_len == 0u || svc_len > BLOOD_MOBILE_DEV_MAX_KEY_BYTES ||
        !acct || acct_len == 0u || acct_len > BLOOD_MOBILE_DEV_MAX_KEY_BYTES) {
        return BLOOD_MOBILE_DEV_ERR_INVALID_ARG;
    }
    *out_len = 0u;
    pthread_mutex_lock(&g_dev_mu);
    if (!g_dev_vm || !g_dev_activity || !g_dev_bridge_cls) {
        pthread_mutex_unlock(&g_dev_mu);
        return BLOOD_MOBILE_DEV_ERR_UNSUPPORTED;
    }
    bool detached = false;
    JNIEnv *env = bmd_attach(&detached);
    int32_t rc = BLOOD_MOBILE_DEV_ERR_FAILED;
    if (env) {
        jmethodID mid = (*env)->GetStaticMethodID(env, g_dev_bridge_cls, "secureGet", "(Landroid/app/Activity;[B[B[I)[B");
        if (!bmd_clear_exc(env) && mid) {
            jbyteArray jsvc = bmd_new_bytes(env, svc, svc_len);
            jbyteArray jacct = bmd_new_bytes(env, acct, acct_len);
            jintArray status = (*env)->NewIntArray(env, 1);
            if (jsvc && jacct && status) {
                jbyteArray res = (jbyteArray)(*env)->CallStaticObjectMethod(env, g_dev_bridge_cls, mid, g_dev_activity, jsvc, jacct, status);
                if (!bmd_clear_exc(env)) {
                    jint st = BLOOD_MOBILE_DEV_ERR_FAILED;
                    (*env)->GetIntArrayRegion(env, status, 0, 1, &st);
                    rc = (int32_t)st;
                    if (rc == BLOOD_MOBILE_DEV_OK && res) {
                        jsize n = (*env)->GetArrayLength(env, res);
                        if (n < 0 || (uint64_t)n > BLOOD_MOBILE_DEV_MAX_SECRET_BYTES) {
                            rc = BLOOD_MOBILE_DEV_ERR_FAILED;
                        } else {
                            *out_len = (uint64_t)n;
                            if (!out || out_cap < (uint64_t)n) rc = BLOOD_MOBILE_DEV_ERR_BUF_TOO_SMALL;
                            else if (n > 0) (*env)->GetByteArrayRegion(env, res, 0, n, (jbyte *)out);
                        }
                    }
                }
                if (res) (*env)->DeleteLocalRef(env, res);
            }
            if (status) (*env)->DeleteLocalRef(env, status);
            if (jacct) (*env)->DeleteLocalRef(env, jacct);
            if (jsvc) (*env)->DeleteLocalRef(env, jsvc);
        }
    }
    bmd_detach(detached);
    pthread_mutex_unlock(&g_dev_mu);
    return rc;
}

int32_t blood_mobile_secure_set(
    const uint8_t *svc, uint64_t svc_len,
    const uint8_t *acct, uint64_t acct_len,
    const uint8_t *secret, uint64_t secret_len,
    uint32_t protection
) {
    if (!svc || svc_len == 0u || svc_len > BLOOD_MOBILE_DEV_MAX_KEY_BYTES ||
        !acct || acct_len == 0u || acct_len > BLOOD_MOBILE_DEV_MAX_KEY_BYTES ||
        !secret || secret_len == 0u || secret_len > BLOOD_MOBILE_DEV_MAX_SECRET_BYTES) {
        return BLOOD_MOBILE_DEV_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_dev_mu);
    if (!g_dev_vm || !g_dev_activity || !g_dev_bridge_cls) {
        pthread_mutex_unlock(&g_dev_mu);
        return BLOOD_MOBILE_DEV_ERR_UNSUPPORTED;
    }
    bool detached = false;
    JNIEnv *env = bmd_attach(&detached);
    int32_t rc = BLOOD_MOBILE_DEV_ERR_FAILED;
    if (env) {
        jmethodID mid = (*env)->GetStaticMethodID(env, g_dev_bridge_cls, "secureSet", "(Landroid/app/Activity;[B[B[BI)I");
        if (!bmd_clear_exc(env) && mid) {
            jbyteArray jsvc = bmd_new_bytes(env, svc, svc_len);
            jbyteArray jacct = bmd_new_bytes(env, acct, acct_len);
            jbyteArray jsec = bmd_new_bytes(env, secret, secret_len);
            if (jsvc && jacct && jsec) {
                jint st = (*env)->CallStaticIntMethod(env, g_dev_bridge_cls, mid, g_dev_activity, jsvc, jacct, jsec, (jint)protection);
                if (!bmd_clear_exc(env)) rc = (int32_t)st;
            }
            if (jsec) (*env)->DeleteLocalRef(env, jsec);
            if (jacct) (*env)->DeleteLocalRef(env, jacct);
            if (jsvc) (*env)->DeleteLocalRef(env, jsvc);
        }
    }
    bmd_detach(detached);
    pthread_mutex_unlock(&g_dev_mu);
    return rc;
}

int32_t blood_mobile_secure_delete(const uint8_t *svc, uint64_t svc_len, const uint8_t *acct, uint64_t acct_len) {
    if (!svc || svc_len == 0u || svc_len > BLOOD_MOBILE_DEV_MAX_KEY_BYTES ||
        !acct || acct_len == 0u || acct_len > BLOOD_MOBILE_DEV_MAX_KEY_BYTES) {
        return BLOOD_MOBILE_DEV_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_dev_mu);
    if (!g_dev_vm || !g_dev_activity || !g_dev_bridge_cls) {
        pthread_mutex_unlock(&g_dev_mu);
        return BLOOD_MOBILE_DEV_ERR_UNSUPPORTED;
    }
    bool detached = false;
    JNIEnv *env = bmd_attach(&detached);
    int32_t rc = BLOOD_MOBILE_DEV_ERR_FAILED;
    if (env) {
        jmethodID mid = (*env)->GetStaticMethodID(env, g_dev_bridge_cls, "secureDelete", "(Landroid/app/Activity;[B[B)I");
        if (!bmd_clear_exc(env) && mid) {
            jbyteArray jsvc = bmd_new_bytes(env, svc, svc_len);
            jbyteArray jacct = bmd_new_bytes(env, acct, acct_len);
            if (jsvc && jacct) {
                jint st = (*env)->CallStaticIntMethod(env, g_dev_bridge_cls, mid, g_dev_activity, jsvc, jacct);
                if (!bmd_clear_exc(env)) rc = (int32_t)st;
            }
            if (jacct) (*env)->DeleteLocalRef(env, jacct);
            if (jsvc) (*env)->DeleteLocalRef(env, jsvc);
        }
    }
    bmd_detach(detached);
    pthread_mutex_unlock(&g_dev_mu);
    return rc;
}

int32_t blood_mobile_biometric_can_evaluate(uint32_t *out_available) {
    if (!out_available) return BLOOD_MOBILE_DEV_ERR_INVALID_ARG;
    *out_available = 0u;
    pthread_mutex_lock(&g_dev_mu);
    if (!g_dev_vm || !g_dev_activity || !g_dev_bridge_cls) {
        pthread_mutex_unlock(&g_dev_mu);
        return BLOOD_MOBILE_DEV_ERR_UNSUPPORTED;
    }
    bool detached = false;
    JNIEnv *env = bmd_attach(&detached);
    int32_t rc = BLOOD_MOBILE_DEV_ERR_FAILED;
    if (env) {
        jmethodID mid = (*env)->GetStaticMethodID(env, g_dev_bridge_cls, "canBiometricAuth", "(Landroid/app/Activity;)Z");
        if (!bmd_clear_exc(env) && mid) {
            jboolean ok = (*env)->CallStaticBooleanMethod(env, g_dev_bridge_cls, mid, g_dev_activity);
            if (!bmd_clear_exc(env)) {
                *out_available = ok ? 1u : 0u;
                rc = BLOOD_MOBILE_DEV_OK;
            }
        }
    }
    bmd_detach(detached);
    pthread_mutex_unlock(&g_dev_mu);
    return rc;
}

int32_t blood_mobile_biometric_authenticate(const uint8_t *reason, uint64_t reason_len) {
    if (!reason || reason_len == 0u || reason_len > BLOOD_MOBILE_DEV_MAX_KEY_BYTES) {
        return BLOOD_MOBILE_DEV_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_dev_mu);
    if (!g_dev_vm || !g_dev_activity || !g_dev_bridge_cls) {
        pthread_mutex_unlock(&g_dev_mu);
        return BLOOD_MOBILE_DEV_ERR_UNSUPPORTED;
    }
    bool detached = false;
    JNIEnv *env = bmd_attach(&detached);
    int32_t rc = BLOOD_MOBILE_DEV_ERR_FAILED;
    if (env) {
        jmethodID mid = (*env)->GetStaticMethodID(env, g_dev_bridge_cls, "authenticateBiometric", "(Landroid/app/Activity;[B)I");
        if (!bmd_clear_exc(env) && mid) {
            jbyteArray jr = bmd_new_bytes(env, reason, reason_len);
            if (jr) {
                jint st = (*env)->CallStaticIntMethod(env, g_dev_bridge_cls, mid, g_dev_activity, jr);
                if (!bmd_clear_exc(env)) rc = (int32_t)st;
                (*env)->DeleteLocalRef(env, jr);
            }
        }
    }
    bmd_detach(detached);
    pthread_mutex_unlock(&g_dev_mu);
    return rc;
}

int32_t blood_mobile_notify_request_permission(uint32_t *out_granted) {
    if (!out_granted) return BLOOD_MOBILE_DEV_ERR_INVALID_ARG;
    *out_granted = 0u;
    pthread_mutex_lock(&g_dev_mu);
    if (!g_dev_vm || !g_dev_activity || !g_dev_bridge_cls) {
        pthread_mutex_unlock(&g_dev_mu);
        return BLOOD_MOBILE_DEV_ERR_UNSUPPORTED;
    }
    bool detached = false;
    JNIEnv *env = bmd_attach(&detached);
    int32_t rc = BLOOD_MOBILE_DEV_ERR_FAILED;
    if (env) {
        jmethodID mid = (*env)->GetStaticMethodID(env, g_dev_bridge_cls, "requestNotifyPermission", "(Landroid/app/Activity;)Z");
        if (!bmd_clear_exc(env) && mid) {
            jboolean ok = (*env)->CallStaticBooleanMethod(env, g_dev_bridge_cls, mid, g_dev_activity);
            if (!bmd_clear_exc(env)) {
                *out_granted = ok ? 1u : 0u;
                rc = BLOOD_MOBILE_DEV_OK;
            }
        }
    }
    bmd_detach(detached);
    pthread_mutex_unlock(&g_dev_mu);
    return rc;
}

int32_t blood_mobile_notify_schedule(
    const uint8_t *id, uint64_t id_len,
    const uint8_t *title, uint64_t title_len,
    const uint8_t *body, uint64_t body_len,
    const uint8_t *channel_id, uint64_t channel_id_len
) {
    if (!id || id_len == 0u || id_len > BLOOD_MOBILE_DEV_MAX_KEY_BYTES ||
        !title || title_len == 0u || title_len > BLOOD_MOBILE_DEV_MAX_TEXT_BYTES ||
        body_len > BLOOD_MOBILE_DEV_MAX_TEXT_BYTES || channel_id_len > BLOOD_MOBILE_DEV_MAX_KEY_BYTES) {
        return BLOOD_MOBILE_DEV_ERR_INVALID_ARG;
    }
    pthread_mutex_lock(&g_dev_mu);
    if (!g_dev_vm || !g_dev_activity || !g_dev_bridge_cls) {
        pthread_mutex_unlock(&g_dev_mu);
        return BLOOD_MOBILE_DEV_ERR_UNSUPPORTED;
    }
    bool detached = false;
    JNIEnv *env = bmd_attach(&detached);
    int32_t rc = BLOOD_MOBILE_DEV_ERR_FAILED;
    if (env) {
        jmethodID mid = (*env)->GetStaticMethodID(env, g_dev_bridge_cls, "scheduleNotification", "(Landroid/app/Activity;[B[B[B[B)I");
        if (!bmd_clear_exc(env) && mid) {
            jbyteArray jid = bmd_new_bytes(env, id, id_len);
            jbyteArray jt = bmd_new_bytes(env, title, title_len);
            jbyteArray jb = bmd_new_bytes(env, body, body_len);
            jbyteArray jc = bmd_new_bytes(env, channel_id, channel_id_len);
            if (jid && jt) {
                jint st = (*env)->CallStaticIntMethod(env, g_dev_bridge_cls, mid, g_dev_activity, jid, jt, jb, jc);
                if (!bmd_clear_exc(env)) rc = (int32_t)st;
            }
            if (jc) (*env)->DeleteLocalRef(env, jc);
            if (jb) (*env)->DeleteLocalRef(env, jb);
            if (jt) (*env)->DeleteLocalRef(env, jt);
            if (jid) (*env)->DeleteLocalRef(env, jid);
        }
    }
    bmd_detach(detached);
    pthread_mutex_unlock(&g_dev_mu);
    return rc;
}

int32_t blood_mobile_notify_cancel(const uint8_t *id, uint64_t id_len) {
    if (!id || id_len == 0u || id_len > BLOOD_MOBILE_DEV_MAX_KEY_BYTES) return BLOOD_MOBILE_DEV_ERR_INVALID_ARG;
    pthread_mutex_lock(&g_dev_mu);
    if (!g_dev_vm || !g_dev_activity || !g_dev_bridge_cls) {
        pthread_mutex_unlock(&g_dev_mu);
        return BLOOD_MOBILE_DEV_ERR_UNSUPPORTED;
    }
    bool detached = false;
    JNIEnv *env = bmd_attach(&detached);
    int32_t rc = BLOOD_MOBILE_DEV_ERR_FAILED;
    if (env) {
        jmethodID mid = (*env)->GetStaticMethodID(env, g_dev_bridge_cls, "cancelNotification", "(Landroid/app/Activity;[B)I");
        if (!bmd_clear_exc(env) && mid) {
            jbyteArray jid = bmd_new_bytes(env, id, id_len);
            if (jid) {
                jint st = (*env)->CallStaticIntMethod(env, g_dev_bridge_cls, mid, g_dev_activity, jid);
                if (!bmd_clear_exc(env)) rc = (int32_t)st;
                (*env)->DeleteLocalRef(env, jid);
            }
        }
    }
    bmd_detach(detached);
    pthread_mutex_unlock(&g_dev_mu);
    return rc;
}

int32_t blood_mobile_clipboard_read_text(uint8_t *out, uint64_t out_cap, uint64_t *out_len, uint32_t *out_has_text) {
    if (!out_len || !out_has_text) return BLOOD_MOBILE_DEV_ERR_INVALID_ARG;
    *out_len = 0u;
    *out_has_text = 0u;
    pthread_mutex_lock(&g_dev_mu);
    if (!g_dev_vm || !g_dev_activity || !g_dev_bridge_cls) {
        pthread_mutex_unlock(&g_dev_mu);
        return BLOOD_MOBILE_DEV_ERR_UNSUPPORTED;
    }
    bool detached = false;
    JNIEnv *env = bmd_attach(&detached);
    int32_t rc = BLOOD_MOBILE_DEV_ERR_FAILED;
    if (env) {
        jmethodID mid = (*env)->GetStaticMethodID(env, g_dev_bridge_cls, "clipboardReadText", "(Landroid/app/Activity;)[B");
        if (!bmd_clear_exc(env) && mid) {
            jbyteArray res = (jbyteArray)(*env)->CallStaticObjectMethod(env, g_dev_bridge_cls, mid, g_dev_activity);
            if (!bmd_clear_exc(env)) {
                if (!res) {
                    rc = BLOOD_MOBILE_DEV_OK;
                } else {
                    jsize n = (*env)->GetArrayLength(env, res);
                    if (n < 0 || (uint64_t)n > BLOOD_MOBILE_DEV_MAX_TEXT_BYTES) {
                        rc = BLOOD_MOBILE_DEV_ERR_FAILED;
                    } else {
                        *out_has_text = 1u;
                        *out_len = (uint64_t)n;
                        if (!out || out_cap < (uint64_t)n) rc = BLOOD_MOBILE_DEV_ERR_BUF_TOO_SMALL;
                        else {
                            if (n > 0) (*env)->GetByteArrayRegion(env, res, 0, n, (jbyte *)out);
                            rc = BLOOD_MOBILE_DEV_OK;
                        }
                    }
                    (*env)->DeleteLocalRef(env, res);
                }
            }
        }
    }
    bmd_detach(detached);
    pthread_mutex_unlock(&g_dev_mu);
    return rc;
}

int32_t blood_mobile_clipboard_write_text(const uint8_t *text, uint64_t text_len) {
    if (text_len > BLOOD_MOBILE_DEV_MAX_TEXT_BYTES) return BLOOD_MOBILE_DEV_ERR_INVALID_ARG;
    pthread_mutex_lock(&g_dev_mu);
    if (!g_dev_vm || !g_dev_activity || !g_dev_bridge_cls) {
        pthread_mutex_unlock(&g_dev_mu);
        return BLOOD_MOBILE_DEV_ERR_UNSUPPORTED;
    }
    bool detached = false;
    JNIEnv *env = bmd_attach(&detached);
    int32_t rc = BLOOD_MOBILE_DEV_ERR_FAILED;
    if (env) {
        jmethodID mid = (*env)->GetStaticMethodID(env, g_dev_bridge_cls, "clipboardWriteText", "(Landroid/app/Activity;[B)I");
        if (!bmd_clear_exc(env) && mid) {
            jbyteArray jt = bmd_new_bytes(env, text, text_len);
            jint st = (*env)->CallStaticIntMethod(env, g_dev_bridge_cls, mid, g_dev_activity, jt);
            if (!bmd_clear_exc(env)) rc = (int32_t)st;
            if (jt) (*env)->DeleteLocalRef(env, jt);
        }
    }
    bmd_detach(detached);
    pthread_mutex_unlock(&g_dev_mu);
    return rc;
}

static int32_t bmd_call_haptic(const char *method, jint arg, bool has_arg) {
    pthread_mutex_lock(&g_dev_mu);
    if (!g_dev_vm || !g_dev_activity || !g_dev_bridge_cls) {
        pthread_mutex_unlock(&g_dev_mu);
        return BLOOD_MOBILE_DEV_ERR_UNSUPPORTED;
    }
    bool detached = false;
    JNIEnv *env = bmd_attach(&detached);
    int32_t rc = BLOOD_MOBILE_DEV_ERR_FAILED;
    if (env) {
        const char *sig = has_arg ? "(Landroid/app/Activity;I)I" : "(Landroid/app/Activity;)I";
        jmethodID mid = (*env)->GetStaticMethodID(env, g_dev_bridge_cls, method, sig);
        if (!bmd_clear_exc(env) && mid) {
            jint st = has_arg
                ? (*env)->CallStaticIntMethod(env, g_dev_bridge_cls, mid, g_dev_activity, arg)
                : (*env)->CallStaticIntMethod(env, g_dev_bridge_cls, mid, g_dev_activity);
            if (!bmd_clear_exc(env)) rc = (int32_t)st;
        }
    }
    bmd_detach(detached);
    pthread_mutex_unlock(&g_dev_mu);
    return rc;
}

int32_t blood_mobile_haptics_impact(uint32_t style) {
    return bmd_call_haptic("hapticImpact", (jint)style, true);
}

int32_t blood_mobile_haptics_notify(uint32_t kind) {
    return bmd_call_haptic("hapticNotify", (jint)kind, true);
}

int32_t blood_mobile_haptics_selection(void) {
    return bmd_call_haptic("hapticSelection", 0, false);
}
