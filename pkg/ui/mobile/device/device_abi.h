/* Shared C23 ABI for `pkg/ui/mobile/device` (`namespace ui.mobile.device`).
 *
 * Implemented on iOS in `ios/device_ios.m` (`Security`, `LocalAuthentication`,
 * `UserNotifications`, `UIKit`) and on Android in `android/device_android.c` (JNI).
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BLOOD_MOBILE_DEV_OK                0
#define BLOOD_MOBILE_DEV_CANCELLED         1
#define BLOOD_MOBILE_DEV_ERR_NOT_FOUND     (-1)
#define BLOOD_MOBILE_DEV_ERR_PERM_DENIED   (-2)
#define BLOOD_MOBILE_DEV_ERR_BIO_UNAVAIL   (-3)
#define BLOOD_MOBILE_DEV_ERR_UNSUPPORTED   (-4)
#define BLOOD_MOBILE_DEV_ERR_INVALID_ARG   (-5)
#define BLOOD_MOBILE_DEV_ERR_BUF_TOO_SMALL (-6)
#define BLOOD_MOBILE_DEV_ERR_FAILED        (-7)

#define BLOOD_MOBILE_PROT_WHEN_UNLOCKED    0u
#define BLOOD_MOBILE_PROT_AFTER_FIRST      1u
#define BLOOD_MOBILE_PROT_BIOMETRY_CURRENT 2u

#define BLOOD_MOBILE_IMPACT_LIGHT  0u
#define BLOOD_MOBILE_IMPACT_MEDIUM 1u
#define BLOOD_MOBILE_IMPACT_HEAVY  2u
#define BLOOD_MOBILE_IMPACT_SOFT   3u
#define BLOOD_MOBILE_IMPACT_RIGID  4u

#define BLOOD_MOBILE_HAPTIC_SUCCESS 0u
#define BLOOD_MOBILE_HAPTIC_WARNING 1u
#define BLOOD_MOBILE_HAPTIC_ERROR   2u

#define BLOOD_MOBILE_DEV_MAX_KEY_BYTES    ((uint64_t)256u)
#define BLOOD_MOBILE_DEV_MAX_SECRET_BYTES ((uint64_t)65536u)
#define BLOOD_MOBILE_DEV_MAX_TEXT_BYTES   ((uint64_t)1048576u)

/* Secure storage */
int32_t blood_mobile_secure_get(
    const uint8_t *svc, uint64_t svc_len,
    const uint8_t *acct, uint64_t acct_len,
    uint8_t *out, uint64_t out_cap,
    uint64_t *out_len
);
int32_t blood_mobile_secure_set(
    const uint8_t *svc, uint64_t svc_len,
    const uint8_t *acct, uint64_t acct_len,
    const uint8_t *secret, uint64_t secret_len,
    uint32_t protection
);
int32_t blood_mobile_secure_delete(
    const uint8_t *svc, uint64_t svc_len,
    const uint8_t *acct, uint64_t acct_len
);

/* Biometrics */
int32_t blood_mobile_biometric_can_evaluate(uint32_t *out_available);
int32_t blood_mobile_biometric_authenticate(const uint8_t *reason, uint64_t reason_len);

/* Local notifications */
int32_t blood_mobile_notify_request_permission(uint32_t *out_granted);
int32_t blood_mobile_notify_schedule(
    const uint8_t *id, uint64_t id_len,
    const uint8_t *title, uint64_t title_len,
    const uint8_t *body, uint64_t body_len,
    const uint8_t *channel_id, uint64_t channel_id_len
);
int32_t blood_mobile_notify_cancel(const uint8_t *id, uint64_t id_len);

/* Clipboard */
int32_t blood_mobile_clipboard_read_text(uint8_t *out, uint64_t out_cap, uint64_t *out_len, uint32_t *out_has_text);
int32_t blood_mobile_clipboard_write_text(const uint8_t *text, uint64_t text_len);

/* Haptics */
int32_t blood_mobile_haptics_impact(uint32_t style);
int32_t blood_mobile_haptics_notify(uint32_t kind);
int32_t blood_mobile_haptics_selection(void);

#ifdef __cplusplus
}
#endif
