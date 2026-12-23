/* iOS AuthenticationServices, SafariServices, ContactsUI, and UIKit bridge
 * for `pkg/ui/mobile/platform`.
 *
 * Compiles with `-std=c23 -fobjc-arc -Wall -Wextra -Werror` against the iOS SDK.
 */
#import "platform_ios.h"

#import <AuthenticationServices/AuthenticationServices.h>
#import <Contacts/Contacts.h>
#import <ContactsUI/ContactsUI.h>
#import <SafariServices/SafariServices.h>
#import <dispatch/dispatch.h>
#include <string.h>

static __weak UIViewController *g_plat_presenter = nil;
static NSString *g_apns_token_hex = nil;
static NSMutableArray<NSData *> *g_push_queue = nil;
static NSMutableArray<NSString *> *g_link_queue = nil;

static void bmp_ensure_queues(void) {
    static dispatch_once_t onceToken;
    dispatch_once(&onceToken, ^{
        g_push_queue = [NSMutableArray array];
        g_link_queue = [NSMutableArray array];
    });
}

void blood_mobile_platform_ios_set_presenter(UIViewController * _Nullable controller) {
    if ([NSThread isMainThread]) {
        g_plat_presenter = controller;
    } else {
        dispatch_async(dispatch_get_main_queue(), ^{
            g_plat_presenter = controller;
        });
    }
}

void blood_mobile_platform_ios_on_apns_token(NSData *deviceToken) {
    if (!deviceToken) return;
    const uint8_t *bytes = (const uint8_t *)deviceToken.bytes;
    NSMutableString *hex = [NSMutableString stringWithCapacity:deviceToken.length * 2u];
    for (NSUInteger i = 0; i < deviceToken.length; i++) {
        [hex appendFormat:@"%02x", bytes[i]];
    }
    @synchronized([NSProcessInfo processInfo]) {
        g_apns_token_hex = [hex copy];
    }
}

void blood_mobile_platform_ios_on_push_payload(NSDictionary *userInfo, BOOL openedFromTap) {
    if (!userInfo) return;
    bmp_ensure_queues();
    NSDictionary *envelope = @{
        @"opened_from_tap": @(openedFromTap),
        @"payload": userInfo,
    };
    NSData *json = [NSJSONSerialization dataWithJSONObject:envelope options:0 error:nil];
    if (!json) return;
    @synchronized(g_push_queue) {
        if (g_push_queue.count >= 64u) [g_push_queue removeObjectAtIndex:0];
        [g_push_queue addObject:json];
    }
}

void blood_mobile_platform_ios_on_universal_link(NSURL *url) {
    if (!url.absoluteString) return;
    bmp_ensure_queues();
    @synchronized(g_link_queue) {
        if (g_link_queue.count >= 64u) [g_link_queue removeObjectAtIndex:0];
        [g_link_queue addObject:[url.absoluteString copy]];
    }
}

static NSString *bmp_utf8(const uint8_t *buf, uint64_t len, uint64_t max_len) {
    if (!buf || len == 0u || len > max_len || memchr(buf, 0, (size_t)len) != NULL) return nil;
    return [[NSString alloc] initWithBytes:buf length:(NSUInteger)len encoding:NSUTF8StringEncoding];
}

static int32_t bmp_copy_data(NSData *data, uint8_t *out, uint64_t cap, uint64_t *out_len) {
    if (!data || data.length > BLOOD_MOBILE_PLAT_MAX_BUF_BYTES) return BLOOD_MOBILE_PLAT_ERR_FAILED;
    *out_len = (uint64_t)data.length;
    if (!out || cap < (uint64_t)data.length) return BLOOD_MOBILE_PLAT_ERR_BUF_TOO_SMALL;
    if (data.length > 0u) memcpy(out, data.bytes, (size_t)data.length);
    return BLOOD_MOBILE_PLAT_OK;
}

@interface BloodPlatformAuthDelegate : NSObject <
    ASAuthorizationControllerDelegate,
    ASAuthorizationControllerPresentationContextProviding,
    ASWebAuthenticationPresentationContextProviding,
    CNContactPickerDelegate
>
@property (nonatomic, weak, nullable) UIWindow *anchorWindow;
@property (nonatomic, copy, nullable) void (^passkeyCompletion)(int32_t status, NSData * _Nullable json);
@property (nonatomic, copy, nullable) void (^contactCompletion)(int32_t status, NSData * _Nullable json);
@end

@implementation BloodPlatformAuthDelegate

- (ASPresentationAnchor)presentationAnchorForAuthorizationController:(ASAuthorizationController *)controller {
    (void)controller;
    return self.anchorWindow ?: [[UIWindow alloc] init];
}

- (ASPresentationAnchor)presentationAnchorForWebAuthenticationSession:(ASWebAuthenticationSession *)session {
    (void)session;
    return self.anchorWindow ?: [[UIWindow alloc] init];
}

- (void)authorizationController:(ASAuthorizationController *)controller
   didCompleteWithAuthorization:(ASAuthorization *)authorization {
    (void)controller;
    NSMutableDictionary *dict = [NSMutableDictionary dictionary];
    if ([authorization.credential isKindOfClass:[ASAuthorizationPlatformPublicKeyCredentialRegistration class]]) {
        ASAuthorizationPlatformPublicKeyCredentialRegistration *reg =
            (ASAuthorizationPlatformPublicKeyCredentialRegistration *)authorization.credential;
        dict[@"credential_id"] = [reg.credentialID base64EncodedStringWithOptions:0] ?: @"";
        dict[@"client_data_json"] = [reg.rawClientDataJSON base64EncodedStringWithOptions:0] ?: @"";
        dict[@"attestation_object"] = [reg.rawAttestationObject base64EncodedStringWithOptions:0] ?: @"";
        if (@available(iOS 18.0, *)) {
            if (reg.prf && reg.prf.first) {
                dict[@"prf_output"] = [reg.prf.first base64EncodedStringWithOptions:0] ?: @"";
            }
        }
    } else if ([authorization.credential isKindOfClass:[ASAuthorizationPlatformPublicKeyCredentialAssertion class]]) {
        ASAuthorizationPlatformPublicKeyCredentialAssertion *assn =
            (ASAuthorizationPlatformPublicKeyCredentialAssertion *)authorization.credential;
        dict[@"credential_id"] = [assn.credentialID base64EncodedStringWithOptions:0] ?: @"";
        dict[@"client_data_json"] = [assn.rawClientDataJSON base64EncodedStringWithOptions:0] ?: @"";
        dict[@"authenticator_data"] = [assn.rawAuthenticatorData base64EncodedStringWithOptions:0] ?: @"";
        dict[@"signature"] = [assn.signature base64EncodedStringWithOptions:0] ?: @"";
        if (assn.userID) {
            dict[@"user_handle"] = [assn.userID base64EncodedStringWithOptions:0] ?: @"";
        }
        if (@available(iOS 18.0, *)) {
            if (assn.prf && assn.prf.first) {
                dict[@"prf_output"] = [assn.prf.first base64EncodedStringWithOptions:0] ?: @"";
            }
        }
    }
    NSData *json = [NSJSONSerialization dataWithJSONObject:dict options:0 error:nil];
    void (^cb)(int32_t, NSData * _Nullable) = self.passkeyCompletion;
    self.passkeyCompletion = nil;
    if (cb) cb(json ? BLOOD_MOBILE_PLAT_OK : BLOOD_MOBILE_PLAT_ERR_FAILED, json);
}

- (void)authorizationController:(ASAuthorizationController *)controller
           didCompleteWithError:(NSError *)error {
    (void)controller;
    int32_t st = (error && error.code == ASAuthorizationErrorCanceled)
        ? BLOOD_MOBILE_PLAT_CANCELLED
        : BLOOD_MOBILE_PLAT_ERR_FAILED;
    void (^cb)(int32_t, NSData * _Nullable) = self.passkeyCompletion;
    self.passkeyCompletion = nil;
    if (cb) cb(st, nil);
}

- (void)contactPicker:(CNContactPickerViewController *)picker didSelectContact:(CNContact *)contact {
    (void)picker;
    NSMutableArray<NSString *> *emails = [NSMutableArray array];
    for (CNLabeledValue<NSString *> *e in contact.emailAddresses) {
        if (e.value) [emails addObject:e.value];
    }
    NSMutableArray<NSString *> *phones = [NSMutableArray array];
    for (CNLabeledValue<CNPhoneNumber *> *p in contact.phoneNumbers) {
        if (p.value.stringValue) [phones addObject:p.value.stringValue];
    }
    NSString *name = [CNContactFormatter stringFromContact:contact style:CNContactFormatterStyleFullName] ?: @"";
    NSDictionary *dict = @{ @"display_name": name, @"emails": emails, @"phones": phones };
    NSData *json = [NSJSONSerialization dataWithJSONObject:dict options:0 error:nil];
    void (^cb)(int32_t, NSData * _Nullable) = self.contactCompletion;
    self.contactCompletion = nil;
    if (cb) cb(json ? BLOOD_MOBILE_PLAT_OK : BLOOD_MOBILE_PLAT_ERR_FAILED, json);
}

- (void)contactPickerDidCancel:(CNContactPickerViewController *)picker {
    (void)picker;
    void (^cb)(int32_t, NSData * _Nullable) = self.contactCompletion;
    self.contactCompletion = nil;
    if (cb) cb(BLOOD_MOBILE_PLAT_CANCELLED, nil);
}

@end

int32_t blood_mobile_passkey_create(
    const uint8_t *rp_id, uint64_t rp_id_len,
    const uint8_t *user_name, uint64_t user_name_len,
    const uint8_t *user_id, uint64_t user_id_len,
    const uint8_t *challenge, uint64_t challenge_len,
    const uint8_t *prf_salt, uint64_t prf_salt_len,
    uint8_t *out_json, uint64_t out_cap, uint64_t *out_len
) {
    if (!out_len || !user_id || user_id_len == 0u || !challenge || challenge_len < 16u) {
        return BLOOD_MOBILE_PLAT_ERR_INVALID_ARG;
    }
    *out_len = 0u;
    NSString *rp = bmp_utf8(rp_id, rp_id_len, 256u);
    NSString *uname = bmp_utf8(user_name, user_name_len, 256u);
    if (!rp || !uname) return BLOOD_MOBILE_PLAT_ERR_INVALID_ARG;

    NSData *uidData = [NSData dataWithBytes:user_id length:(NSUInteger)user_id_len];
    NSData *chData = [NSData dataWithBytes:challenge length:(NSUInteger)challenge_len];
    NSData *saltData = (prf_salt && prf_salt_len > 0u)
        ? [NSData dataWithBytes:prf_salt length:(NSUInteger)prf_salt_len]
        : nil;

    __block int32_t rc = BLOOD_MOBILE_PLAT_ERR_FAILED;
    __block NSData *resJson = nil;
    dispatch_semaphore_t sem = dispatch_semaphore_create(0);
    __block BloodPlatformAuthDelegate *delegate = [[BloodPlatformAuthDelegate alloc] init];

    dispatch_async(dispatch_get_main_queue(), ^{
        UIViewController *presenter = g_plat_presenter;
        delegate.anchorWindow = presenter.view.window;
        ASAuthorizationPlatformPublicKeyCredentialProvider *provider =
            [[ASAuthorizationPlatformPublicKeyCredentialProvider alloc] initWithRelyingPartyIdentifier:rp];
        ASAuthorizationPlatformPublicKeyCredentialRegistrationRequest *req =
            [provider createCredentialRegistrationRequestWithChallenge:chData name:uname userID:uidData];
        if (@available(iOS 18.0, *)) {
            if (saltData) {
                ASAuthorizationPublicKeyCredentialPRFAssertionInputValues *vals =
                    [[ASAuthorizationPublicKeyCredentialPRFAssertionInputValues alloc] initWithSaltInput1:saltData saltInput2:nil];
                req.prf = [ASAuthorizationPublicKeyCredentialPRFRegistrationInput inputWithInputValues:vals];
            }
        }
        ASAuthorizationController *ctrl = [[ASAuthorizationController alloc] initWithAuthorizationRequests:@[req]];
        ctrl.delegate = delegate;
        ctrl.presentationContextProvider = delegate;
        delegate.passkeyCompletion = ^(int32_t st, NSData * _Nullable json) {
            rc = st;
            resJson = json;
            dispatch_semaphore_signal(sem);
        };
        [ctrl performRequests];
    });

    dispatch_semaphore_wait(sem, DISPATCH_TIME_FOREVER);
    delegate = nil;
    if (rc != BLOOD_MOBILE_PLAT_OK) return rc;
    return bmp_copy_data(resJson, out_json, out_cap, out_len);
}

int32_t blood_mobile_passkey_authenticate(
    const uint8_t *rp_id, uint64_t rp_id_len,
    const uint8_t *challenge, uint64_t challenge_len,
    const uint8_t *prf_salt, uint64_t prf_salt_len,
    uint8_t *out_json, uint64_t out_cap, uint64_t *out_len
) {
    if (!out_len || !challenge || challenge_len < 16u) return BLOOD_MOBILE_PLAT_ERR_INVALID_ARG;
    *out_len = 0u;
    NSString *rp = bmp_utf8(rp_id, rp_id_len, 256u);
    if (!rp) return BLOOD_MOBILE_PLAT_ERR_INVALID_ARG;

    NSData *chData = [NSData dataWithBytes:challenge length:(NSUInteger)challenge_len];
    NSData *saltData = (prf_salt && prf_salt_len > 0u)
        ? [NSData dataWithBytes:prf_salt length:(NSUInteger)prf_salt_len]
        : nil;

    __block int32_t rc = BLOOD_MOBILE_PLAT_ERR_FAILED;
    __block NSData *resJson = nil;
    dispatch_semaphore_t sem = dispatch_semaphore_create(0);
    __block BloodPlatformAuthDelegate *delegate = [[BloodPlatformAuthDelegate alloc] init];

    dispatch_async(dispatch_get_main_queue(), ^{
        UIViewController *presenter = g_plat_presenter;
        delegate.anchorWindow = presenter.view.window;
        ASAuthorizationPlatformPublicKeyCredentialProvider *provider =
            [[ASAuthorizationPlatformPublicKeyCredentialProvider alloc] initWithRelyingPartyIdentifier:rp];
        ASAuthorizationPlatformPublicKeyCredentialAssertionRequest *req =
            [provider createCredentialAssertionRequestWithChallenge:chData];
        if (@available(iOS 18.0, *)) {
            if (saltData) {
                ASAuthorizationPublicKeyCredentialPRFAssertionInputValues *vals =
                    [[ASAuthorizationPublicKeyCredentialPRFAssertionInputValues alloc] initWithSaltInput1:saltData saltInput2:nil];
                req.prf = [ASAuthorizationPublicKeyCredentialPRFAssertionInput inputWithInputValues:vals];
            }
        }
        ASAuthorizationController *ctrl = [[ASAuthorizationController alloc] initWithAuthorizationRequests:@[req]];
        ctrl.delegate = delegate;
        ctrl.presentationContextProvider = delegate;
        delegate.passkeyCompletion = ^(int32_t st, NSData * _Nullable json) {
            rc = st;
            resJson = json;
            dispatch_semaphore_signal(sem);
        };
        [ctrl performRequests];
    });

    dispatch_semaphore_wait(sem, DISPATCH_TIME_FOREVER);
    delegate = nil;
    if (rc != BLOOD_MOBILE_PLAT_OK) return rc;
    return bmp_copy_data(resJson, out_json, out_cap, out_len);
}

int32_t blood_mobile_push_register_token(
    uint32_t *out_provider,
    uint8_t *out_token, uint64_t out_cap, uint64_t *out_len
) {
    if (!out_provider || !out_len) return BLOOD_MOBILE_PLAT_ERR_INVALID_ARG;
    *out_provider = BLOOD_MOBILE_PUSH_APNS;
    *out_len = 0u;
    dispatch_async(dispatch_get_main_queue(), ^{
        [[UIApplication sharedApplication] registerForRemoteNotifications];
    });
    NSString *tok = nil;
    @synchronized([NSProcessInfo processInfo]) {
        tok = g_apns_token_hex;
    }
    if (!tok) return BLOOD_MOBILE_PLAT_ERR_FAILED;
    return bmp_copy_data([tok dataUsingEncoding:NSUTF8StringEncoding], out_token, out_cap, out_len);
}

int32_t blood_mobile_push_poll_message(
    uint8_t *out_json, uint64_t out_cap, uint64_t *out_len, uint32_t *out_has_msg
) {
    if (!out_len || !out_has_msg) return BLOOD_MOBILE_PLAT_ERR_INVALID_ARG;
    *out_len = 0u;
    *out_has_msg = 0u;
    bmp_ensure_queues();
    NSData *msg = nil;
    @synchronized(g_push_queue) {
        if (g_push_queue.count > 0u) {
            msg = g_push_queue[0];
            [g_push_queue removeObjectAtIndex:0];
        }
    }
    if (!msg) return BLOOD_MOBILE_PLAT_OK;
    *out_has_msg = 1u;
    return bmp_copy_data(msg, out_json, out_cap, out_len);
}

int32_t blood_mobile_deeplink_poll(
    uint8_t *out_url, uint64_t out_cap, uint64_t *out_len, uint32_t *out_has_link
) {
    if (!out_len || !out_has_link) return BLOOD_MOBILE_PLAT_ERR_INVALID_ARG;
    *out_len = 0u;
    *out_has_link = 0u;
    bmp_ensure_queues();
    NSString *link = nil;
    @synchronized(g_link_queue) {
        if (g_link_queue.count > 0u) {
            link = g_link_queue[0];
            [g_link_queue removeObjectAtIndex:0];
        }
    }
    if (!link) return BLOOD_MOBILE_PLAT_OK;
    *out_has_link = 1u;
    return bmp_copy_data([link dataUsingEncoding:NSUTF8StringEncoding], out_url, out_cap, out_len);
}

int32_t blood_mobile_browser_open_webview(const uint8_t *url, uint64_t url_len) {
    NSString *u = bmp_utf8(url, url_len, BLOOD_MOBILE_PLAT_MAX_URL_BYTES);
    if (!u || ![u hasPrefix:@"https://"]) return BLOOD_MOBILE_PLAT_ERR_INVALID_ARG;
    NSURL *nsurl = [NSURL URLWithString:u];
    if (!nsurl) return BLOOD_MOBILE_PLAT_ERR_INVALID_ARG;
    dispatch_async(dispatch_get_main_queue(), ^{
        UIViewController *presenter = g_plat_presenter;
        if (!presenter) return;
        SFSafariViewController *safari = [[SFSafariViewController alloc] initWithURL:nsurl];
        [presenter presentViewController:safari animated:YES completion:nil];
    });
    return BLOOD_MOBILE_PLAT_OK;
}

int32_t blood_mobile_browser_auth_session(
    const uint8_t *url, uint64_t url_len,
    const uint8_t *callback_scheme, uint64_t scheme_len,
    uint8_t *out_callback_url, uint64_t out_cap, uint64_t *out_len
) {
    if (!out_len) return BLOOD_MOBILE_PLAT_ERR_INVALID_ARG;
    *out_len = 0u;
    NSString *u = bmp_utf8(url, url_len, BLOOD_MOBILE_PLAT_MAX_URL_BYTES);
    NSString *scheme = bmp_utf8(callback_scheme, scheme_len, 64u);
    if (!u || ![u hasPrefix:@"https://"] || !scheme) return BLOOD_MOBILE_PLAT_ERR_INVALID_ARG;
    NSURL *nsurl = [NSURL URLWithString:u];
    if (!nsurl) return BLOOD_MOBILE_PLAT_ERR_INVALID_ARG;

    __block int32_t rc = BLOOD_MOBILE_PLAT_ERR_FAILED;
    __block NSData *cbData = nil;
    dispatch_semaphore_t sem = dispatch_semaphore_create(0);
    __block BloodPlatformAuthDelegate *delegate = [[BloodPlatformAuthDelegate alloc] init];
    __block ASWebAuthenticationSession *session = nil;

    dispatch_async(dispatch_get_main_queue(), ^{
        delegate.anchorWindow = g_plat_presenter.view.window;
        session = [[ASWebAuthenticationSession alloc] initWithURL:nsurl
                                                callbackURLScheme:scheme
                                                completionHandler:^(NSURL * _Nullable callbackURL, NSError * _Nullable error) {
            if (callbackURL.absoluteString) {
                cbData = [callbackURL.absoluteString dataUsingEncoding:NSUTF8StringEncoding];
                rc = BLOOD_MOBILE_PLAT_OK;
            } else if (error && error.code == ASWebAuthenticationSessionErrorCodeCanceledLogin) {
                rc = BLOOD_MOBILE_PLAT_CANCELLED;
            } else {
                rc = BLOOD_MOBILE_PLAT_ERR_FAILED;
            }
            dispatch_semaphore_signal(sem);
        }];
        session.presentationContextProvider = delegate;
        [session start];
    });

    dispatch_semaphore_wait(sem, DISPATCH_TIME_FOREVER);
    session = nil;
    delegate = nil;
    if (rc != BLOOD_MOBILE_PLAT_OK) return rc;
    return bmp_copy_data(cbData, out_callback_url, out_cap, out_len);
}

int32_t blood_mobile_contacts_pick(
    uint8_t *out_json, uint64_t out_cap, uint64_t *out_len, uint32_t *out_has_contact
) {
    if (!out_len || !out_has_contact) return BLOOD_MOBILE_PLAT_ERR_INVALID_ARG;
    *out_len = 0u;
    *out_has_contact = 0u;

    __block int32_t rc = BLOOD_MOBILE_PLAT_CANCELLED;
    __block NSData *resJson = nil;
    dispatch_semaphore_t sem = dispatch_semaphore_create(0);
    __block BloodPlatformAuthDelegate *delegate = [[BloodPlatformAuthDelegate alloc] init];

    dispatch_async(dispatch_get_main_queue(), ^{
        UIViewController *presenter = g_plat_presenter;
        if (!presenter) {
            rc = BLOOD_MOBILE_PLAT_ERR_UNSUPPORTED;
            dispatch_semaphore_signal(sem);
            return;
        }
        CNContactPickerViewController *picker = [[CNContactPickerViewController alloc] init];
        picker.delegate = delegate;
        delegate.contactCompletion = ^(int32_t st, NSData * _Nullable json) {
            rc = st;
            resJson = json;
            dispatch_semaphore_signal(sem);
        };
        [presenter presentViewController:picker animated:YES completion:nil];
    });

    dispatch_semaphore_wait(sem, DISPATCH_TIME_FOREVER);
    delegate = nil;
    if (rc == BLOOD_MOBILE_PLAT_CANCELLED) return BLOOD_MOBILE_PLAT_OK;
    if (rc != BLOOD_MOBILE_PLAT_OK) return rc;
    *out_has_contact = 1u;
    return bmp_copy_data(resJson, out_json, out_cap, out_len);
}

int32_t blood_mobile_device_info(uint8_t *out_json, uint64_t out_cap, uint64_t *out_len) {
    if (!out_len) return BLOOD_MOBILE_PLAT_ERR_INVALID_ARG;
    *out_len = 0u;
    UIDevice *dev = [UIDevice currentDevice];
    NSDictionary *dict = @{
        @"os_name": dev.systemName ?: @"iOS",
        @"os_version": dev.systemVersion ?: @"",
        @"model": dev.model ?: @"",
        @"locale": [NSLocale currentLocale].localeIdentifier ?: @"en_US",
        @"timezone": [NSTimeZone localTimeZone].name ?: @"UTC",
    };
    NSData *json = [NSJSONSerialization dataWithJSONObject:dict options:0 error:nil];
    return bmp_copy_data(json, out_json, out_cap, out_len);
}
