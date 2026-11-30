#!/usr/bin/env python3
"""Patch SDL's Android HIDDeviceUSB for wheels.

1. Open HID devices that have no interrupt OUT endpoint. SDL 2.32.10 refuses such a device
   ("Missing required endpoint"). Old wheels like the WingMan Formula Force GP may only have an
   IN endpoint and take force feedback commands as HID SET_REPORT(Output) on the control pipe,
   which is what Linux usbhid does for them.
     open():             only the IN endpoint is required
     sendOutputReport(): without an OUT endpoint, send SET_REPORT(Output, report id 0) instead
   Devices that do have an OUT endpoint (G29, G923, gamepads) take exactly the old paths.
2. Read the HID report descriptor, which SDL2's Android hidapi has no call for. The generic
   wheel driver (SDL_hidapi_wheel.c) asks for a feature report of DESC_LEN bytes; getFeatureReport()
   then sends GET_DESCRIPTOR(Report) to the interface instead of GET_REPORT(Feature). Byte 0 of
   the result stays the report number slot, the descriptor follows. Other lengths are untouched.
"""
import sys

CLS = "Lorg/libsdl/app/HIDDeviceUSB;"
DESC_LEN = 7981  # HW_DESCRIPTOR_REQUEST_LEN in SDL_hidapi_wheel.c
OUT_EP = f"{CLS}->mOutputEndpoint:Landroid/hardware/usb/UsbEndpoint;"

path = sys.argv[1]
s = open(path).read()
if "wheelvr_bulk" in s:
    sys.exit("already patched")


def replace_once(old, new):
    global s
    if s.count(old) != 1:
        sys.exit(f"pattern found {s.count(old)} times:\n{old}")
    s = s.replace(old, new)


# open(): after the IN endpoint check, skip the OUT endpoint check
replace_once(f"""    iget-object v3, p0, {OUT_EP}

    if-nez v3, :cond_4

    goto :goto_2
""", """    # Wheel VR: an interrupt OUT endpoint is optional (see sendOutputReport)
    goto :cond_4
""")

# sendOutputReport(): control pipe fallback
replace_once(""".method public sendOutputReport([B)I
    .locals 4
    .param p1, "report"    # [B
""", f""".method public sendOutputReport([B)I
    .locals 9
    .param p1, "report"    # [B

    # Wheel VR: no interrupt OUT endpoint -> HID SET_REPORT(Output, id 0) on the control pipe
    iget-object v0, p0, {OUT_EP}

    if-nez v0, :wheelvr_bulk

    iget-object v0, p0, {CLS}->mConnection:Landroid/hardware/usb/UsbDeviceConnection;

    const/16 v1, 0x21

    const/16 v2, 0x9

    const/16 v3, 0x200

    iget v4, p0, {CLS}->mInterface:I

    move-object v5, p1

    const/4 v6, 0x0

    array-length v7, p1

    const/16 v8, 0x3e8

    invoke-virtual/range {{v0 .. v8}}, Landroid/hardware/usb/UsbDeviceConnection;->controlTransfer(IIII[BIII)I

    move-result v0

    return v0

    :wheelvr_bulk
""")

# getFeatureReport(): a request of DESC_LEN bytes reads the report descriptor.
# v11 is free here (the "res" local is written by controlTransfer below).
replace_once("""    move v8, v15

    invoke-virtual/range {v1 .. v9}, Landroid/hardware/usb/UsbDeviceConnection;->controlTransfer(IIII[BIII)I
""", f"""    move v8, v15

    # Wheel VR: a {DESC_LEN}-byte request means GET_DESCRIPTOR(HID report descriptor)
    array-length v11, v10

    add-int/lit16 v11, v11, -{DESC_LEN:#x}

    if-nez v11, :wheelvr_feature

    const/16 v2, 0x81

    const/4 v3, 0x6

    const/16 v4, 0x2200

    :wheelvr_feature
    invoke-virtual/range {{v1 .. v9}}, Landroid/hardware/usb/UsbDeviceConnection;->controlTransfer(IIII[BIII)I
""")

open(path, "w").write(s)
print("HIDDeviceUSB: OUT endpoint optional, control pipe fallback for output reports, report descriptor via getFeatureReport")
