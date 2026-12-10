package org.uviewer.android;

import static android.view.KeyEvent.*;

final class RemoteKeys {
    private RemoteKeys() {}

    // Uviewer's CONTROL_DATA_CHANNEL uses Windows virtual-key codes.
    static int vk(int code) {
        if (code >= KEYCODE_A && code <= KEYCODE_Z) return 0x41 + code - KEYCODE_A;
        if (code >= KEYCODE_0 && code <= KEYCODE_9) return 0x30 + code - KEYCODE_0;
        if (code >= KEYCODE_F1 && code <= KEYCODE_F12) return 0x70 + code - KEYCODE_F1;
        if (code >= KEYCODE_NUMPAD_0 && code <= KEYCODE_NUMPAD_9) return 0x60 + code - KEYCODE_NUMPAD_0;
        switch (code) {
            case KEYCODE_ESCAPE: case KEYCODE_BACK: return 0x1b;
            case KEYCODE_SPACE: return 0x20;
            case KEYCODE_ENTER: case KEYCODE_NUMPAD_ENTER: return 0x0d;
            case KEYCODE_TAB: return 0x09;
            case KEYCODE_DEL: return 0x08;
            case KEYCODE_FORWARD_DEL: return 0x2e;
            case KEYCODE_DPAD_LEFT: return 0x25;
            case KEYCODE_DPAD_UP: return 0x26;
            case KEYCODE_DPAD_RIGHT: return 0x27;
            case KEYCODE_DPAD_DOWN: return 0x28;
            case KEYCODE_MOVE_HOME: return 0x24;
            case KEYCODE_MOVE_END: return 0x23;
            case KEYCODE_PAGE_UP: return 0x21;
            case KEYCODE_PAGE_DOWN: return 0x22;
            case KEYCODE_INSERT: return 0x2d;
            case KEYCODE_SHIFT_LEFT: return 0xa0;
            case KEYCODE_SHIFT_RIGHT: return 0xa1;
            case KEYCODE_CTRL_LEFT: return 0xa2;
            case KEYCODE_CTRL_RIGHT: return 0xa3;
            case KEYCODE_ALT_LEFT: return 0xa4;
            case KEYCODE_ALT_RIGHT: return 0xa5;
            case KEYCODE_META_LEFT: return 0x5b;
            case KEYCODE_META_RIGHT: return 0x5c;
            case KEYCODE_CAPS_LOCK: return 0x14;
            case KEYCODE_NUM_LOCK: return 0x90;
            case KEYCODE_SCROLL_LOCK: return 0x91;
            case KEYCODE_SYSRQ: return 0x2c;
            case KEYCODE_BREAK: return 0x13;
            case KEYCODE_COMMA: return 0xbc;
            case KEYCODE_PERIOD: return 0xbe;
            case KEYCODE_SLASH: return 0xbf;
            case KEYCODE_SEMICOLON: return 0xba;
            case KEYCODE_APOSTROPHE: return 0xde;
            case KEYCODE_MINUS: return 0xbd;
            case KEYCODE_EQUALS: return 0xbb;
            case KEYCODE_LEFT_BRACKET: return 0xdb;
            case KEYCODE_RIGHT_BRACKET: return 0xdd;
            case KEYCODE_BACKSLASH: return 0xdc;
            case KEYCODE_GRAVE: return 0xc0;
            case KEYCODE_NUMPAD_ADD: return 0x6b;
            case KEYCODE_NUMPAD_SUBTRACT: return 0x6d;
            case KEYCODE_NUMPAD_DIVIDE: return 0x6f;
            case KEYCODE_NUMPAD_MULTIPLY: return 0x6a;
            case KEYCODE_NUMPAD_DOT: return 0x6e;
            case KEYCODE_MENU: return 0x5d;
            default: return 0;
        }
    }
}
