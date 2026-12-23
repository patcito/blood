/* Shared C23 ABI for `pkg/ui/mobile/platform` (`namespace ui.mobile.platform`).
 *
 * Implemented on iOS in `ios/platform_ios.m` (`AuthenticationServices`, `SafariServices`,
 * `ContactsUI`, `UIKit`) and on Android in `android/platform_android.c` (JNI).
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define BLOOD_MOBILE_PLAT_OK                0
#define BLOOD_MOBILE_PLAT_CANCELLED         1
#define BLOOD_MOBILE_PLAT_ERR_PERM_DENIED   (-1)
#define BLOOD_MOBILE_PLAT_ERR_UNSUPPORTED   (-2)
#define BLOOD_MOBILE_PLAT_ERR_INVALID_ARG   (-3)
#define BLOOD_MOBILE_PLAT_ERR_BUF_TOO_SMALL (-4)
#define BLOOD_MOBILE_PLAT_ERR_FAILED        (-5)

#define BLOOD_MOBILE_PUSH_APNS 0u
#define BLOOD_MOBILE_PUSH_FCM  1u

#define BLOOD_MOBILE_PLAT_MAX_URL_BYTES ((uint64_t)65536u)
#define BLOOD_MOBILE_PLAT_MAX_BUF_BYTES ((uint64_t)262144u)

/* Passkeys (WebAuthn + optional PRF salt) */
int32_t blood_mobile_passkey_create(
    const uint8_t *rp_id, uint64_t rp_id_len,
    const uint8_t *user_name, uint64_t user_name_len,
    const uint8_t *user_id, uint64_t user_id_len,
    const uint8_t *challenge, uint64_t challenge_len,
    const uint8_t *prf_salt, uint64_t prf_salt_len,
    uint8_t *out_json, uint64_t out_cap, uint64_t *out_len
);

int32_t blood_mobile_passkey_authenticate(
    const uint8_t *rp_id, uint64_t rp_id_len,
    const uint8_t *challenge, uint64_t challenge_len,
    const uint8_t *prf_salt, uint64_t prf_salt_len,
    uint8_t *out_json, uint64_t out_cap, uint64_t *out_len
);

/* Remote push (APNs / FCM) */
int32_t blood_mobile_push_register_token(
    uint32_t *out_provider,
    uint8_t *out_token, uint64_t out_cap, uint64_t *out_len
);
int32_t blood_mobile_push_poll_message(
    uint8_t *out_json, uint64_t out_cap, uint64_t *out_len, uint32_t *out_has_msg
);

/* Universal Links / Android App Links */
int32_t blood_mobile_deeplink_poll(
    uint8_t *out_url, uint64_t out_cap, uint64_t *out_len, uint32_t *out_has_link
);

/* In-app WebView / Auth Browser */
int32_t blood_mobile_browser_open_webview(const uint8_t *url, uint64_t url_len);
int32_t blood_mobile_browser_auth_session(
    const uint8_t *url, uint64_t url_len,
    const uint8_t *callback_scheme, uint64_t scheme_len,
    uint8_t *out_callback_url, uint64_t out_cap, uint64_t *out_len
);

/* Native contact picker */
int32_t blood_mobile_contacts_pick(
    uint8_t *out_json, uint64_t out_cap, uint64_t *out_len, uint32_t *out_has_contact
);

/* Device metadata (UTF-8 JSON object: os_name, os_version, model, locale, timezone) */
int32_t blood_mobile_device_info(uint8_t *out_json, uint64_t out_cap, uint64_t *out_len);

#ifdef __cplusplus
}
#endif
