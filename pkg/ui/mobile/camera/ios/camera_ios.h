#import <UIKit/UIKit.h>

#include "../camera_abi.h"

NS_ASSUME_NONNULL_BEGIN

/// Registers the presenting `UIViewController` used by `blood_mobile_camera_scan_barcode`.
/// Call from the host app's main thread (e.g. `BloodViewController.viewDidAppear:`).
void blood_mobile_camera_ios_set_presenter(UIViewController * _Nullable controller);

NS_ASSUME_NONNULL_END
