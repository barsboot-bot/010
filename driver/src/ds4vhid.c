/*++

Module Name:

    ds4vhid.c

Abstract:

    UMDF 2.0 HID minidriver exposing two root-enumerated devices from one
    driver binary (one UMDF host process, shared state):

      * root\DS4VhidPad - HID minidriver presenting a byte-exact DualShock 4
        USB report descriptor (taken from ViGEmBus, BSD-3-Clause). Input
        reports are pulled by hidclass (IOCTL_HID_READ_REPORT) and answered
        with the last state injected through the control device.

      * root\DS4VhidCtl - vendor HID device whose feature reports carry the
        sideband channel: SetFeature(id 1) injects a pad input report,
        GetFeature(id 2) returns the latest output report (rumble/lightbar)
        written by the OS. Keeping the channel on a second device leaves the
        pad descriptor byte-identical to a real DS4.

    The structure follows Microsoft's vhidmini2 sample (MIT): same queue and
    HID IOCTL handling, same HID_XFER_PACKET unpacking for UMDF.

Environment:

    User-Mode Driver Framework (UMDF) 2.0

--*/

#include <windows.h>
#include <wdf.h>
#include <hidport.h>
#include <string.h>

#include "ds4vhid.h"

//
// ---------------------------------------------------------------------------
// Report descriptors
// ---------------------------------------------------------------------------
//

// DualShock 4 USB HID report descriptor, byte-identical to ViGEmBus'
// Ds4HidReportDescriptor (sys/Ds4Pdo.cpp, BSD-3-Clause). 467 bytes.
//
static HID_REPORT_DESCRIPTOR G_Ds4ReportDescriptor[] =
{
    0x05, 0x01,        // Usage Page (Generic Desktop Ctrls)
    0x09, 0x05,        // Usage (Game Pad)
    0xA1, 0x01,        // Collection (Application)
    0x85, 0x01,        //   Report ID (1)
    0x09, 0x30,        //   Usage (X)
    0x09, 0x31,        //   Usage (Y)
    0x09, 0x32,        //   Usage (Z)
    0x09, 0x35,        //   Usage (Rz)
    0x15, 0x00,        //   Logical Minimum (0)
    0x26, 0xFF, 0x00,  //   Logical Maximum (255)
    0x75, 0x08,        //   Report Size (8)
    0x95, 0x04,        //   Report Count (4)
    0x81, 0x02,        //   Input (Data,Var,Abs)
    0x09, 0x39,        //   Usage (Hat switch)
    0x15, 0x00,        //   Logical Minimum (0)
    0x25, 0x07,        //   Logical Maximum (7)
    0x35, 0x00,        //   Physical Minimum (0)
    0x46, 0x3B, 0x01,  //   Physical Maximum (315)
    0x65, 0x14,        //   Unit (English Rotation)
    0x75, 0x04,        //   Report Size (4)
    0x95, 0x01,        //   Report Count (1)
    0x81, 0x42,        //   Input (Data,Var,Abs,Null State)
    0x65, 0x00,        //   Unit (None)
    0x05, 0x09,        //   Usage Page (Button)
    0x19, 0x01,        //   Usage Minimum (0x01)
    0x29, 0x0E,        //   Usage Maximum (0x0E)
    0x15, 0x00,        //   Logical Minimum (0)
    0x25, 0x01,        //   Logical Maximum (1)
    0x75, 0x01,        //   Report Size (1)
    0x95, 0x0E,        //   Report Count (14)
    0x81, 0x02,        //   Input (Data,Var,Abs)
    0x06, 0x00, 0xFF,  //   Usage Page (Vendor 0xFF00)
    0x09, 0x20,        //   Usage (0x20)
    0x75, 0x06,        //   Report Size (6)
    0x95, 0x01,        //   Report Count (1)
    0x15, 0x00,        //   Logical Minimum (0)
    0x25, 0x7F,        //   Logical Maximum (127)
    0x81, 0x02,        //   Input (Data,Var,Abs)
    0x05, 0x01,        //   Usage Page (Generic Desktop Ctrls)
    0x09, 0x33,        //   Usage (Rx)
    0x09, 0x34,        //   Usage (Ry)
    0x15, 0x00,        //   Logical Minimum (0)
    0x26, 0xFF, 0x00,  //   Logical Maximum (255)
    0x75, 0x08,        //   Report Size (8)
    0x95, 0x02,        //   Report Count (2)
    0x81, 0x02,        //   Input (Data,Var,Abs)
    0x06, 0x00, 0xFF,  //   Usage Page (Vendor 0xFF00)
    0x09, 0x21,        //   Usage (0x21)
    0x95, 0x36,        //   Report Count (54)
    0x81, 0x02,        //   Input (Data,Var,Abs)
    0x85, 0x05,        //   Report ID (5)
    0x09, 0x22,        //   Usage (0x22)
    0x95, 0x1F,        //   Report Count (31)
    0x91, 0x02,        //   Output (Data,Var,Abs)
    0x85, 0x04,        //   Report ID (4)
    0x09, 0x23,        //   Usage (0x23)
    0x95, 0x24,        //   Report Count (36)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0x02,        //   Report ID (2)
    0x09, 0x24,        //   Usage (0x24)
    0x95, 0x24,        //   Report Count (36)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0x08,        //   Report ID (8)
    0x09, 0x25,        //   Usage (0x25)
    0x95, 0x03,        //   Report Count (3)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0x10,        //   Report ID (16)
    0x09, 0x26,        //   Usage (0x26)
    0x95, 0x04,        //   Report Count (4)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0x11,        //   Report ID (17)
    0x09, 0x27,        //   Usage (0x27)
    0x95, 0x02,        //   Report Count (2)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0x12,        //   Report ID (18)
    0x06, 0x02, 0xFF,  //   Usage Page (Vendor 0xFF02)
    0x09, 0x21,        //   Usage (0x21)
    0x95, 0x0F,        //   Report Count (15)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0x13,        //   Report ID (19)
    0x09, 0x22,        //   Usage (0x22)
    0x95, 0x16,        //   Report Count (22)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0x14,        //   Report ID (20)
    0x06, 0x05, 0xFF,  //   Usage Page (Vendor 0xFF05)
    0x09, 0x20,        //   Usage (0x20)
    0x95, 0x10,        //   Report Count (16)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0x15,        //   Report ID (21)
    0x09, 0x21,        //   Usage (0x21)
    0x95, 0x2C,        //   Report Count (44)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x06, 0x80, 0xFF,  //   Usage Page (Vendor 0xFF80)
    0x85, 0x80,        //   Report ID (128)
    0x09, 0x20,        //   Usage (0x20)
    0x95, 0x06,        //   Report Count (6)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0x81,        //   Report ID (129)
    0x09, 0x21,        //   Usage (0x21)
    0x95, 0x06,        //   Report Count (6)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0x82,        //   Report ID (130)
    0x09, 0x22,        //   Usage (0x22)
    0x95, 0x05,        //   Report Count (5)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0x83,        //   Report ID (131)
    0x09, 0x23,        //   Usage (0x23)
    0x95, 0x01,        //   Report Count (1)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0x84,        //   Report ID (132)
    0x09, 0x24,        //   Usage (0x24)
    0x95, 0x04,        //   Report Count (4)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0x85,        //   Report ID (133)
    0x09, 0x25,        //   Usage (0x25)
    0x95, 0x06,        //   Report Count (6)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0x86,        //   Report ID (134)
    0x09, 0x26,        //   Usage (0x26)
    0x95, 0x06,        //   Report Count (6)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0x87,        //   Report ID (135)
    0x09, 0x27,        //   Usage (0x27)
    0x95, 0x23,        //   Report Count (35)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0x88,        //   Report ID (136)
    0x09, 0x28,        //   Usage (0x28)
    0x95, 0x22,        //   Report Count (34)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0x89,        //   Report ID (137)
    0x09, 0x29,        //   Usage (0x29)
    0x95, 0x02,        //   Report Count (2)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0x90,        //   Report ID (144)
    0x09, 0x30,        //   Usage (0x30)
    0x95, 0x05,        //   Report Count (5)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0x91,        //   Report ID (145)
    0x09, 0x31,        //   Usage (0x31)
    0x95, 0x03,        //   Report Count (3)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0x92,        //   Report ID (146)
    0x09, 0x32,        //   Usage (0x32)
    0x95, 0x03,        //   Report Count (3)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0x93,        //   Report ID (147)
    0x09, 0x33,        //   Usage (0x33)
    0x95, 0x0C,        //   Report Count (12)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0xA0,        //   Report ID (160)
    0x09, 0x40,        //   Usage (0x40)
    0x95, 0x06,        //   Report Count (6)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0xA1,        //   Report ID (161)
    0x09, 0x41,        //   Usage (0x41)
    0x95, 0x01,        //   Report Count (1)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0xA2,        //   Report ID (162)
    0x09, 0x42,        //   Usage (0x42)
    0x95, 0x01,        //   Report Count (1)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0xA3,        //   Report ID (163)
    0x09, 0x43,        //   Usage (0x43)
    0x95, 0x30,        //   Report Count (48)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0xA4,        //   Report ID (164)
    0x09, 0x44,        //   Usage (0x44)
    0x95, 0x0D,        //   Report Count (13)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0xA5,        //   Report ID (165)
    0x09, 0x45,        //   Usage (0x45)
    0x95, 0x15,        //   Report Count (21)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0xA6,        //   Report ID (166)
    0x09, 0x46,        //   Usage (0x46)
    0x95, 0x15,        //   Report Count (21)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0xF0,        //   Report ID (240)
    0x09, 0x47,        //   Usage (0x47)
    0x95, 0x3F,        //   Report Count (63)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0xF1,        //   Report ID (241)
    0x09, 0x48,        //   Usage (0x48)
    0x95, 0x3F,        //   Report Count (63)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0xF2,        //   Report ID (242)
    0x09, 0x49,        //   Usage (0x49)
    0x95, 0x0F,        //   Report Count (15)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0xA7,        //   Report ID (167)
    0x09, 0x4A,        //   Usage (0x4A)
    0x95, 0x01,        //   Report Count (1)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0xA8,        //   Report ID (168)
    0x09, 0x4B,        //   Usage (0x4B)
    0x95, 0x01,        //   Report Count (1)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0xA9,        //   Report ID (169)
    0x09, 0x4C,        //   Usage (0x4C)
    0x95, 0x08,        //   Report Count (8)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0xAA,        //   Report ID (170)
    0x09, 0x4E,        //   Usage (0x4E)
    0x95, 0x01,        //   Report Count (1)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0xAB,        //   Report ID (171)
    0x09, 0x4F,        //   Usage (0x4F)
    0x95, 0x39,        //   Report Count (57)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0xAC,        //   Report ID (172)
    0x09, 0x50,        //   Usage (0x50)
    0x95, 0x39,        //   Report Count (57)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0xAD,        //   Report ID (173)
    0x09, 0x51,        //   Usage (0x51)
    0x95, 0x0B,        //   Report Count (11)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0xAE,        //   Report ID (174)
    0x09, 0x52,        //   Usage (0x52)
    0x95, 0x01,        //   Report Count (1)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0xAF,        //   Report ID (175)
    0x09, 0x53,        //   Usage (0x53)
    0x95, 0x02,        //   Report Count (2)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, 0xB0,        //   Report ID (176)
    0x09, 0x54,        //   Usage (0x54)
    0x95, 0x3F,        //   Report Count (63)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0xC0,              // End Collection
};

// Control (sideband) device: vendor collection with two feature reports.
static HID_REPORT_DESCRIPTOR G_CtlReportDescriptor[] =
{
    0x06, 0x00, 0xFF,  // Usage Page (Vendor 0xFF00)
    0x09, 0x01,        // Usage (0x01)
    0xA1, 0x01,        // Collection (Application)
    0x85, DS4VHID_CTL_SUBMIT_ID,  //   Report ID (1): inject pad input report
    0x09, 0x01,        //   Usage (0x01)
    0x15, 0x00,        //   Logical Minimum (0)
    0x26, 0xFF, 0x00,  //   Logical Maximum (255)
    0x75, 0x08,        //   Report Size (8)
    0x95, DS4VHID_CTL_SUBMIT_SIZE, //   Report Count (64)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0x85, DS4VHID_CTL_FETCH_ID,    //   Report ID (2): read latest pad output report
    0x09, 0x02,        //   Usage (0x02)
    0x95, DS4VHID_CTL_FETCH_SIZE,  //   Report Count (32)
    0xB1, 0x02,        //   Feature (Data,Var,Abs)
    0xC0,              // End Collection
};

// HID class descriptors referencing the report descriptors above.
static const HID_DESCRIPTOR G_Ds4HidDescriptor =
{
    0x09,   // bLength
    0x21,   // bDescriptorType (HID)
    0x0100, // bcdHID
    0x00,   // bCountryCode
    0x01,   // bNumDescriptors
    { 0x22, sizeof(G_Ds4ReportDescriptor) }
};

static const HID_DESCRIPTOR G_CtlHidDescriptor =
{
    0x09,
    0x21,
    0x0100,
    0x00,
    0x01,
    { 0x22, sizeof(G_CtlReportDescriptor) }
};

// ---------------------------------------------------------------------------
// Shared pad state
// ---------------------------------------------------------------------------

UCHAR g_PadInput[DS4VHID_INPUT_REPORT_SIZE];
UCHAR g_PadOutput[DS4VHID_OUTPUT_REPORT_SIZE];
ULONG g_PadOutputLen;

static INIT_ONCE      g_InitOnce = INIT_ONCE_STATIC_INIT;
static CRITICAL_SECTION g_Cs;

static BOOL CALLBACK InitStateCallback(PINIT_ONCE InitOnce, PVOID Parameter, PVOID* Context)
{
    UNREFERENCED_PARAMETER(InitOnce);
    UNREFERENCED_PARAMETER(Parameter);
    UNREFERENCED_PARAMETER(Context);

    InitializeCriticalSection(&g_Cs);

    // Idle state: centered sticks, no buttons, neutral hat, plausible battery.
    memset(g_PadInput, 0, sizeof(g_PadInput));
    g_PadInput[0] = DS4VHID_INPUT_REPORT_ID;
    g_PadInput[1] = 0x80;  // X
    g_PadInput[2] = 0x80;  // Y
    g_PadInput[3] = 0x80;  // Z
    g_PadInput[4] = 0x80;  // Rz
    g_PadInput[5] = 0x08;  // hat = neutral (null state), no buttons
    g_PadInput[30] = 0x1A; // battery level (clients reject 0%)

    g_PadOutputLen = 0;
    return TRUE;
}

void LockState(void)
{
    InitOnceExecuteOnce(&g_InitOnce, InitStateCallback, NULL, NULL);
    EnterCriticalSection(&g_Cs);
}

void UnlockState(void)
{
    LeaveCriticalSection(&g_Cs);
}

// ---------------------------------------------------------------------------
// Driver entry points
// ---------------------------------------------------------------------------

NTSTATUS
DriverEntry(
    _In_ PDRIVER_OBJECT  DriverObject,
    _In_ PUNICODE_STRING RegistryPath
    )
{
    WDF_DRIVER_CONFIG config;
    NTSTATUS status;

    InitOnceExecuteOnce(&g_InitOnce, InitStateCallback, NULL, NULL);

    WDF_DRIVER_CONFIG_INIT(&config, EvtDeviceAdd);

    status = WdfDriverCreate(DriverObject,
                             RegistryPath,
                             WDF_NO_OBJECT_ATTRIBUTES,
                             &config,
                             WDF_NO_HANDLE);
    if (!NT_SUCCESS(status)) {
        KdPrint(("DS4Vhid: WdfDriverCreate failed 0x%x\n", status));
        return status;
    }
    return status;
}

// Case-insensitive MULTI-SZ scan for a hardware id (no CRT dependencies).
static ULONG WideLen(const WCHAR* s)
{
    ULONG n = 0;
    while (s[n]) n++;
    return n;
}

static BOOLEAN HardwareIdMatches(PWSTR MultiSz, PCWSTR Needle)
{
    PWSTR p = MultiSz;
    while (p && *p) {
        PCWSTR a = p;
        PCWSTR b = Needle;
        BOOLEAN equal = TRUE;
        while (*a && *b) {
            WCHAR x = *a++;
            WCHAR y = *b++;
            if (x >= L'a' && x <= L'z') x = (WCHAR)(x - 32);
            if (y >= L'a' && y <= L'z') y = (WCHAR)(y - 32);
            if (x != y) { equal = FALSE; break; }
        }
        if (equal && *a == L'\0' && *b == L'\0') return TRUE;
        p += WideLen(p) + 1;
    }
    return FALSE;
}

NTSTATUS
EvtDeviceAdd(
    _In_    WDFDRIVER       Driver,
    _Inout_ PWDFDEVICE_INIT DeviceInit
    )
{
    NTSTATUS status;
    WDF_OBJECT_ATTRIBUTES deviceAttributes;
    WDFDEVICE device;
    PDEVICE_CONTEXT deviceContext;
    BOOLEAN isControl = FALSE;

    UNREFERENCED_PARAMETER(Driver);

    // Both devices are HID minidrivers under hidclass (MsHidUmdf plumbing).
    WdfFdoInitSetFilter(DeviceInit);

    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&deviceAttributes, DEVICE_CONTEXT);
    status = WdfDeviceCreate(&DeviceInit, &deviceAttributes, &device);
    if (!NT_SUCCESS(status)) {
        KdPrint(("DS4Vhid: WdfDeviceCreate failed 0x%x\n", status));
        return status;
    }

    deviceContext = GetDeviceContext(device);
    deviceContext->Device = device;

    // Tell pad and control devices apart by their hardware id (root\DS4VhidCtl).
    {
        WCHAR ids[512];
        ULONG len = 0;
        status = WdfDeviceQueryProperty(device,
                                        DevicePropertyHardwareID,
                                        sizeof(ids),
                                        ids,
                                        &len);
        if (NT_SUCCESS(status)) {
            isControl = HardwareIdMatches(ids, DS4VHID_CTL_HARDWARE_ID);
        } else {
            KdPrint(("DS4Vhid: hardware id query failed 0x%x, assuming pad\n", status));
        }
    }
    deviceContext->IsControl = isControl;

    deviceContext->HidDeviceAttributes.Size = sizeof(HID_DEVICE_ATTRIBUTES);
    if (isControl) {
        deviceContext->HidDeviceAttributes.VendorID = DS4VHID_CTL_VID;
        deviceContext->HidDeviceAttributes.ProductID = DS4VHID_CTL_PID;
        deviceContext->HidDeviceAttributes.VersionNumber = DS4VHID_CTL_VERSION;
        deviceContext->HidDescriptor = G_CtlHidDescriptor;
        deviceContext->ReportDescriptor = G_CtlReportDescriptor;
    } else {
        deviceContext->HidDeviceAttributes.VendorID = DS4VHID_PAD_VID;
        deviceContext->HidDeviceAttributes.ProductID = DS4VHID_PAD_PID;
        deviceContext->HidDeviceAttributes.VersionNumber = DS4VHID_PAD_VERSION;
        deviceContext->HidDescriptor = G_Ds4HidDescriptor;
        deviceContext->ReportDescriptor = G_Ds4ReportDescriptor;
    }

    {
        WDFQUEUE queue;
        status = QueueCreate(device, deviceContext, &queue);
        if (!NT_SUCCESS(status)) {
            return status;
        }
    }

    return STATUS_SUCCESS;
}

// ---------------------------------------------------------------------------
// Queue and request helpers (pattern from vhidmini2)
// ---------------------------------------------------------------------------

static VOID EvtIoDeviceControl(
    _In_ WDFQUEUE  Queue,
    _In_ WDFREQUEST Request,
    _In_ size_t    OutputBufferLength,
    _In_ size_t    InputBufferLength,
    _In_ ULONG     IoControlCode
    );

NTSTATUS
QueueCreate(
    _In_  WDFDEVICE       Device,
    _In_  PDEVICE_CONTEXT DeviceContext,
    _Out_ WDFQUEUE       *Queue
    )
{
    NTSTATUS status;
    WDF_IO_QUEUE_CONFIG queueConfig;

    UNREFERENCED_PARAMETER(DeviceContext);

    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&queueConfig, WdfIoQueueDispatchParallel);
    // HIDclass uses INTERNAL_IOCTL which UMDF cannot deliver; mshidumdf.sys
    // rewrites those to DEVICE_CONTROL - handled here (as in vhidmini2).
    queueConfig.EvtIoDeviceControl = EvtIoDeviceControl;

    status = WdfIoQueueCreate(Device, &queueConfig, WDF_NO_OBJECT_ATTRIBUTES, Queue);
    if (!NT_SUCCESS(status)) {
        KdPrint(("DS4Vhid: WdfIoQueueCreate failed 0x%x\n", status));
    }
    return status;
}

NTSTATUS
RequestCopyFromBuffer(
    _In_ WDFREQUEST Request,
    _In_ PVOID SourceBuffer,
    _In_ size_t NumBytesToCopyFrom
    )
{
    NTSTATUS status;
    WDFMEMORY memory;
    size_t outputBufferLength;

    status = WdfRequestRetrieveOutputMemory(Request, &memory);
    if (!NT_SUCCESS(status)) return status;

    WdfMemoryGetBuffer(memory, &outputBufferLength);
    if (outputBufferLength < NumBytesToCopyFrom) {
        return STATUS_INVALID_BUFFER_SIZE;
    }

    status = WdfMemoryCopyFromBuffer(memory, 0, SourceBuffer, NumBytesToCopyFrom);
    if (!NT_SUCCESS(status)) return status;

    WdfRequestSetInformation(Request, NumBytesToCopyFrom);
    return status;
}

NTSTATUS
RequestGetHidXferPacket_ToReadFromDevice(
    _In_  WDFREQUEST       Request,
    _Out_ HID_XFER_PACKET *Packet
    )
{
    // Report id: input buffer (one byte). Report buffer: output buffer.
    NTSTATUS status;
    WDFMEMORY inputMemory;
    WDFMEMORY outputMemory;
    size_t inputBufferLength;
    size_t outputBufferLength;
    PVOID inputBuffer;
    PVOID outputBuffer;

    status = WdfRequestRetrieveInputMemory(Request, &inputMemory);
    if (!NT_SUCCESS(status)) return status;
    inputBuffer = WdfMemoryGetBuffer(inputMemory, &inputBufferLength);
    if (inputBufferLength < sizeof(UCHAR)) return STATUS_INVALID_BUFFER_SIZE;

    Packet->reportId = *(PUCHAR)inputBuffer;

    status = WdfRequestRetrieveOutputMemory(Request, &outputMemory);
    if (!NT_SUCCESS(status)) return status;
    outputBuffer = WdfMemoryGetBuffer(outputMemory, &outputBufferLength);

    Packet->reportBuffer = (PUCHAR)outputBuffer;
    Packet->reportBufferLen = (ULONG)outputBufferLength;
    return status;
}

NTSTATUS
RequestGetHidXferPacket_ToWriteToDevice(
    _In_  WDFREQUEST       Request,
    _Out_ HID_XFER_PACKET *Packet
    )
{
    // Report id rides in the output buffer length (mshidumdf convention),
    // report buffer: input buffer (starts with the report id byte).
    NTSTATUS status;
    WDFMEMORY inputMemory;
    WDFMEMORY outputMemory;
    size_t inputBufferLength;
    size_t outputBufferLength;
    PVOID inputBuffer;

    status = WdfRequestRetrieveOutputMemory(Request, &outputMemory);
    if (!NT_SUCCESS(status)) return status;
    WdfMemoryGetBuffer(outputMemory, &outputBufferLength);
    Packet->reportId = (UCHAR)outputBufferLength;

    status = WdfRequestRetrieveInputMemory(Request, &inputMemory);
    if (!NT_SUCCESS(status)) return status;
    inputBuffer = WdfMemoryGetBuffer(inputMemory, &inputBufferLength);

    Packet->reportBuffer = (PUCHAR)inputBuffer;
    Packet->reportBufferLen = (ULONG)inputBufferLength;
    return status;
}

// ---------------------------------------------------------------------------
// Pad handlers
// ---------------------------------------------------------------------------

static NTSTATUS PadGetFeature(WDFREQUEST Request)
{
    NTSTATUS status;
    HID_XFER_PACKET packet;
    ULONG i;

    status = RequestGetHidXferPacket_ToReadFromDevice(Request, &packet);
    if (!NT_SUCCESS(status)) return status;
    if (packet.reportBufferLen < 2) return STATUS_INVALID_BUFFER_SIZE;

    // hidclass pre-fills reportBuffer[0] with the report id; write it anyway.
    packet.reportBuffer[0] = packet.reportId;
    for (i = 1; i < packet.reportBufferLen; i++) {
        packet.reportBuffer[i] = 0;
    }

    // Feature 0xA3 = firmware info; clients (e.g. DS4-aware games) check that
    // the LE16 version at offset 0x23 is greater than 0x30FF.
    if (packet.reportId == 0xA3 && packet.reportBufferLen > 36) {
        packet.reportBuffer[35] = 0x00;
        packet.reportBuffer[36] = 0x31; // 0x3100
    }

    WdfRequestSetInformation(Request, packet.reportBufferLen);
    return STATUS_SUCCESS;
}

static NTSTATUS PadSetFeature(WDFREQUEST Request)
{
    NTSTATUS status;
    HID_XFER_PACKET packet;

    // Calibration/firmware writes from clients: accept and ignore.
    status = RequestGetHidXferPacket_ToWriteToDevice(Request, &packet);
    if (!NT_SUCCESS(status)) return status;

    WdfRequestSetInformation(Request, packet.reportBufferLen);
    return STATUS_SUCCESS;
}

static NTSTATUS PadStoreOutput(WDFREQUEST Request)
{
    NTSTATUS status;
    HID_XFER_PACKET packet;
    ULONG len;

    status = RequestGetHidXferPacket_ToWriteToDevice(Request, &packet);
    if (!NT_SUCCESS(status)) return status;
    if (packet.reportBufferLen == 0) return STATUS_INVALID_BUFFER_SIZE;

    len = packet.reportBufferLen;
    if (len > sizeof(g_PadOutput)) len = sizeof(g_PadOutput);

    LockState();
    memcpy(g_PadOutput, packet.reportBuffer, len);
    g_PadOutputLen = len;
    UnlockState();

    WdfRequestSetInformation(Request, packet.reportBufferLen);
    return STATUS_SUCCESS;
}

static NTSTATUS PadGetInputReport(WDFREQUEST Request)
{
    NTSTATUS status;
    HID_XFER_PACKET packet;

    status = RequestGetHidXferPacket_ToReadFromDevice(Request, &packet);
    if (!NT_SUCCESS(status)) return status;
    if (packet.reportBufferLen < DS4VHID_INPUT_REPORT_SIZE) {
        return STATUS_INVALID_BUFFER_SIZE;
    }

    LockState();
    memcpy(packet.reportBuffer, g_PadInput, DS4VHID_INPUT_REPORT_SIZE);
    UnlockState();
    packet.reportBuffer[0] = (UCHAR)(packet.reportId ? packet.reportId : DS4VHID_INPUT_REPORT_ID);

    WdfRequestSetInformation(Request, DS4VHID_INPUT_REPORT_SIZE);
    return STATUS_SUCCESS;
}

// ---------------------------------------------------------------------------
// Control (sideband) handlers
// ---------------------------------------------------------------------------

static NTSTATUS CtlGetFeature(WDFREQUEST Request)
{
    NTSTATUS status;
    HID_XFER_PACKET packet;
    ULONG i;

    status = RequestGetHidXferPacket_ToReadFromDevice(Request, &packet);
    if (!NT_SUCCESS(status)) return status;
    if (packet.reportBufferLen < 2) return STATUS_INVALID_BUFFER_SIZE;

    packet.reportBuffer[0] = packet.reportId;
    for (i = 1; i < packet.reportBufferLen; i++) {
        packet.reportBuffer[i] = 0;
    }

    if (packet.reportId == DS4VHID_CTL_FETCH_ID) {
        ULONG n = packet.reportBufferLen - 1;
        if (n > sizeof(g_PadOutput)) n = sizeof(g_PadOutput);
        LockState();
        memcpy(packet.reportBuffer + 1, g_PadOutput, n);
        UnlockState();
        WdfRequestSetInformation(Request, packet.reportBufferLen);
        return STATUS_SUCCESS;
    }

    return STATUS_INVALID_PARAMETER;
}

static NTSTATUS CtlSetFeature(WDFREQUEST Request)
{
    NTSTATUS status;
    HID_XFER_PACKET packet;

    status = RequestGetHidXferPacket_ToWriteToDevice(Request, &packet);
    if (!NT_SUCCESS(status)) return status;

    if (packet.reportId == DS4VHID_CTL_SUBMIT_ID) {
        // User buffer layout: [report id][payload...]. Payload is the full
        // 64-byte pad input report.
        ULONG payloadLen;
        if (packet.reportBufferLen < 1) return STATUS_INVALID_BUFFER_SIZE;
        payloadLen = packet.reportBufferLen - 1;
        if (payloadLen < DS4VHID_INPUT_REPORT_SIZE) return STATUS_INVALID_BUFFER_SIZE;
        if (packet.reportBuffer[0] != DS4VHID_CTL_SUBMIT_ID) return STATUS_INVALID_PARAMETER;

        LockState();
        memcpy(g_PadInput, packet.reportBuffer + 1, DS4VHID_INPUT_REPORT_SIZE);
        UnlockState();

        WdfRequestSetInformation(Request, packet.reportBufferLen);
        return STATUS_SUCCESS;
    }

    return STATUS_INVALID_PARAMETER;
}

// ---------------------------------------------------------------------------
// HID IOCTL dispatcher (both devices)
// ---------------------------------------------------------------------------

static VOID EvtIoDeviceControl(
    _In_ WDFQUEUE  Queue,
    _In_ WDFREQUEST Request,
    _In_ size_t    OutputBufferLength,
    _In_ size_t    InputBufferLength,
    _In_ ULONG     IoControlCode
    )
{
    NTSTATUS status = STATUS_NOT_IMPLEMENTED;
    WDFDEVICE device = WdfIoQueueGetDevice(Queue);
    PDEVICE_CONTEXT deviceContext = GetDeviceContext(device);

    UNREFERENCED_PARAMETER(OutputBufferLength);
    UNREFERENCED_PARAMETER(InputBufferLength);

    switch (IoControlCode)
    {
    case IOCTL_HID_GET_DEVICE_DESCRIPTOR:
        status = RequestCopyFromBuffer(Request,
                                       (PVOID)&deviceContext->HidDescriptor,
                                       deviceContext->HidDescriptor.bLength);
        break;

    case IOCTL_HID_GET_DEVICE_ATTRIBUTES:
        status = RequestCopyFromBuffer(Request,
                                       &deviceContext->HidDeviceAttributes,
                                       sizeof(HID_DEVICE_ATTRIBUTES));
        break;

    case IOCTL_HID_GET_REPORT_DESCRIPTOR:
        status = RequestCopyFromBuffer(Request,
                                       deviceContext->ReportDescriptor,
                                       deviceContext->HidDescriptor.DescriptorList[0].wReportLength);
        break;

    case IOCTL_HID_READ_REPORT:
        if (deviceContext->IsControl) {
            status = STATUS_NOT_IMPLEMENTED;
            break;
        }
        // Pull model: every read returns the latest injected state.
        LockState();
        status = RequestCopyFromBuffer(Request, g_PadInput, sizeof(g_PadInput));
        UnlockState();
        break;

    case IOCTL_HID_WRITE_REPORT:
        if (deviceContext->IsControl) {
            status = STATUS_NOT_IMPLEMENTED;
            break;
        }
        status = PadStoreOutput(Request);
        break;

    case IOCTL_UMDF_HID_GET_FEATURE:
    case IOCTL_HID_GET_FEATURE:
        status = deviceContext->IsControl ? CtlGetFeature(Request)
                                          : PadGetFeature(Request);
        break;

    case IOCTL_UMDF_HID_SET_FEATURE:
    case IOCTL_HID_SET_FEATURE:
        status = deviceContext->IsControl ? CtlSetFeature(Request)
                                          : PadSetFeature(Request);
        break;

    case IOCTL_UMDF_HID_GET_INPUT_REPORT:
    case IOCTL_HID_GET_INPUT_REPORT:
        if (deviceContext->IsControl) {
            status = STATUS_NOT_IMPLEMENTED;
            break;
        }
        status = PadGetInputReport(Request);
        break;

    case IOCTL_UMDF_HID_SET_OUTPUT_REPORT:
    case IOCTL_HID_SET_OUTPUT_REPORT:
        if (deviceContext->IsControl) {
            status = STATUS_NOT_IMPLEMENTED;
            break;
        }
        status = PadStoreOutput(Request);
        break;

    default:
        // Strings, idle notification, activate/deactivate: not implemented
        // (hidclass tolerates this; clients see empty strings).
        status = STATUS_NOT_IMPLEMENTED;
        break;
    }

    WdfRequestComplete(Request, status);
}
