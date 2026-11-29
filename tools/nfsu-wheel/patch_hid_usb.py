#!/usr/bin/env python3
"""Let SDL's Android HIDDeviceUSB open HID devices that have no interrupt OUT endpoint.

SDL 2.32.10 refuses such a device ("Missing required endpoint"). Old wheels like the WingMan
Formula Force GP may only have an IN endpoint and take force feedback commands as HID
SET_REPORT(Output) on the control pipe, which is what Linux usbhid does for them.
  open():             only the IN endpoint is required
  sendOutputReport(): without an OUT endpoint, send SET_REPORT(Output, report id 0) instead
Devices that do have an OUT endpoint (G29, G923, gamepads) take exactly the old paths.
"""
import sys

CLS = "Lorg/libsdl/app/HIDDeviceUSB;"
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

open(path, "w").write(s)
print("HIDDeviceUSB: OUT endpoint optional, control pipe fallback for output reports")
