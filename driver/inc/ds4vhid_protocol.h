// DS4Vhid - virtual gamepad protocol shared between the driver and user-mode
// tools (tools\padctl.c). ASCII only: included from driver and app code.
#pragma once

// The virtual pad impersonates a wired DualShock 4 v2 (Sony VID/PID, bcdDevice
// 0x0100) so Windows, Steam and games treat it as a genuine controller.
#define DS4VHID_PAD_VID              0x054C
#define DS4VHID_PAD_PID              0x09CC
#define DS4VHID_PAD_VERSION          0x0100

// Control device: a vendor HID device whose feature reports form the sideband
// channel. Its own VID/PID keeps it distinguishable from the pad.
#define DS4VHID_CTL_VID              0x1209
#define DS4VHID_CTL_PID              0x0001
#define DS4VHID_CTL_VERSION          0x0001

// Sideband: SetFeature(report id 1) injects a pad input report.
//   HidD_SetFeature buffer = [0x01][DS4VHID_INPUT_REPORT_SIZE bytes]
#define DS4VHID_CTL_SUBMIT_ID        0x01
#define DS4VHID_CTL_SUBMIT_SIZE      64   // payload = full pad input report (id included)

// Sideband: GetFeature(report id 2) returns the latest output report
// (rumble + lightbar) written by the OS/clients to the pad.
//   HidD_GetFeature buffer = [0x02][DS4VHID_CTL_FETCH_SIZE bytes]
#define DS4VHID_CTL_FETCH_ID         0x02
#define DS4VHID_CTL_FETCH_SIZE       32   // payload = full DS4 output report (0x05 + 31)

// DualShock 4 USB input report: report id 0x01, 64 bytes total.
#define DS4VHID_INPUT_REPORT_ID      0x01
#define DS4VHID_INPUT_REPORT_SIZE    64

// DualShock 4 USB output report: report id 0x05, 32 bytes total.
#define DS4VHID_OUTPUT_REPORT_ID     0x05
#define DS4VHID_OUTPUT_REPORT_SIZE   32

// Hardware IDs of the two root-enumerated devices (see ds4vhid.inx).
#define DS4VHID_PAD_HARDWARE_ID      L"ROOT\\DS4VhidPad"
#define DS4VHID_CTL_HARDWARE_ID      L"ROOT\\DS4VhidCtl"
