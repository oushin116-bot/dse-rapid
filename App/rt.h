#include <stdlib.h>
#include <string.h>
typedef struct { int on, ext; } RT;
static int rt_update(RT *r, int v, int press, int release, int start) {
    if (r->on) {
        if (v > r->ext) r->ext = v;
        if (v <= start || v <= r->ext - release) { r->on = 0; r->ext = v; }
    } else {
        if (v < r->ext) r->ext = v;
        if (v > start && v >= r->ext + press) { r->on = 1; r->ext = v; }
    }
    return r->on;
}
typedef struct { float bias[6], scale[6]; } Calib;
static int le(const unsigned char *p) { return (short)(p[0] | p[1] << 8); }
/* 実機の校正値(レポート0x05)でジャイロと加速度を標準の単位に直す */
static void calib_init(Calib *c, const unsigned char *f) {
    for (int i = 0; i < 6; i++) { c->bias[i] = 0; c->scale[i] = 1; }
    if (!f) return;
    int speed = le(f + 19) + le(f + 21);
    for (int i = 0; i < 3; i++) {
        int b = le(f + 1 + i * 2);
        int d = abs(le(f + 7 + i * 4) - b) + abs(le(f + 9 + i * 4) - b);
        if (d) { c->bias[i] = b; c->scale[i] = speed * 16.384f / d; }
        int plus = le(f + 23 + i * 4), range = plus - le(f + 25 + i * 4);
        if (range) { c->bias[3 + i] = plus - range / 2.0f; c->scale[3 + i] = 16384.0f / range; }
    }
}
static short cal16(const Calib *c, int i, const unsigned char *p) {
    float v = (le(p) - c->bias[i]) * c->scale[i];
    return v > 32767 ? 32767 : v < -32768 ? -32768 : (short)v;
}
/* USB入力レポート0x01を仮想パッドの状態へ */
static void convert(const unsigned char *r, const Calib *c, int l2, int r2, DSDeviceState *s) {
    static const unsigned char hat[9] = {1, 9, 8, 10, 2, 6, 4, 5, 0};
    s->LX = r[1] - 128; s->LY = r[2] - 128; s->RX = r[3] - 128; s->RY = r[4] - 128;
    s->L2 = l2 ? 255 : 0; s->R2 = r2 ? 255 : 0;
    s->Buttons = (r[8] & 0xF0) | (r[9] & 0xF3) << 8 | (uint32_t)(r[10] & 0xF7) << 16;
    if (l2) s->Buttons |= 0x400;
    if (r2) s->Buttons |= 0x800;
    s->DPad = hat[(r[8] & 15) > 8 ? 8 : r[8] & 15];
    s->GyroX = cal16(c, 0, r + 16); s->GyroY = cal16(c, 1, r + 18); s->GyroZ = cal16(c, 2, r + 20);
    s->AccelX = cal16(c, 3, r + 22); s->AccelY = cal16(c, 4, r + 24); s->AccelZ = cal16(c, 5, r + 26);
    const unsigned char *t = r + 33;
    s->Touch1Active = !(t[0] & 0x80); s->Touch1X = t[1] | (t[2] & 15) << 8; s->Touch1Y = t[2] >> 4 | t[3] << 4;
    t += 4;
    s->Touch2Active = !(t[0] & 0x80); s->Touch2X = t[1] | (t[2] & 15) << 8; s->Touch2Y = t[2] >> 4 | t[3] << 4;
}
