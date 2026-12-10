package org.uviewer.android;

import android.content.Context;
import android.graphics.Canvas;
import android.graphics.Color;
import android.graphics.Paint;
import android.view.InputDevice;
import android.view.KeyEvent;
import android.view.MotionEvent;
import android.view.View;
import android.view.ViewConfiguration;
import org.json.JSONException;
import org.json.JSONObject;
import java.util.HashSet;
import java.util.Locale;

final class InputPlane extends View {
    interface Output { void send(String name, JSONObject data); }
    private final Output output;
    private final boolean diagnostic;
    private final Paint paint = new Paint(Paint.ANTI_ALIAS_FLAG);
    private final HashSet<Integer> keys = new HashSet<>();
    private int pointer = -1, buttons;
    private float x0, y0, lastX = .5f, lastY = .5f;
    private boolean drag, blocked;
    private final int slop;
    private long began;
    private int left, right, middle, wheel, downs, ups, lastVk;

    InputPlane(Context context, boolean diagnostic, Output output) {
        super(context);
        this.output = output;
        this.diagnostic = diagnostic;
        this.slop = ViewConfiguration.get(context).getScaledTouchSlop();
        setFocusable(true);
        setFocusableInTouchMode(true);
        setContentDescription(diagnostic ? "键鼠测试区域" : "远程桌面键鼠输入");
        if (diagnostic) setBackgroundColor(Color.rgb(21, 36, 43));
    }

    static JSONObject json(Object... pairs) {
        JSONObject value = new JSONObject();
        try {
            for (int i = 0; i < pairs.length; i += 2) value.put((String)pairs[i], pairs[i + 1]);
        } catch (JSONException e) { throw new IllegalArgumentException(e); }
        return value;
    }

    private void input(JSONObject value) {
        output.send("input", value);
        if (!diagnostic) return;
        switch (value.optString("action")) {
            case "mouse_press":
                switch (value.optInt("button")) {
                    case 1: left++; break;
                    case 2: right++; break;
                    case 4: middle++; break;
                    default: break;
                }
                break;
            case "mouse_scroll": wheel++; break;
            case "kbd_press": lastVk = value.optInt("key"); downs++; break;
            case "kbd_release": lastVk = value.optInt("key"); ups++; break;
            default: break;
        }
        String state = String.format(Locale.ROOT,
                "左键 %d　右键 %d　中键 %d　滚轮 %d　按键 %d/%d　VK %02X", left,right,middle,wheel,downs,ups,lastVk);
        if (!state.contentEquals(getContentDescription())) setContentDescription(state);
        invalidate();
    }

    // This view is laid out on the fitted video rectangle. Letterbox taps never enter it.
    private void move(float x, float y) {
        lastX = Math.max(0f, Math.min(1f, x / Math.max(1, getWidth() - 1)));
        lastY = Math.max(0f, Math.min(1f, y / Math.max(1, getHeight() - 1)));
        input(json("action", "mouse_move_absolute", "abs_x", (double)lastX, "abs_y", (double)lastY));
    }

    private void buttons(int next) {
        next &= 7;
        for (int bit = 1; bit <= 4; bit <<= 1) {
            if (((next ^ buttons) & bit) != 0)
                input(json("action", (next & bit) != 0 ? "mouse_press" : "mouse_release", "button", bit));
        }
        buttons = next;
    }

    void releaseAll() {
        pointer = -1;
        blocked = drag = false;
        buttons(0);
        for (int vk : keys) input(json("action", "kbd_release", "key", vk));
        keys.clear();
        output.send("release", json());
    }

    private boolean mouse(MotionEvent e) {
        int a = e.getActionMasked();
        if (a == MotionEvent.ACTION_CANCEL) { releaseAll(); return true; }
        if (a == MotionEvent.ACTION_HOVER_EXIT || a == MotionEvent.ACTION_OUTSIDE) return true;
        if (a == MotionEvent.ACTION_DOWN || a == MotionEvent.ACTION_BUTTON_PRESS) requestFocus();
        move(e.getX(), e.getY());
        int mask = e.getButtonState() & 7;
        if (a == MotionEvent.ACTION_DOWN && mask == 0) mask = 1;
        if (a == MotionEvent.ACTION_BUTTON_PRESS) mask |= e.getActionButton();
        if (a == MotionEvent.ACTION_BUTTON_RELEASE) mask &= ~e.getActionButton();
        if (a == MotionEvent.ACTION_UP) mask = 0;
        if (a == MotionEvent.ACTION_SCROLL) {
            int dx = Math.round(e.getAxisValue(MotionEvent.AXIS_HSCROLL) * 120f);
            int dy = Math.round(e.getAxisValue(MotionEvent.AXIS_VSCROLL) * 120f);
            if (dx != 0 || dy != 0) input(json("action", "mouse_scroll", "delta_x", dx, "delta_y", dy));
        } else if (a == MotionEvent.ACTION_DOWN || a == MotionEvent.ACTION_UP ||
                a == MotionEvent.ACTION_BUTTON_PRESS || a == MotionEvent.ACTION_BUTTON_RELEASE)
            buttons(mask);
        return true;
    }

    @Override public boolean onGenericMotionEvent(MotionEvent e) {
        if (e.isFromSource(InputDevice.SOURCE_MOUSE) ||
                (e.getPointerCount() > 0 && e.getToolType(0) == MotionEvent.TOOL_TYPE_MOUSE)) return mouse(e);
        return super.onGenericMotionEvent(e);
    }

    @Override public boolean onTouchEvent(MotionEvent e) {
        if (e.isFromSource(InputDevice.SOURCE_MOUSE) || e.getToolType(0) == MotionEvent.TOOL_TYPE_MOUSE) return mouse(e);
        float x = e.getX(), y = e.getY();
        switch (e.getActionMasked()) {
            case MotionEvent.ACTION_DOWN:
                requestFocus(); pointer = e.getPointerId(0);
                x0 = x; y0 = y; began = e.getEventTime(); drag = blocked = false;
                move(x, y); return true;
            case MotionEvent.ACTION_POINTER_DOWN:
                blocked = true; buttons(0); return true;
            case MotionEvent.ACTION_MOVE:
                if (!blocked && e.getPointerId(0) == pointer) {
                    if (!drag && Math.hypot(x - x0, y - y0) > slop) {
                        move(x0, y0); buttons(1); drag = true;
                    }
                    if (drag) move(x,y);
                }
                return true;
            case MotionEvent.ACTION_UP:
                if (!blocked && e.getPointerId(0) == pointer) {
                    move(x,y);
                    if (!drag) buttons(e.getEventTime() - began >= ViewConfiguration.getLongPressTimeout() ? 2 : 1);
                    buttons(0);
                    performClick();
                }
                pointer = -1; drag = blocked = false; return true;
            case MotionEvent.ACTION_CANCEL: releaseAll(); return true;
            default: return true;
        }
    }

    @Override public boolean performClick() { super.performClick(); return true; }

    @Override public boolean dispatchKeyEvent(KeyEvent e) {
        int vk = RemoteKeys.vk(e.getKeyCode());
        if (vk == 0) return super.dispatchKeyEvent(e);
        if (e.getAction() == KeyEvent.ACTION_DOWN) {
            if (keys.add(vk)) input(json("action","kbd_press","key",vk));
            return true;
        }
        if (e.getAction() == KeyEvent.ACTION_UP) {
            if (keys.remove(vk)) input(json("action","kbd_release","key",vk));
            return true;
        }
        return super.dispatchKeyEvent(e);
    }

    @Override protected void onFocusChanged(boolean gain, int direction, android.graphics.Rect old) {
        super.onFocusChanged(gain, direction, old);
        if (!gain && output != null) releaseAll();
    }

    @Override protected void onDraw(Canvas c) {
        super.onDraw(c);
        if (!diagnostic) return;
        float unit = getResources().getDisplayMetrics().density;
        float cx = lastX * (getWidth()-1), cy = lastY * (getHeight()-1);
        paint.setColor(0xff84e1c1); paint.setStrokeWidth(2*unit);
        c.drawLine(cx-10*unit,cy,cx+10*unit,cy,paint); c.drawLine(cx,cy-10*unit,cx,cy+10*unit,paint);
        paint.setColor(0xffe4efed); paint.setTextSize(16*unit);
        c.drawText("点击、拖动或按键，在这里检查输入",20*unit,32*unit,paint);
        paint.setTextSize(14*unit);
        c.drawText(String.format(Locale.ROOT,"左键 %d    右键 %d    中键 %d    滚轮 %d",left,right,middle,wheel),20*unit,62*unit,paint);
        c.drawText(String.format(Locale.ROOT,"键盘按下 %d    释放 %d    VK %02X",downs,ups,lastVk),20*unit,88*unit,paint);
    }
}
