#import <UIKit/UIKit.h>

#include "../platform_abi.h"

NS_ASSUME_NONNULL_BEGIN

void blood_mobile_platform_ios_set_presenter(UIViewController * _Nullable controller);
void blood_mobile_platform_ios_on_apns_token(NSData *deviceToken);
void blood_mobile_platform_ios_on_push_payload(NSDictionary *userInfo, BOOL openedFromTap);
void blood_mobile_platform_ios_on_universal_link(NSURL *url);

NS_ASSUME_NONNULL_END
