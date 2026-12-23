/* iOS Security, LocalAuthentication, UserNotifications, and UIKit bridge
 * for `pkg/ui/mobile/device`.
 *
 * Compiles with `-std=c23 -fobjc-arc -Wall -Wextra -Werror` against the iOS SDK.
 */
#import "device_ios.h"

#import <LocalAuthentication/LocalAuthentication.h>
#import <Security/Security.h>
#import <UIKit/UIKit.h>
#import <UserNotifications/UserNotifications.h>
#import <dispatch/dispatch.h>
#include <string.h>

static NSString *bmd_utf8_str(const uint8_t *buf, uint64_t len, uint64_t max_len) {
    if (!buf || len == 0u || len > max_len || memchr(buf, 0, (size_t)len) != NULL) return nil;
    return [[NSString alloc] initWithBytes:buf length:(NSUInteger)len encoding:NSUTF8StringEncoding];
}

int32_t blood_mobile_secure_get(
    const uint8_t *svc, uint64_t svc_len,
    const uint8_t *acct, uint64_t acct_len,
    uint8_t *out, uint64_t out_cap,
    uint64_t *out_len
) {
    if (!out_len) return BLOOD_MOBILE_DEV_ERR_INVALID_ARG;
    *out_len = 0u;
    NSString *s = bmd_utf8_str(svc, svc_len, BLOOD_MOBILE_DEV_MAX_KEY_BYTES);
    NSString *a = bmd_utf8_str(acct, acct_len, BLOOD_MOBILE_DEV_MAX_KEY_BYTES);
    if (!s || !a) return BLOOD_MOBILE_DEV_ERR_INVALID_ARG;

    NSDictionary *query = @{
        (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
        (__bridge id)kSecAttrService: s,
        (__bridge id)kSecAttrAccount: a,
        (__bridge id)kSecReturnData: @YES,
        (__bridge id)kSecMatchLimit: (__bridge id)kSecMatchLimitOne,
    };
    CFTypeRef result = NULL;
    OSStatus st = SecItemCopyMatching((__bridge CFDictionaryRef)query, &result);
    if (st == errSecItemNotFound) return BLOOD_MOBILE_DEV_ERR_NOT_FOUND;
    if (st == errSecUserCanceled) return BLOOD_MOBILE_DEV_CANCELLED;
    if (st == errSecAuthFailed) return BLOOD_MOBILE_DEV_ERR_PERM_DENIED;
    if (st != errSecSuccess || !result) return BLOOD_MOBILE_DEV_ERR_FAILED;

    NSData *data = (__bridge_transfer NSData *)result;
    if (![data isKindOfClass:[NSData class]] || data.length > BLOOD_MOBILE_DEV_MAX_SECRET_BYTES) {
        return BLOOD_MOBILE_DEV_ERR_FAILED;
    }
    *out_len = (uint64_t)data.length;
    if (!out || out_cap < (uint64_t)data.length) return BLOOD_MOBILE_DEV_ERR_BUF_TOO_SMALL;
    if (data.length > 0u) memcpy(out, data.bytes, (size_t)data.length);
    return BLOOD_MOBILE_DEV_OK;
}

int32_t blood_mobile_secure_set(
    const uint8_t *svc, uint64_t svc_len,
    const uint8_t *acct, uint64_t acct_len,
    const uint8_t *secret, uint64_t secret_len,
    uint32_t protection
) {
    NSString *s = bmd_utf8_str(svc, svc_len, BLOOD_MOBILE_DEV_MAX_KEY_BYTES);
    NSString *a = bmd_utf8_str(acct, acct_len, BLOOD_MOBILE_DEV_MAX_KEY_BYTES);
    if (!s || !a || !secret || secret_len == 0u || secret_len > BLOOD_MOBILE_DEV_MAX_SECRET_BYTES) {
        return BLOOD_MOBILE_DEV_ERR_INVALID_ARG;
    }

    NSDictionary *delQuery = @{
        (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
        (__bridge id)kSecAttrService: s,
        (__bridge id)kSecAttrAccount: a,
    };
    (void)SecItemDelete((__bridge CFDictionaryRef)delQuery);

    NSMutableDictionary *add = [NSMutableDictionary dictionaryWithDictionary:@{
        (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
        (__bridge id)kSecAttrService: s,
        (__bridge id)kSecAttrAccount: a,
        (__bridge id)kSecValueData: [NSData dataWithBytes:secret length:(NSUInteger)secret_len],
    }];

    if (protection == BLOOD_MOBILE_PROT_BIOMETRY_CURRENT) {
        CFErrorRef acErr = NULL;
        SecAccessControlRef ac = SecAccessControlCreateWithFlags(
            kCFAllocatorDefault,
            kSecAttrAccessibleWhenPasscodeSetThisDeviceOnly,
            kSecAccessControlBiometryCurrentSet,
            &acErr
        );
        if (!ac) {
            if (acErr) CFRelease(acErr);
            return BLOOD_MOBILE_DEV_ERR_BIO_UNAVAIL;
        }
        add[(__bridge id)kSecAttrAccessControl] = (__bridge_transfer id)ac;
    } else if (protection == BLOOD_MOBILE_PROT_AFTER_FIRST) {
        add[(__bridge id)kSecAttrAccessible] = (__bridge id)kSecAttrAccessibleAfterFirstUnlockThisDeviceOnly;
    } else {
        add[(__bridge id)kSecAttrAccessible] = (__bridge id)kSecAttrAccessibleWhenUnlockedThisDeviceOnly;
    }

    OSStatus st = SecItemAdd((__bridge CFDictionaryRef)add, NULL);
    return (st == errSecSuccess) ? BLOOD_MOBILE_DEV_OK : BLOOD_MOBILE_DEV_ERR_FAILED;
}

int32_t blood_mobile_secure_delete(
    const uint8_t *svc, uint64_t svc_len,
    const uint8_t *acct, uint64_t acct_len
) {
    NSString *s = bmd_utf8_str(svc, svc_len, BLOOD_MOBILE_DEV_MAX_KEY_BYTES);
    NSString *a = bmd_utf8_str(acct, acct_len, BLOOD_MOBILE_DEV_MAX_KEY_BYTES);
    if (!s || !a) return BLOOD_MOBILE_DEV_ERR_INVALID_ARG;

    NSDictionary *query = @{
        (__bridge id)kSecClass: (__bridge id)kSecClassGenericPassword,
        (__bridge id)kSecAttrService: s,
        (__bridge id)kSecAttrAccount: a,
    };
    OSStatus st = SecItemDelete((__bridge CFDictionaryRef)query);
    if (st == errSecItemNotFound) return BLOOD_MOBILE_DEV_ERR_NOT_FOUND;
    return (st == errSecSuccess) ? BLOOD_MOBILE_DEV_OK : BLOOD_MOBILE_DEV_ERR_FAILED;
}

int32_t blood_mobile_biometric_can_evaluate(uint32_t *out_available) {
    if (!out_available) return BLOOD_MOBILE_DEV_ERR_INVALID_ARG;
    LAContext *ctx = [[LAContext alloc] init];
    NSError *err = nil;
    BOOL ok = [ctx canEvaluatePolicy:LAPolicyDeviceOwnerAuthenticationWithBiometrics error:&err];
    *out_available = ok ? 1u : 0u;
    return BLOOD_MOBILE_DEV_OK;
}

int32_t blood_mobile_biometric_authenticate(const uint8_t *reason, uint64_t reason_len) {
    NSString *r = bmd_utf8_str(reason, reason_len, BLOOD_MOBILE_DEV_MAX_KEY_BYTES);
    if (!r) return BLOOD_MOBILE_DEV_ERR_INVALID_ARG;

    LAContext *ctx = [[LAContext alloc] init];
    NSError *checkErr = nil;
    if (![ctx canEvaluatePolicy:LAPolicyDeviceOwnerAuthenticationWithBiometrics error:&checkErr]) {
        return BLOOD_MOBILE_DEV_ERR_BIO_UNAVAIL;
    }

    __block int32_t rc = BLOOD_MOBILE_DEV_ERR_FAILED;
    dispatch_semaphore_t sem = dispatch_semaphore_create(0);
    [ctx evaluatePolicy:LAPolicyDeviceOwnerAuthenticationWithBiometrics
        localizedReason:r
                  reply:^(BOOL success, NSError * _Nullable error) {
        if (success) {
            rc = BLOOD_MOBILE_DEV_OK;
        } else if (error && (error.code == LAErrorUserCancel || error.code == LAErrorSystemCancel || error.code == LAErrorAppCancel)) {
            rc = BLOOD_MOBILE_DEV_CANCELLED;
        } else {
            rc = BLOOD_MOBILE_DEV_ERR_PERM_DENIED;
        }
        dispatch_semaphore_signal(sem);
    }];
    dispatch_semaphore_wait(sem, DISPATCH_TIME_FOREVER);
    return rc;
}

int32_t blood_mobile_notify_request_permission(uint32_t *out_granted) {
    if (!out_granted) return BLOOD_MOBILE_DEV_ERR_INVALID_ARG;
    *out_granted = 0u;
    __block BOOL granted = NO;
    dispatch_semaphore_t sem = dispatch_semaphore_create(0);
    UNAuthorizationOptions opts = UNAuthorizationOptionAlert | UNAuthorizationOptionSound | UNAuthorizationOptionBadge;
    [[UNUserNotificationCenter currentNotificationCenter] requestAuthorizationWithOptions:opts
                                                                        completionHandler:^(BOOL ok, NSError * _Nullable err) {
        (void)err;
        granted = ok;
        dispatch_semaphore_signal(sem);
    }];
    dispatch_semaphore_wait(sem, DISPATCH_TIME_FOREVER);
    *out_granted = granted ? 1u : 0u;
    return BLOOD_MOBILE_DEV_OK;
}

int32_t blood_mobile_notify_schedule(
    const uint8_t *id, uint64_t id_len,
    const uint8_t *title, uint64_t title_len,
    const uint8_t *body, uint64_t body_len,
    const uint8_t *channel_id, uint64_t channel_id_len
) {
    (void)channel_id;
    (void)channel_id_len;
    NSString *ident = bmd_utf8_str(id, id_len, BLOOD_MOBILE_DEV_MAX_KEY_BYTES);
    NSString *t = bmd_utf8_str(title, title_len, BLOOD_MOBILE_DEV_MAX_TEXT_BYTES);
    if (!ident || !t) return BLOOD_MOBILE_DEV_ERR_INVALID_ARG;

    NSString *b = @"";
    if (body && body_len > 0u) {
        b = bmd_utf8_str(body, body_len, BLOOD_MOBILE_DEV_MAX_TEXT_BYTES);
        if (!b) return BLOOD_MOBILE_DEV_ERR_INVALID_ARG;
    }

    UNMutableNotificationContent *content = [[UNMutableNotificationContent alloc] init];
    content.title = t;
    content.body = b;
    UNNotificationRequest *req = [UNNotificationRequest requestWithIdentifier:ident content:content trigger:nil];

    __block int32_t rc = BLOOD_MOBILE_DEV_OK;
    dispatch_semaphore_t sem = dispatch_semaphore_create(0);
    [[UNUserNotificationCenter currentNotificationCenter] addNotificationRequest:req withCompletionHandler:^(NSError * _Nullable err) {
        if (err) rc = BLOOD_MOBILE_DEV_ERR_FAILED;
        dispatch_semaphore_signal(sem);
    }];
    dispatch_semaphore_wait(sem, DISPATCH_TIME_FOREVER);
    return rc;
}

int32_t blood_mobile_notify_cancel(const uint8_t *id, uint64_t id_len) {
    NSString *ident = bmd_utf8_str(id, id_len, BLOOD_MOBILE_DEV_MAX_KEY_BYTES);
    if (!ident) return BLOOD_MOBILE_DEV_ERR_INVALID_ARG;
    UNUserNotificationCenter *center = [UNUserNotificationCenter currentNotificationCenter];
    [center removePendingNotificationRequestsWithIdentifiers:@[ident]];
    [center removeDeliveredNotificationsWithIdentifiers:@[ident]];
    return BLOOD_MOBILE_DEV_OK;
}

int32_t blood_mobile_clipboard_read_text(uint8_t *out, uint64_t out_cap, uint64_t *out_len, uint32_t *out_has_text) {
    if (!out_len || !out_has_text) return BLOOD_MOBILE_DEV_ERR_INVALID_ARG;
    *out_len = 0u;
    *out_has_text = 0u;

    __block NSString *str = nil;
    if ([NSThread isMainThread]) {
        str = [UIPasteboard generalPasteboard].string;
    } else {
        dispatch_sync(dispatch_get_main_queue(), ^{
            str = [UIPasteboard generalPasteboard].string;
        });
    }
    if (!str) return BLOOD_MOBILE_DEV_OK;
    NSData *data = [str dataUsingEncoding:NSUTF8StringEncoding];
    if (!data || data.length > BLOOD_MOBILE_DEV_MAX_TEXT_BYTES) return BLOOD_MOBILE_DEV_ERR_FAILED;
    *out_has_text = 1u;
    *out_len = (uint64_t)data.length;
    if (!out || out_cap < (uint64_t)data.length) return BLOOD_MOBILE_DEV_ERR_BUF_TOO_SMALL;
    if (data.length > 0u) memcpy(out, data.bytes, (size_t)data.length);
    return BLOOD_MOBILE_DEV_OK;
}

int32_t blood_mobile_clipboard_write_text(const uint8_t *text, uint64_t text_len) {
    if (text_len > BLOOD_MOBILE_DEV_MAX_TEXT_BYTES) return BLOOD_MOBILE_DEV_ERR_INVALID_ARG;
    NSString *str = @"";
    if (text_len > 0u) {
        str = bmd_utf8_str(text, text_len, BLOOD_MOBILE_DEV_MAX_TEXT_BYTES);
        if (!str) return BLOOD_MOBILE_DEV_ERR_INVALID_ARG;
    }
    dispatch_async(dispatch_get_main_queue(), ^{
        [UIPasteboard generalPasteboard].string = str;
    });
    return BLOOD_MOBILE_DEV_OK;
}

int32_t blood_mobile_haptics_impact(uint32_t style) {
    UIImpactFeedbackStyle s = UIImpactFeedbackStyleMedium;
    switch (style) {
    case BLOOD_MOBILE_IMPACT_LIGHT: s = UIImpactFeedbackStyleLight; break;
    case BLOOD_MOBILE_IMPACT_HEAVY: s = UIImpactFeedbackStyleHeavy; break;
    case BLOOD_MOBILE_IMPACT_SOFT:  s = UIImpactFeedbackStyleSoft;  break;
    case BLOOD_MOBILE_IMPACT_RIGID: s = UIImpactFeedbackStyleRigid; break;
    default:                        s = UIImpactFeedbackStyleMedium; break;
    }
    dispatch_async(dispatch_get_main_queue(), ^{
        UIImpactFeedbackGenerator *gen = [[UIImpactFeedbackGenerator alloc] initWithStyle:s];
        [gen prepare];
        [gen impactOccurred];
    });
    return BLOOD_MOBILE_DEV_OK;
}

int32_t blood_mobile_haptics_notify(uint32_t kind) {
    UINotificationFeedbackType t = UINotificationFeedbackTypeSuccess;
    if (kind == BLOOD_MOBILE_HAPTIC_WARNING) t = UINotificationFeedbackTypeWarning;
    else if (kind == BLOOD_MOBILE_HAPTIC_ERROR) t = UINotificationFeedbackTypeError;
    dispatch_async(dispatch_get_main_queue(), ^{
        UINotificationFeedbackGenerator *gen = [[UINotificationFeedbackGenerator alloc] init];
        [gen prepare];
        [gen notificationOccurred:t];
    });
    return BLOOD_MOBILE_DEV_OK;
}

int32_t blood_mobile_haptics_selection(void) {
    dispatch_async(dispatch_get_main_queue(), ^{
        UISelectionFeedbackGenerator *gen = [[UISelectionFeedbackGenerator alloc] init];
        [gen prepare];
        [gen selectionChanged];
    });
    return BLOOD_MOBILE_DEV_OK;
}
