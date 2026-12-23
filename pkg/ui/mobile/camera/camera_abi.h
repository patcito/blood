/* Shared C23 ABI for `pkg/ui/mobile/camera` (`namespace ui.mobile.camera`).
 *
 * Implemented on iOS in `ios/camera_ios.m` (AVFoundation + UIKit) and on Android
 * in `android/camera_android.c` (JNI bridge to CameraX / ML Kit or ZXing).
 */
#pragma once

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Status codes returned by `blood_mobile_camera_*` operations. */
#define BLOOD_MOBILE_CAM_OK                0
#define BLOOD_MOBILE_CAM_CANCELLED         1
#define BLOOD_MOBILE_CAM_ERR_PERM_DENIED   (-1)
#define BLOOD_MOBILE_CAM_ERR_RESTRICTED    (-2)
#define BLOOD_MOBILE_CAM_ERR_UNSUPPORTED   (-3)
#define BLOOD_MOBILE_CAM_ERR_INVALID_ARG   (-4)
#define BLOOD_MOBILE_CAM_ERR_BUF_TOO_SMALL (-5)
#define BLOOD_MOBILE_CAM_ERR_FAILED        (-6)

/* Permission status values matching `ui.mobile.camera.PermissionStatus`. */
#define BLOOD_MOBILE_CAM_PERM_NOT_DETERMINED 0u
#define BLOOD_MOBILE_CAM_PERM_GRANTED        1u
#define BLOOD_MOBILE_CAM_PERM_DENIED         2u
#define BLOOD_MOBILE_CAM_PERM_RESTRICTED     3u

/* Barcode format bitflags matching `ui.mobile.camera.BarcodeFormat`. */
#define BLOOD_MOBILE_BARCODE_QR          (1u << 0)
#define BLOOD_MOBILE_BARCODE_AZTEC       (1u << 1)
#define BLOOD_MOBILE_BARCODE_PDF417      (1u << 2)
#define BLOOD_MOBILE_BARCODE_DATA_MATRIX (1u << 3)
#define BLOOD_MOBILE_BARCODE_CODE128     (1u << 4)
#define BLOOD_MOBILE_BARCODE_EAN13       (1u << 5)
#define BLOOD_MOBILE_BARCODE_UPCE        (1u << 6)

/* Camera facing values matching `ui.mobile.camera.CameraFacing`. */
#define BLOOD_MOBILE_CAM_FACING_BACK  0u
#define BLOOD_MOBILE_CAM_FACING_FRONT 1u

#define BLOOD_MOBILE_CAM_MAX_PAYLOAD_BYTES ((uint64_t)65536u)

/* Queries current camera authorization without prompting. Writes one of
 * `BLOOD_MOBILE_CAM_PERM_*` to `*out_status`.
 */
int32_t blood_mobile_camera_permission_status(uint32_t *out_status);

/* Prompts for camera authorization when undetermined. Writes the resulting
 * `BLOOD_MOBILE_CAM_PERM_*` value to `*out_status`.
 */
int32_t blood_mobile_camera_request_permission(uint32_t *out_status);

/* Presents a one-shot barcode/QR scanner matching `format_mask`.
 * On `BLOOD_MOBILE_CAM_OK`, writes the matched `BLOOD_MOBILE_BARCODE_*` bit to
 * `*out_format`, copies UTF-8 payload bytes into `out_buf[0..out_cap]`, and
 * writes the payload byte count to `*out_len`.
 */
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
);

#ifdef __cplusplus
}
#endif
