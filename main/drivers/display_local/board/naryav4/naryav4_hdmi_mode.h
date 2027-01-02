// The HDMI mode of the NARYA v4: one table for the P4's DPI side, the
// LT8912B's side and the size of the frame buffer.
//
// FMRB_HDMI_MODE in the environment of the build picks it (main/CMakeLists.txt):
//   0 (default) 1280x720 at 64.6Hz, CEA 720p porches
//   1           1280x720 at 60Hz, longer blanking
//   2           1280x800 at 60Hz, for panels of that size
// 1 and 2 are trials (doc/naryav4/plan.md, P8) and also log what the bridge
// measures. The pixel clock is 80MHz in all three: the P4 divides it exactly,
// which the bridge needs (see lgfx_naryav4.hpp).
#pragma once

#ifndef FMRB_HDMI_MODE
#define FMRB_HDMI_MODE 0
#endif

#define NARYAV4_HDMI_PCLK_MHZ   80
#define NARYAV4_HDMI_W          1280

#if FMRB_HDMI_MODE == 0
#define NARYAV4_HDMI_H          720
#define NARYAV4_HDMI_HFP        110
#define NARYAV4_HDMI_HS         40
#define NARYAV4_HDMI_HBP        220
#define NARYAV4_HDMI_VFP        5
#define NARYAV4_HDMI_VS         5
#define NARYAV4_HDMI_VBP        20
#define NARYAV4_HDMI_VIC        4
#define NARYAV4_HDMI_ASPECT     2   /* 16:9 */
#elif FMRB_HDMI_MODE == 1
#define NARYAV4_HDMI_H          720
#define NARYAV4_HDMI_HFP        150
#define NARYAV4_HDMI_HS         40
#define NARYAV4_HDMI_HBP        250
#define NARYAV4_HDMI_VFP        5
#define NARYAV4_HDMI_VS         5
#define NARYAV4_HDMI_VBP        45
#define NARYAV4_HDMI_VIC        4
#define NARYAV4_HDMI_ASPECT     2   /* 16:9 */
#elif FMRB_HDMI_MODE == 2
#define NARYAV4_HDMI_H          800
#define NARYAV4_HDMI_HFP        80
#define NARYAV4_HDMI_HS         40
#define NARYAV4_HDMI_HBP        220
#define NARYAV4_HDMI_VFP        3
#define NARYAV4_HDMI_VS         6
#define NARYAV4_HDMI_VBP        14
#define NARYAV4_HDMI_VIC        0   /* CEA has no number for it */
#define NARYAV4_HDMI_ASPECT     0   /* nor the info frame a 16:10 */
#else
#error "FMRB_HDMI_MODE is 0, 1 or 2"
#endif

#define NARYAV4_HDMI_HTOTAL (NARYAV4_HDMI_W + NARYAV4_HDMI_HFP + NARYAV4_HDMI_HS + NARYAV4_HDMI_HBP)
#define NARYAV4_HDMI_VTOTAL (NARYAV4_HDMI_H + NARYAV4_HDMI_VFP + NARYAV4_HDMI_VS + NARYAV4_HDMI_VBP)
