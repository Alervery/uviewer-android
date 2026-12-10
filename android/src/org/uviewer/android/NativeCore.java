package org.uviewer.android;

import android.view.Surface;

final class NativeCore {
    static { System.loadLibrary("uviewer"); }
    private NativeCore() {}
    static native boolean start(String filesDir);
    static native void stop();
    static native String snapshot();
    static native void command(String name, String dataJson);
    static native boolean[] qr(String text);
    static native void surface(Surface surface);
}
