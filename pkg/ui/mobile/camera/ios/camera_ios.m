/* iOS AVFoundation + UIKit bridge for `pkg/ui/mobile/camera`.
 *
 * Compiles with `-std=c23 -fobjc-arc -Wall -Wextra -Werror` against the iOS SDK
 * (`Foundation`, `UIKit`, `AVFoundation`).
 */
#import "camera_ios.h"

#import <AVFoundation/AVFoundation.h>
#import <dispatch/dispatch.h>
#include <string.h>

static __weak UIViewController *g_camera_presenter = nil;

void blood_mobile_camera_ios_set_presenter(UIViewController * _Nullable controller) {
    if ([NSThread isMainThread]) {
        g_camera_presenter = controller;
    } else {
        dispatch_async(dispatch_get_main_queue(), ^{
            g_camera_presenter = controller;
        });
    }
}

static uint32_t bmc_map_auth_status(AVAuthorizationStatus st) {
    switch (st) {
    case AVAuthorizationStatusAuthorized:
        return BLOOD_MOBILE_CAM_PERM_GRANTED;
    case AVAuthorizationStatusDenied:
        return BLOOD_MOBILE_CAM_PERM_DENIED;
    case AVAuthorizationStatusRestricted:
        return BLOOD_MOBILE_CAM_PERM_RESTRICTED;
    case AVAuthorizationStatusNotDetermined:
    default:
        return BLOOD_MOBILE_CAM_PERM_NOT_DETERMINED;
    }
}

static NSArray<AVMetadataObjectType> *bmc_metadata_types(uint32_t mask) {
    NSMutableArray<AVMetadataObjectType> *types = [NSMutableArray array];
    if (mask & BLOOD_MOBILE_BARCODE_QR)          [types addObject:AVMetadataObjectTypeQRCode];
    if (mask & BLOOD_MOBILE_BARCODE_AZTEC)       [types addObject:AVMetadataObjectTypeAztecCode];
    if (mask & BLOOD_MOBILE_BARCODE_PDF417)      [types addObject:AVMetadataObjectTypePDF417Code];
    if (mask & BLOOD_MOBILE_BARCODE_DATA_MATRIX) [types addObject:AVMetadataObjectTypeDataMatrixCode];
    if (mask & BLOOD_MOBILE_BARCODE_CODE128)     [types addObject:AVMetadataObjectTypeCode128Code];
    if (mask & BLOOD_MOBILE_BARCODE_EAN13)       [types addObject:AVMetadataObjectTypeEAN13Code];
    if (mask & BLOOD_MOBILE_BARCODE_UPCE)        [types addObject:AVMetadataObjectTypeUPCECode];
    return types;
}

static uint32_t bmc_format_from_type(AVMetadataObjectType type) {
    if ([type isEqualToString:AVMetadataObjectTypeQRCode])         return BLOOD_MOBILE_BARCODE_QR;
    if ([type isEqualToString:AVMetadataObjectTypeAztecCode])      return BLOOD_MOBILE_BARCODE_AZTEC;
    if ([type isEqualToString:AVMetadataObjectTypePDF417Code])     return BLOOD_MOBILE_BARCODE_PDF417;
    if ([type isEqualToString:AVMetadataObjectTypeDataMatrixCode]) return BLOOD_MOBILE_BARCODE_DATA_MATRIX;
    if ([type isEqualToString:AVMetadataObjectTypeCode128Code])    return BLOOD_MOBILE_BARCODE_CODE128;
    if ([type isEqualToString:AVMetadataObjectTypeEAN13Code])      return BLOOD_MOBILE_BARCODE_EAN13;
    if ([type isEqualToString:AVMetadataObjectTypeUPCECode])       return BLOOD_MOBILE_BARCODE_UPCE;
    return 0u;
}

@interface BloodBarcodeScannerController : UIViewController <AVCaptureMetadataOutputObjectsDelegate>
@property (nonatomic, strong) AVCaptureSession *session;
@property (nonatomic, strong) AVCaptureVideoPreviewLayer *previewLayer;
@property (nonatomic, assign) uint32_t formatMask;
@property (nonatomic, assign) uint32_t facing;
@property (nonatomic, assign) BOOL torchEnabled;
@property (nonatomic, copy, nullable) NSString *promptText;
@property (nonatomic, copy) void (^completion)(int32_t status, uint32_t fmt, NSString * _Nullable payload);
@property (nonatomic, assign) BOOL finished;
@end

@implementation BloodBarcodeScannerController

- (void)viewDidLoad {
    [super viewDidLoad];
    self.view.backgroundColor = [UIColor blackColor];

    AVCaptureDevicePosition pos = (self.facing == BLOOD_MOBILE_CAM_FACING_FRONT)
        ? AVCaptureDevicePositionFront
        : AVCaptureDevicePositionBack;
    AVCaptureDevice *device = [AVCaptureDevice defaultDeviceWithDeviceType:AVCaptureDeviceTypeBuiltInWideAngleCamera
                                                                 mediaType:AVMediaTypeVideo
                                                                  position:pos];
    if (!device) {
        [self finishWithStatus:BLOOD_MOBILE_CAM_ERR_UNSUPPORTED format:0u payload:nil];
        return;
    }

    NSError *err = nil;
    AVCaptureDeviceInput *input = [AVCaptureDeviceInput deviceInputWithDevice:device error:&err];
    if (!input || err) {
        [self finishWithStatus:BLOOD_MOBILE_CAM_ERR_FAILED format:0u payload:nil];
        return;
    }

    self.session = [[AVCaptureSession alloc] init];
    if (![self.session canAddInput:input]) {
        [self finishWithStatus:BLOOD_MOBILE_CAM_ERR_FAILED format:0u payload:nil];
        return;
    }
    [self.session addInput:input];

    AVCaptureMetadataOutput *output = [[AVCaptureMetadataOutput alloc] init];
    if (![self.session canAddOutput:output]) {
        [self finishWithStatus:BLOOD_MOBILE_CAM_ERR_FAILED format:0u payload:nil];
        return;
    }
    [self.session addOutput:output];
    [output setMetadataObjectsDelegate:self queue:dispatch_get_main_queue()];
    output.metadataObjectTypes = bmc_metadata_types(self.formatMask);

    if (self.torchEnabled && [device hasTorch] && [device lockForConfiguration:nil]) {
        device.torchMode = AVCaptureTorchModeOn;
        [device unlockForConfiguration];
    }

    self.previewLayer = [AVCaptureVideoPreviewLayer layerWithSession:self.session];
    self.previewLayer.frame = self.view.bounds;
    self.previewLayer.videoGravity = AVLayerVideoGravityResizeAspectFill;
    [self.view.layer addSublayer:self.previewLayer];

    UIButton *cancelBtn = [UIButton buttonWithType:UIButtonTypeSystem];
    [cancelBtn setTitle:@"Cancel" forState:UIControlStateNormal];
    [cancelBtn setTitleColor:[UIColor whiteColor] forState:UIControlStateNormal];
    cancelBtn.frame = CGRectMake(16.0, 56.0, 88.0, 40.0);
    [cancelBtn addTarget:self action:@selector(onCancel) forControlEvents:UIControlEventTouchUpInside];
    [self.view addSubview:cancelBtn];

    if (self.promptText.length > 0) {
        UILabel *label = [[UILabel alloc] initWithFrame:CGRectMake(24.0, self.view.bounds.size.height - 96.0,
                                                                   self.view.bounds.size.width - 48.0, 48.0)];
        label.text = self.promptText;
        label.textColor = [UIColor whiteColor];
        label.textAlignment = NSTextAlignmentCenter;
        label.autoresizingMask = UIViewAutoresizingFlexibleWidth | UIViewAutoresizingFlexibleTopMargin;
        [self.view addSubview:label];
    }

    AVCaptureSession *sess = self.session;
    dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
        [sess startRunning];
    });
}

- (void)viewDidLayoutSubviews {
    [super viewDidLayoutSubviews];
    self.previewLayer.frame = self.view.bounds;
}

- (void)onCancel {
    [self finishWithStatus:BLOOD_MOBILE_CAM_CANCELLED format:0u payload:nil];
}

- (void)finishWithStatus:(int32_t)status format:(uint32_t)fmt payload:(NSString * _Nullable)payload {
    if (self.finished) return;
    self.finished = YES;
    AVCaptureSession *sess = self.session;
    if (sess.isRunning) {
        dispatch_async(dispatch_get_global_queue(QOS_CLASS_USER_INITIATED, 0), ^{
            [sess stopRunning];
        });
    }
    void (^cb)(int32_t, uint32_t, NSString * _Nullable) = self.completion;
    self.completion = nil;
    [self dismissViewControllerAnimated:YES completion:^{
        if (cb) cb(status, fmt, payload);
    }];
}

- (void)captureOutput:(AVCaptureOutput *)output
didOutputMetadataObjects:(NSArray<__kindof AVMetadataObject *> *)metadataObjects
       fromConnection:(AVCaptureConnection *)connection {
    (void)output;
    (void)connection;
    for (AVMetadataObject *obj in metadataObjects) {
        if (![obj isKindOfClass:[AVMetadataMachineReadableCodeObject class]]) continue;
        AVMetadataMachineReadableCodeObject *code = (AVMetadataMachineReadableCodeObject *)obj;
        uint32_t fmt = bmc_format_from_type(code.type);
        if (fmt == 0u || (fmt & self.formatMask) == 0u) continue;
        if (code.stringValue != nil) {
            [self finishWithStatus:BLOOD_MOBILE_CAM_OK format:fmt payload:code.stringValue];
            return;
        }
    }
}

@end

int32_t blood_mobile_camera_permission_status(uint32_t *out_status) {
    if (!out_status) return BLOOD_MOBILE_CAM_ERR_INVALID_ARG;
    *out_status = bmc_map_auth_status([AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo]);
    return BLOOD_MOBILE_CAM_OK;
}

int32_t blood_mobile_camera_request_permission(uint32_t *out_status) {
    if (!out_status) return BLOOD_MOBILE_CAM_ERR_INVALID_ARG;
    AVAuthorizationStatus cur = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo];
    if (cur != AVAuthorizationStatusNotDetermined) {
        *out_status = bmc_map_auth_status(cur);
        return BLOOD_MOBILE_CAM_OK;
    }
    __block BOOL granted = NO;
    dispatch_semaphore_t sem = dispatch_semaphore_create(0);
    [AVCaptureDevice requestAccessForMediaType:AVMediaTypeVideo completionHandler:^(BOOL ok) {
        granted = ok;
        dispatch_semaphore_signal(sem);
    }];
    dispatch_semaphore_wait(sem, DISPATCH_TIME_FOREVER);
    *out_status = granted ? BLOOD_MOBILE_CAM_PERM_GRANTED : BLOOD_MOBILE_CAM_PERM_DENIED;
    return BLOOD_MOBILE_CAM_OK;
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

    AVAuthorizationStatus auth = [AVCaptureDevice authorizationStatusForMediaType:AVMediaTypeVideo];
    if (auth == AVAuthorizationStatusRestricted) return BLOOD_MOBILE_CAM_ERR_RESTRICTED;
    if (auth != AVAuthorizationStatusAuthorized) return BLOOD_MOBILE_CAM_ERR_PERM_DENIED;

    NSString *promptStr = nil;
    if (prompt && prompt_len > 0u) {
        if (prompt_len > 256u || memchr(prompt, 0, (size_t)prompt_len) != NULL) {
            return BLOOD_MOBILE_CAM_ERR_INVALID_ARG;
        }
        promptStr = [[NSString alloc] initWithBytes:prompt length:(NSUInteger)prompt_len encoding:NSUTF8StringEncoding];
        if (!promptStr) return BLOOD_MOBILE_CAM_ERR_INVALID_ARG;
    }

    __block int32_t res_status = BLOOD_MOBILE_CAM_ERR_FAILED;
    __block uint32_t res_fmt = 0u;
    __block NSData *res_data = nil;
    dispatch_semaphore_t sem = dispatch_semaphore_create(0);

    dispatch_async(dispatch_get_main_queue(), ^{
        UIViewController *presenter = g_camera_presenter;
        if (!presenter) {
            res_status = BLOOD_MOBILE_CAM_ERR_UNSUPPORTED;
            dispatch_semaphore_signal(sem);
            return;
        }
        BloodBarcodeScannerController *vc = [[BloodBarcodeScannerController alloc] init];
        vc.formatMask = format_mask;
        vc.facing = facing;
        vc.torchEnabled = (torch != 0u);
        vc.promptText = promptStr;
        vc.modalPresentationStyle = UIModalPresentationFullScreen;
        vc.completion = ^(int32_t st, uint32_t fmt, NSString * _Nullable payload) {
            res_status = st;
            res_fmt = fmt;
            if (payload) {
                res_data = [payload dataUsingEncoding:NSUTF8StringEncoding];
            }
            dispatch_semaphore_signal(sem);
        };
        [presenter presentViewController:vc animated:YES completion:nil];
    });

    dispatch_semaphore_wait(sem, DISPATCH_TIME_FOREVER);
    if (res_status != BLOOD_MOBILE_CAM_OK) return res_status;
    if (!res_data || res_data.length > BLOOD_MOBILE_CAM_MAX_PAYLOAD_BYTES) {
        return BLOOD_MOBILE_CAM_ERR_FAILED;
    }
    *out_format = res_fmt;
    *out_len = (uint64_t)res_data.length;
    if (!out_buf || out_cap < (uint64_t)res_data.length) {
        return BLOOD_MOBILE_CAM_ERR_BUF_TOO_SMALL;
    }
    if (res_data.length > 0u) {
        memcpy(out_buf, res_data.bytes, (size_t)res_data.length);
    }
    return BLOOD_MOBILE_CAM_OK;
}
