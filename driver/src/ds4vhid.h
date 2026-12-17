/*++

Module Name:

    ds4vhid.h

Abstract:

    Private definitions of the DS4Vhid UMDF 2.0 HID minidriver.

Environment:

    User-Mode Driver Framework (UMDF) 2.0

--*/

#pragma once

#include <windows.h>
#include <wdf.h>
#include <hidport.h>   // located in $(DDK_INC_PATH)/wdm: HID descriptor types,
                       // HID_XFER_PACKET, IOCTL_HID_* / IOCTL_UMDF_HID_*

#include "../inc/ds4vhid_protocol.h"

typedef UCHAR HID_REPORT_DESCRIPTOR, *PHID_REPORT_DESCRIPTOR;

DRIVER_INITIALIZE   DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD EvtDeviceAdd;

typedef struct _DEVICE_CONTEXT
{
    WDFDEVICE               Device;
    HID_DEVICE_ATTRIBUTES   HidDeviceAttributes;
    HID_DESCRIPTOR          HidDescriptor;
    PHID_REPORT_DESCRIPTOR  ReportDescriptor;
    BOOLEAN                 IsControl;   // FALSE = virtual DS4 pad, TRUE = sideband device

} DEVICE_CONTEXT, *PDEVICE_CONTEXT;

WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(DEVICE_CONTEXT, GetDeviceContext);

NTSTATUS
QueueCreate(
    _In_  WDFDEVICE         Device,
    _In_  PDEVICE_CONTEXT   DeviceContext,
    _Out_ WDFQUEUE         *Queue
    );

NTSTATUS
RequestCopyFromBuffer(
    _In_  WDFREQUEST        Request,
    _In_  PVOID             SourceBuffer,
    _In_  size_t            NumBytesToCopyFrom
    );

NTSTATUS
RequestGetHidXferPacket_ToReadFromDevice(
    _In_  WDFREQUEST        Request,
    _Out_ HID_XFER_PACKET  *Packet
    );

NTSTATUS
RequestGetHidXferPacket_ToWriteToDevice(
    _In_  WDFREQUEST        Request,
    _Out_ HID_XFER_PACKET  *Packet
    );

// Shared pad state (last input report submitted by the client, last output
// report written by the OS). Guarded by a process-local critical section.
void LockState(void);
void UnlockState(void);

extern UCHAR  g_PadInput[DS4VHID_INPUT_REPORT_SIZE];
extern UCHAR  g_PadOutput[DS4VHID_OUTPUT_REPORT_SIZE];
extern ULONG  g_PadOutputLen;
