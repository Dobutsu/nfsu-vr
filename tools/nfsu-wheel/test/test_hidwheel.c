/* Host test for the generic HID wheel driver core (SDL_hidapi_wheel_core.h from the patched SDL tree).
   Run: tools/nfsu-wheel/test/run.sh */
#include <stdio.h>
#include <string.h>
#include "SDL_hidapi_wheel_core.h"

static int fails = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #c); ++fails; } } while (0)

/* DragonRise "Generic USB Joystick" (0079:0006 family, also used in budget wheels):
   X Y Z Z Rz 8 bit, hat 4 bit, 12 buttons, 8 vendor bits; output report 7 bytes */
static const uint8_t dragonrise[] = {
    0x05,0x01,0x09,0x04,0xA1,0x01,0xA1,0x02,0x75,0x08,0x95,0x05,0x15,0x00,0x26,0xFF,0x00,0x35,0x00,0x46,0xFF,0x00,
    0x09,0x30,0x09,0x31,0x09,0x32,0x09,0x32,0x09,0x35,0x81,0x02,0x75,0x04,0x95,0x01,0x25,0x07,0x46,0x3B,0x01,0x65,0x14,
    0x09,0x39,0x81,0x42,0x65,0x00,0x75,0x01,0x95,0x0C,0x25,0x01,0x45,0x01,0x05,0x09,0x19,0x01,0x29,0x0C,0x81,0x02,
    0x06,0x00,0xFF,0x75,0x01,0x95,0x08,0x25,0x01,0x45,0x01,0x09,0x01,0x81,0x02,0xC0,0xA1,0x02,0x75,0x08,0x95,0x07,
    0x46,0xFF,0x00,0x26,0xFF,0x00,0x09,0x02,0x91,0x02,0xC0,0xC0
};

/* Synthetic wheel: report id 1 = Steering 16 bit, Accelerator, Brake, Clutch 8 bit, hat, 16 buttons;
   report id 2 = vendor data; plus a PID usage page in an output report */
static const uint8_t simwheel[] = {
    0x05,0x01,0x09,0x04,0xA1,0x01,
    0x85,0x01,
    0x05,0x02,0x09,0xC8,0x15,0x00,0x27,0xFF,0xFF,0x00,0x00,0x75,0x10,0x95,0x01,0x81,0x02,
    0x09,0xC4,0x09,0xC5,0x09,0xC6,0x15,0x00,0x26,0xFF,0x00,0x75,0x08,0x95,0x03,0x81,0x02,
    0x05,0x01,0x09,0x39,0x15,0x00,0x25,0x07,0x75,0x04,0x95,0x01,0x81,0x42,
    0x75,0x04,0x95,0x01,0x81,0x03,
    0x05,0x09,0x19,0x01,0x29,0x10,0x15,0x00,0x25,0x01,0x75,0x01,0x95,0x10,0x81,0x02,
    0x85,0x02,0x06,0x00,0xFF,0x09,0x01,0x75,0x08,0x95,0x04,0x81,0x02,
    0x05,0x0F,0x09,0x21,0x85,0x03,0x75,0x08,0x95,0x02,0x91,0x02,
    0xC0
};

/* Button array (Selector style) gamepad-ish device: X, Y 8 bit, 2 slots of buttons 1..20 */
static const uint8_t arraydev[] = {
    0x05,0x01,0x09,0x05,0xA1,0x01,
    0x09,0x30,0x09,0x31,0x15,0x00,0x26,0xFF,0x00,0x75,0x08,0x95,0x02,0x81,0x02,
    0x05,0x09,0x19,0x01,0x29,0x14,0x15,0x01,0x25,0x14,0x75,0x08,0x95,0x02,0x81,0x00,
    0xC0
};

static void run(HW_State *st, const HW_Desc *d, const HW_Config *c, const uint8_t *r, int len, uint32_t *now, uint64_t *prev, HW_Pad *pad)
{
    hw_read_report(st, d, r, len, *now);
    hw_compute(st, d, c, *now, prev, pad);
}

static void test_dragonrise(void)
{
    HW_Desc d; HW_Config c; HW_State st; HW_Pad pad; uint64_t prev = 0; uint32_t now = 1000;
    uint8_t r[8] = { 128, 128, 128, 255, 255, 0x0F, 0x00, 0 }; /* hat null (15), no buttons */

    CHECK(hw_parse_descriptor(&d, dragonrise, sizeof(dragonrise)) == 0);
    CHECK(d.n_axes == 5 && d.n_hats == 1 && d.n_buttons == 12 && !d.uses_report_ids);
    CHECK(d.app_usage == HW_U(1, 4));
    CHECK(hw_find_axis(&d, "Z#2") >= 0 && d.items[hw_find_axis(&d, "Z#2")].bit_off == 24);
    CHECK(hw_find_axis(&d, "a4") == hw_find_axis(&d, "Rz"));

    hw_config_parse(&c, NULL, 0x0079, 0x0006);
    hw_state_init(&st, &c);
    run(&st, &d, &c, r, 8, &now, &prev, &pad);
    CHECK(!st.settled && pad.axis[HW_A_RT] == -32768 && pad.axis[HW_A_LEFTX] == 0);
    now += HW_SETTLE_MS;
    run(&st, &d, &c, r, 8, &now, &prev, &pad);
    CHECK(st.settled);
    CHECK(st.role[HW_ROLE_STEER] == hw_find_axis(&d, "X"));
    CHECK(st.role[HW_ROLE_THROTTLE] == hw_find_axis(&d, "Z#2"));
    CHECK(st.role[HW_ROLE_BRAKE] == hw_find_axis(&d, "Rz"));
    CHECK(st.inv[HW_ROLE_THROTTLE] == 1 && st.inv[HW_ROLE_BRAKE] == 1);
    CHECK(pad.axis[HW_A_RT] == -32768 && pad.axis[HW_A_LT] == -32768);
    CHECK(pad.axis[HW_A_LEFTX] > -400 && pad.axis[HW_A_LEFTX] < 400);
    CHECK(pad.buttons == 0);

    /* full throttle, steer full left, hat up, button 2 (Cross -> A), button 6 (R1 -> gear up) */
    r[0] = 0; r[3] = 0;
    r[5] = 1 << 5; /* hat 0 = north, button 2 = bit 45 */
    r[6] = 1 << 1; /* button 6 = bit 49 */
    run(&st, &d, &c, r, 8, &now, &prev, &pad);
    CHECK(pad.axis[HW_A_RT] == 32767);
    CHECK(pad.axis[HW_A_LEFTX] == -32767);
    CHECK(pad.buttons & (1u << HW_B_UP));
    CHECK(pad.buttons & (1u << HW_B_A));
    CHECK(pad.axis[HW_A_RIGHTY] == -32768);

    /* combined pedals: every axis centred at rest -> Y */
    hw_state_init(&st, &c); prev = 0;
    {
        uint8_t q[8] = { 128, 128, 128, 128, 128, 0x0F, 0, 0 };
        now = 5000;
        run(&st, &d, &c, q, 8, &now, &prev, &pad);
        now += HW_SETTLE_MS;
        run(&st, &d, &c, q, 8, &now, &prev, &pad);
        q[1] = 0; /* Y up: throttle */
        run(&st, &d, &c, q, 8, &now, &prev, &pad);
        CHECK(st.role[HW_ROLE_COMBINED] == hw_find_axis(&d, "Y"));
        CHECK(st.role[HW_ROLE_THROTTLE] < 0);
        CHECK(pad.axis[HW_A_RT] == 32767 && pad.axis[HW_A_LT] == -32768);
        q[1] = 255;
        run(&st, &d, &c, q, 8, &now, &prev, &pad);
        CHECK(pad.axis[HW_A_LT] == 32767 && pad.axis[HW_A_RT] == -32768);
    }
}

static void test_simwheel(void)
{
    HW_Desc d; HW_Config c; HW_State st; HW_Pad pad; uint64_t prev = 0; uint32_t now = 0;
    /* id, steering 16 bit, accelerator, brake, clutch, hat (8 = null) + 4 pad bits, 16 buttons */
    uint8_t r[9] = { 1, 0x00, 0x80, 0, 0, 0, 0x08, 0x00, 0x00 };
    uint8_t other[5] = { 2, 1, 2, 3, 4 };

    CHECK(hw_parse_descriptor(&d, simwheel, sizeof(simwheel)) == 0);
    CHECK(d.uses_report_ids && d.has_pid && d.has_sim);
    CHECK(d.n_axes == 4 && d.n_buttons == 16 && d.n_hats == 1);
    CHECK(d.items[hw_find_axis(&d, "Steering")].bit_off == 8 && d.items[hw_find_axis(&d, "Steering")].lmax == 65535);
    CHECK(d.items[hw_find_axis(&d, "Clutch")].bit_off == 40);

    hw_config_parse(&c, NULL, 1, 2);
    hw_state_init(&st, &c);
    CHECK(hw_read_report(&st, &d, other, 5, now) == 0);
    run(&st, &d, &c, r, 9, &now, &prev, &pad);
    now = HW_SETTLE_MS;
    run(&st, &d, &c, r, 9, &now, &prev, &pad);
    r[3] = 255; /* accelerator full */
    r[8] = 0x80; /* button 16 */
    run(&st, &d, &c, r, 9, &now, &prev, &pad);
    CHECK(st.role[HW_ROLE_STEER] == hw_find_axis(&d, "Steering"));
    CHECK(st.role[HW_ROLE_THROTTLE] == hw_find_axis(&d, "Accelerator") && !st.inv[HW_ROLE_THROTTLE]);
    CHECK(st.role[HW_ROLE_BRAKE] == hw_find_axis(&d, "Brake"));
    CHECK(st.role[HW_ROLE_CLUTCH] == hw_find_axis(&d, "Clutch"));
    CHECK(pad.axis[HW_A_RT] == 32767 && pad.axis[HW_A_LT] == -32768);
    CHECK((st.hid_buttons >> 15) & 1);
    CHECK(pad.buttons == 0); /* button 16 has no default target */
}

static void test_config(void)
{
    HW_Config c;
    const char *ini =
        "# test\n"
        "[*]\n"
        "steer_comp = 10\n"
        "button2 = b\n"
        "[0079:0006]\n"
        "throttle = Rz ; comment\n"
        "brake = Z#2\n"
        "invert = brake, throttle\n"
        "button2 = start\n"
        "button7 = gear1\r\n"
        "[1234:5678]\n"
        "steer_comp = 40\n";
    hw_config_parse(&c, ini, 0x0079, 0x0006);
    CHECK(c.section_found && !c.claim_all);
    CHECK(c.steer_comp == 10);
    CHECK(!strcmp(c.axis[HW_ROLE_THROTTLE], "Rz") && !strcmp(c.axis[HW_ROLE_BRAKE], "Z#2"));
    CHECK(c.invert[HW_ROLE_THROTTLE] == 1 && c.invert[HW_ROLE_BRAKE] == 1 && c.invert[HW_ROLE_STEER] == 0);
    CHECK(c.button[2] == HW_B_START + 1);
    CHECK(c.button[7] == HW_T_GEAR1);
    hw_config_parse(&c, ini, 0x1111, 0x2222);
    CHECK(!c.section_found && c.button[2] == HW_B_B + 1 && c.axis[HW_ROLE_THROTTLE][0] == 0);
    hw_config_parse(&c, "[*]\nclaim_all = 1\n", 1, 1);
    CHECK(c.claim_all && !c.takeover);
    hw_config_parse(&c, "[046d:c266]\ntakeover = 1\n", 0x046d, 0xc266);
    CHECK(c.section_found && c.takeover);
    CHECK(hw_name_is_wheel("Ardor Gaming Silverstone Racing Wheel") && !hw_name_is_wheel("USB Gamepad"));
    CHECK(hw_default_button(5) == HW_T_GEAR_DOWN && hw_default_button(6) == HW_T_GEAR_UP);
}

static void test_shifter(void)
{
    HW_Desc d; HW_Config c; HW_State st; HW_Pad pad; uint64_t prev = 0; uint32_t now = 0;
    uint8_t r[8] = { 128, 128, 128, 255, 255, 0x0F, 0, 0 };
    int ups = 0, downs = 0, last = 0, t;

    hw_parse_descriptor(&d, dragonrise, sizeof(dragonrise));
    hw_config_parse(&c, "[0079:0006]\nbutton9 = gear1\nbutton10 = gear2\nbutton11 = gear3\nbutton12 = gear4\n", 0x0079, 0x0006);
    hw_state_init(&st, &c);
    run(&st, &d, &c, r, 8, &now, &prev, &pad);
    now = HW_SETTLE_MS;
    /* DragonRise buttons start at bit 44: button n is bit 43 + n */
    r[6] = 1 << 6; /* button 11 = gear 3 (bit 54), first engagement: 2 steps up from 1st */
    for (t = 0; t < 1500; t += 10, now += 10) {
        run(&st, &d, &c, r, 8, &now, &prev, &pad);
        if (pad.axis[HW_A_RIGHTY] != last) {
            if (pad.axis[HW_A_RIGHTY] < 0) ++ups;
            if (pad.axis[HW_A_RIGHTY] > 0) ++downs;
            last = pad.axis[HW_A_RIGHTY];
        }
    }
    CHECK(ups == 2 && downs == 0);
    r[6] = 0; /* neutral */
    run(&st, &d, &c, r, 8, &now, &prev, &pad);
    r[6] = 1 << 4; /* button 9 = gear 1 (bit 52): 2 steps down */
    ups = downs = 0;
    for (t = 0; t < 1500; t += 10, now += 10) {
        run(&st, &d, &c, r, 8, &now, &prev, &pad);
        if (pad.axis[HW_A_RIGHTY] != last) {
            if (pad.axis[HW_A_RIGHTY] < 0) ++ups;
            if (pad.axis[HW_A_RIGHTY] > 0) ++downs;
            last = pad.axis[HW_A_RIGHTY];
        }
    }
    CHECK(ups == 0 && downs == 2);
}

static void test_array(void)
{
    HW_Desc d; HW_Config c; HW_State st;
    uint8_t r[4] = { 128, 128, 3, 20 };
    CHECK(hw_parse_descriptor(&d, arraydev, sizeof(arraydev)) == 0);
    CHECK(d.n_axes == 2 && d.n == 3 && d.items[2].kind == HW_KIND_BUTTON_ARRAY && d.items[2].count == 2);
    hw_config_parse(&c, NULL, 0, 0);
    hw_state_init(&st, &c);
    hw_read_report(&st, &d, r, 4, 0);
    CHECK(st.hid_buttons == ((1ull << 2) | (1ull << 19)));
}

int main(void)
{
    test_dragonrise();
    test_simwheel();
    test_config();
    test_shifter();
    test_array();
    printf(fails ? "%d FAILED\n" : "all passed\n", fails);
    return fails != 0;
}
