#ifndef UVC_H
#define UVC_H

#include <stdint.h>

/*
 * USB Video Class: the codes, descriptors and the probe/commit control that
 * the plugin uses, and no others. Written from the USB-IF's "Universal
 * Serial Bus Device Class Definition for Video Devices", revision 1.1, and
 * its "Uncompressed Payload" (the section numbers below), with the names
 * the standard gives the fields.
 */

/* ---- Codes (class specification, appendix A) ---- */

/* A.2, A.3: the interfaces' subclass and protocol */
#define UVC_SC_VIDEOCONTROL			0x01
#define UVC_SC_VIDEOSTREAMING			0x02
#define UVC_SC_VIDEO_INTERFACE_COLLECTION	0x03
#define UVC_PC_PROTOCOL_UNDEFINED		0x00

/* A.5, A.6: descriptor subtypes, on the control and streaming interfaces */
#define UVC_VC_HEADER				0x01
#define UVC_VC_INPUT_TERMINAL			0x02
#define UVC_VC_OUTPUT_TERMINAL			0x03
#define UVC_VS_INPUT_HEADER			0x01
#define UVC_VS_FORMAT_UNCOMPRESSED		0x04
#define UVC_VS_FRAME_UNCOMPRESSED		0x05
#define UVC_VS_COLORFORMAT			0x0d

/* A.8: requests */
#define UVC_SET_CUR				0x01
#define UVC_GET_CUR				0x81
#define UVC_GET_MIN				0x82
#define UVC_GET_MAX				0x83
#define UVC_GET_LEN				0x85
#define UVC_GET_INFO				0x86
#define UVC_GET_DEF				0x87

/* A.9.7: the streaming interface's controls */
#define UVC_VS_PROBE_CONTROL			0x01
#define UVC_VS_COMMIT_CONTROL			0x02

/* B.1, B.2: terminal types */
#define UVC_TT_STREAMING			0x0101
#define UVC_ITT_VENDOR_SPECIFIC			0x0200

/* 2.4.3.3: a payload header's flags */
#define UVC_STREAM_FID				(1 << 0)	/* changes with each frame */
#define UVC_STREAM_EOF				(1 << 1)	/* the frame's last payload */
#define UVC_STREAM_EOH				(1 << 7)	/* the header ends here */

/* NV12's GUID: its FourCC, then the tail every FourCC format shares. */
#define UVC_GUID_FORMAT_NV12 \
	{'N', 'V', '1', '2', 0x00, 0x00, 0x10, 0x00, \
	 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71}

/* ---- USB's own, for a device with several functions ---- */

#define USB_DEVICE_CLASS_MISCELLANEOUS		0xef
#define USB_DT_INTERFACE_ASSOCIATION		0x0b
#define USB_DT_INTERFACE_ASSOCIATION_SIZE	8

/* ---- Descriptors ---- */

#define UVC_PACKED __attribute__((packed))

/* 3.7.2, for one streaming interface */
struct uvc_control_header {
	uint8_t  bLength;
	uint8_t  bDescriptorType;
	uint8_t  bDescriptorSubType;
	uint16_t bcdUVC;
	uint16_t wTotalLength;
	uint32_t dwClockFrequency;
	uint8_t  bInCollection;
	uint8_t  baInterfaceNr[1];
} UVC_PACKED;

/* 3.7.2.1 */
struct uvc_input_terminal {
	uint8_t  bLength;
	uint8_t  bDescriptorType;
	uint8_t  bDescriptorSubType;
	uint8_t  bTerminalID;
	uint16_t wTerminalType;
	uint8_t  bAssocTerminal;
	uint8_t  iTerminal;
} UVC_PACKED;

/* 3.7.2.2 */
struct uvc_output_terminal {
	uint8_t  bLength;
	uint8_t  bDescriptorType;
	uint8_t  bDescriptorSubType;
	uint8_t  bTerminalID;
	uint16_t wTerminalType;
	uint8_t  bAssocTerminal;
	uint8_t  bSourceID;
	uint8_t  iTerminal;
} UVC_PACKED;

/* 3.9.2.1, for one format with one byte of controls */
struct uvc_input_header {
	uint8_t  bLength;
	uint8_t  bDescriptorType;
	uint8_t  bDescriptorSubType;
	uint8_t  bNumFormats;
	uint16_t wTotalLength;
	uint8_t  bEndpointAddress;
	uint8_t  bmInfo;
	uint8_t  bTerminalLink;
	uint8_t  bStillCaptureMethod;
	uint8_t  bTriggerSupport;
	uint8_t  bTriggerUsage;
	uint8_t  bControlSize;
	uint8_t  bmaControls[1][1];
} UVC_PACKED;

/* Uncompressed Payload, 3.1.1 */
struct uvc_format_uncompressed {
	uint8_t  bLength;
	uint8_t  bDescriptorType;
	uint8_t  bDescriptorSubType;
	uint8_t  bFormatIndex;
	uint8_t  bNumFrameDescriptors;
	uint8_t  guidFormat[16];
	uint8_t  bBitsPerPixel;
	uint8_t  bDefaultFrameIndex;
	uint8_t  bAspectRatioX;
	uint8_t  bAspectRatioY;
	uint8_t  bmInterfaceFlags;
	uint8_t  bCopyProtect;
} UVC_PACKED;

/* Uncompressed Payload, 3.1.2, for two frame rates */
struct uvc_frame_uncompressed {
	uint8_t  bLength;
	uint8_t  bDescriptorType;
	uint8_t  bDescriptorSubType;
	uint8_t  bFrameIndex;
	uint8_t  bmCapabilities;
	uint16_t wWidth;
	uint16_t wHeight;
	uint32_t dwMinBitRate;
	uint32_t dwMaxBitRate;
	uint32_t dwMaxVideoFrameBufferSize;
	uint32_t dwDefaultFrameInterval;
	uint8_t  bFrameIntervalType;
	uint32_t dwFrameInterval[2];
} UVC_PACKED;

/* 3.9.2.6 */
struct uvc_color_matching {
	uint8_t  bLength;
	uint8_t  bDescriptorType;
	uint8_t  bDescriptorSubType;
	uint8_t  bColorPrimaries;
	uint8_t  bTransferCharacteristics;
	uint8_t  bMatrixCoefficients;
} UVC_PACKED;

/* ---- 4.3.1.1: the probe and commit controls ---- */

struct uvc_streaming_control {
	uint16_t bmHint;
	uint8_t  bFormatIndex;
	uint8_t  bFrameIndex;
	uint32_t dwFrameInterval;	/* 100 ns units */
	uint16_t wKeyFrameRate;
	uint16_t wPFrameRate;
	uint16_t wCompQuality;
	uint16_t wCompWindowSize;
	uint16_t wDelay;
	uint32_t dwMaxVideoFrameSize;
	uint32_t dwMaxPayloadTransferSize;
	uint32_t dwClockFrequency;
	uint8_t  bmFramingInfo;
	uint8_t  bPreferedVersion;
	uint8_t  bMinVersion;
	uint8_t  bMaxVersion;
} UVC_PACKED;

#endif
