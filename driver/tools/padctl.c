// padctl.c - test client for the DS4Vhid virtual gamepad driver.
//
// Opens the sideband control device (VID 0x1209/PID 0x0001), injects a
// moving test pattern into the virtual DualShock 4 and prints the output
// reports (rumble/lightbar) that clients write back. Open joy.cpl while it
// runs to watch the axes move.
//
// Build (from driver\, after vcvars64):
//   cl /nologo /O2 /W3 /Iinc tools\padctl.c /Fe:dist\padctl.exe ^
//      /link hid.lib setupapi.lib

#include <windows.h>
#include <hidsdi.h>
#include <setupapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include <conio.h>

#include "ds4vhid_protocol.h"

// Finds an open HID interface with the given VID/PID and returns a handle
// opened for read+write (invalid handle when not found).
static HANDLE OpenHidByVidPid(USHORT vid, USHORT pid)
{
    GUID guid;
    HDEVINFO set;
    SP_DEVICE_INTERFACE_DATA ifdata;
    DWORD index;
    HANDLE result = INVALID_HANDLE_VALUE;

    HidD_GetHidGuid(&guid);
    set = SetupDiGetClassDevsA(&guid, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    if (set == INVALID_HANDLE_VALUE) return INVALID_HANDLE_VALUE;

    ifdata.cbSize = sizeof(ifdata);
    for (index = 0; SetupDiEnumDeviceInterfaces(set, NULL, &guid, index, &ifdata); index++) {
        DWORD need = 0;
        SP_DEVICE_INTERFACE_DETAIL_A* detail;

        SetupDiGetDeviceInterfaceDetailA(set, &ifdata, NULL, 0, &need, NULL);
        if (need == 0) continue;
        detail = (SP_DEVICE_INTERFACE_DETAIL_A*)malloc(need);
        if (!detail) break;
        detail->cbSize = sizeof(*detail);

        if (SetupDiGetDeviceInterfaceDetailA(set, &ifdata, detail, need, NULL, NULL)) {
            HANDLE h = CreateFileA(detail->DevicePath,
                                   GENERIC_READ | GENERIC_WRITE,
                                   FILE_SHARE_READ | FILE_SHARE_WRITE,
                                   NULL, OPEN_EXISTING, 0, NULL);
            if (h != INVALID_HANDLE_VALUE) {
                HIDD_ATTRIBUTES attrs;
                attrs.Size = sizeof(attrs);
                if (HidD_GetAttributes(h, &attrs) &&
                    attrs.VendorID == vid && attrs.ProductID == pid) {
                    free(detail);
                    SetupDiDestroyDeviceInfoList(set);
                    return h;
                }
                CloseHandle(h);
            }
        }
        free(detail);
    }

    SetupDiDestroyDeviceInfoList(set);
    return result;
}

// DS4 USB input report (id 0x01): circling sticks, blinking CROSS,
// sawtooth triggers, rolling counter.
static void BuildPattern(UCHAR* r, double t, ULONG counter)
{
    UCHAR l2 = (UCHAR)((counter * 4) & 0xFF);
    memset(r, 0, DS4VHID_INPUT_REPORT_SIZE);
    r[0] = DS4VHID_INPUT_REPORT_ID;
    r[1] = (UCHAR)(128.0 + 100.0 * cos(t));
    r[2] = (UCHAR)(128.0 + 100.0 * sin(t));
    r[3] = (UCHAR)(128.0 + 100.0 * cos(t * 0.7));
    r[4] = (UCHAR)(128.0 + 100.0 * sin(t * 0.7));
    r[5] = (UCHAR)(0x08 | (((counter / 15) % 2) ? 0x20 : 0)); // hat neutral, CROSS blinks
    r[6] = 0x00;
    r[7] = (UCHAR)((counter & 0x3F) << 2);                    // packet counter
    r[8] = l2;                                                 // L2
    r[9] = (UCHAR)(255 - l2);                                  // R2
    r[30] = 0x1A;                                              // battery
}

int main(void)
{
    HANDLE hctl;
    HANDLE hpad;
    UCHAR submit[1 + DS4VHID_CTL_SUBMIT_SIZE];
    UCHAR fetch[1 + DS4VHID_CTL_FETCH_SIZE];
    UCHAR lastOut[1 + DS4VHID_CTL_FETCH_SIZE];
    UCHAR pattern[DS4VHID_INPUT_REPORT_SIZE];
    ULONG counter = 0;
    double t = 0.0;
    DWORD lastFetch = 0;

    printf("DS4Vhid padctl - virtual DualShock 4 test tool\n");
    printf("---------------------------------------------\n");

    hctl = OpenHidByVidPid(DS4VHID_CTL_VID, DS4VHID_CTL_PID);
    if (hctl == INVALID_HANDLE_VALUE) {
        printf("ERROR: control device %04X:%04X not found.\n",
               DS4VHID_CTL_VID, DS4VHID_CTL_PID);
        printf("Install the driver first (see driver\\README.md):\n");
        printf("  devcon install ds4vhid.inx root\\DS4VhidPad\n");
        printf("  devcon install ds4vhid.inx root\\DS4VhidCtl\n");
        return 1;
    }
    printf("control device  : found\n");

    hpad = OpenHidByVidPid(DS4VHID_PAD_VID, DS4VHID_PAD_PID);
    if (hpad != INVALID_HANDLE_VALUE) {
        UCHAR input[DS4VHID_INPUT_REPORT_SIZE];
        printf("virtual DS4 pad : found (%04X:%04X)\n",
               DS4VHID_PAD_VID, DS4VHID_PAD_PID);
        memset(input, 0, sizeof(input));
        input[0] = DS4VHID_INPUT_REPORT_ID;
        if (HidD_GetInputReport(hpad, input, sizeof(input))) {
            printf("current input   : X=%u Y=%u Z=%u Rz=%u buttons0=0x%02X\n",
                   input[1], input[2], input[3], input[4], input[6]);
        }
        CloseHandle(hpad);
    } else {
        printf("virtual DS4 pad : NOT FOUND - only the control device is present.\n");
        printf("  (install root\\DS4VhidPad too)\n");
    }

    printf("\nInjecting a test pattern (circling sticks, blinking CROSS).\n");
    printf("Open joy.cpl -> \"DS4Vhid Virtual DualShock 4\" to watch it.\n");
    printf("Rumble/lightbar written by clients is printed below. Press any key to quit.\n\n");

    memset(lastOut, 0, sizeof(lastOut));

    for (;;) {
        BuildPattern(pattern, t, counter);

        memset(submit, 0, sizeof(submit));
        submit[0] = DS4VHID_CTL_SUBMIT_ID;
        memcpy(submit + 1, pattern, DS4VHID_INPUT_REPORT_SIZE);
        if (!HidD_SetFeature(hctl, submit, sizeof(submit))) {
            // Fall back to the size reported by HID caps.
            PHIDP_PREPARSED_DATA prep = NULL;
            HIDP_CAPS caps;
            if (HidD_GetPreparsedData(hctl, &prep) &&
                HidP_GetCaps(prep, &caps) == HIDP_STATUS_SUCCESS) {
                UCHAR big[256];
                memset(big, 0, sizeof(big));
                big[0] = DS4VHID_CTL_SUBMIT_ID;
                memcpy(big + 1, pattern, DS4VHID_INPUT_REPORT_SIZE);
                HidD_SetFeature(hctl, big, caps.FeatureReportByteLength);
            }
            if (prep) HidD_FreePreparsedData(prep);
        }

        if (GetTickCount() - lastFetch > 500) {
            UCHAR out[1 + DS4VHID_CTL_FETCH_SIZE];
            BOOL ok;
            memset(out, 0, sizeof(out));
            out[0] = DS4VHID_CTL_FETCH_ID;
            ok = HidD_GetFeature(hctl, out, sizeof(out));
            if (!ok) {
                // Fall back to the size reported by HID caps.
                PHIDP_PREPARSED_DATA prep = NULL;
                HIDP_CAPS caps;
                if (HidD_GetPreparsedData(hctl, &prep) &&
                    HidP_GetCaps(prep, &caps) == HIDP_STATUS_SUCCESS) {
                    UCHAR big[256];
                    memset(big, 0, sizeof(big));
                    big[0] = DS4VHID_CTL_FETCH_ID;
                    ok = HidD_GetFeature(hctl, big, caps.FeatureReportByteLength);
                    if (ok) memcpy(out, big, sizeof(out) < caps.FeatureReportByteLength ?
                                   sizeof(out) : caps.FeatureReportByteLength);
                }
                if (prep) HidD_FreePreparsedData(prep);
            }
            if (ok && memcmp(out + 1, lastOut + 1, DS4VHID_CTL_FETCH_SIZE) != 0) {
                memcpy(lastOut, out, sizeof(out));
                printf("output report   : motorL=%u motorR=%u LED=(%u,%u,%u)\n",
                       out[1], out[2], out[3], out[4], out[5]);
            }
            lastFetch = GetTickCount();
        }

        counter++;
        t += 0.05;
        Sleep(16);
        if (_kbhit()) {
            _getch();
            break;
        }
    }

    CloseHandle(hctl);
    printf("\nBye.\n");
    return 0;
}
