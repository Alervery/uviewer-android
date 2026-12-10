package org.uviewer.android;

import android.app.Activity;
import android.app.AlertDialog;
import android.content.Intent;
import android.graphics.Bitmap;
import android.graphics.Color;
import android.graphics.Typeface;
import android.os.Bundle;
import android.os.Handler;
import android.view.Gravity;
import android.view.KeyEvent;
import android.view.SurfaceHolder;
import android.view.SurfaceView;
import android.view.View;
import android.view.WindowManager;
import android.widget.*;
import org.json.*;
import java.io.*;

public final class MainActivity extends Activity {
    private enum Page { HOME, REMOTE, TEST }
    private final Handler handler = new Handler();
    private Page page = Page.HOME;
    private boolean running, ready, alive, suspended;
    private String rendered = "";
    private JSONObject state = new JSONObject();
    private FrameLayout root, screen;
    private InputPlane input;
    private SurfaceView surface;
    private LinearLayout shell, actions, devices;
    private TextView status;
    private ImageView qr;
    private String lastQr = "";
    private static final int IMPORT = 7;
    private static final int BG=0xff111820, PANEL=0xff1d2a32, LIGHT=0xffeaf5f1, MUTED=0xffb6c9c9, ACCENT=0xff84e1c1;

    @Override public void onCreate(Bundle saved) {
        super.onCreate(saved);
        getWindow().setFlags(WindowManager.LayoutParams.FLAG_FULLSCREEN, WindowManager.LayoutParams.FLAG_FULLSCREEN);
        root = new FrameLayout(this); root.setBackgroundColor(BG); setContentView(root);
        seedDisplayPreferences();
        ready = NativeCore.start(getFilesDir().getAbsolutePath()); alive = true;
        home();
    }
    private void seedDisplayPreferences() {
        File profile=new File(getFilesDir(),"config.ini");
        if(profile.exists())return;
        android.util.AtomicFile atomic=new android.util.AtomicFile(profile);
        FileOutputStream out=null;
        try(InputStream in=getAssets().open("initial-display.ini")){
            out=atomic.startWrite();
            byte[] buf=new byte[512];
            for(int n;(n=in.read(buf))!=-1;)out.write(buf,0,n);
            atomic.finishWrite(out);
        }catch(IOException ignored){if(out!=null)atomic.failWrite(out);}
    }
    @Override protected void onResume(){super.onResume(); running=true; handler.removeCallbacks(tick); handler.post(tick);}
    @Override protected void onPause(){release(); running=false; handler.removeCallbacks(tick); super.onPause();}
    @Override public void onWindowFocusChanged(boolean focus){super.onWindowFocusChanged(focus); if(!focus)release();}
    @Override protected void onDestroy(){running=false; handler.removeCallbacks(tick); release(); alive=false;
        NativeCore.surface(null); NativeCore.stop(); super.onDestroy();}
    private void release(){if(input!=null) input.releaseAll();}
    private void cmd(String name, JSONObject payload){if(ready && alive) NativeCore.command(name,payload.toString());}
    private void cmd(String name){cmd(name,new JSONObject());}

    private final Runnable tick=new Runnable(){@Override public void run(){
        if(!running)return;
        try{
            state=new JSONObject(NativeCore.snapshot());
            if(page==Page.HOME && state.optBoolean("streaming") && !suspended) showScreen(false);
            else if(page==Page.REMOTE && !state.optBoolean("streaming")) home();
            if(page==Page.HOME) refreshHome();
            else if(page==Page.REMOTE) fit();
            if(!state.optBoolean("streaming")) suspended=false;
        }catch(JSONException e){if(status!=null)status.setText("连接状态读取失败");}
        handler.postDelayed(this,page==Page.REMOTE?350:250);
    }};

    private int dp(float n){return Math.round(getResources().getDisplayMetrics().density*n);}
    private TextView text(String s,int size,int color){TextView v=new TextView(this);v.setText(s);v.setTextSize(size);v.setTextColor(color);return v;}
    private Button button(String s,Runnable click){Button b=new Button(this);b.setText(s);b.setAllCaps(false);
        b.setTextColor(LIGHT);b.setOnClickListener(v->click.run());return b;}
    private LinearLayout column(){LinearLayout l=new LinearLayout(this);l.setOrientation(LinearLayout.VERTICAL);return l;}
    private void clear(){
        release();input=null;screen=null;surface=null;status=null;qr=null;lastQr="";rendered="";
        root.removeAllViews();
    }
    private void home(){
        clear();page=Page.HOME;getWindow().clearFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        ScrollView scroll=new ScrollView(this); scroll.setFillViewport(true);root.addView(scroll);
        shell=column();shell.setPadding(dp(28),dp(16),dp(28),dp(24));scroll.addView(shell);
        LinearLayout title=new LinearLayout(this);title.setGravity(Gravity.CENTER_VERTICAL);shell.addView(title);
        TextView heading=text("Uviewer",30,LIGHT);heading.setTypeface(Typeface.DEFAULT,Typeface.BOLD);
        title.addView(heading,new LinearLayout.LayoutParams(0,-2,1));title.addView(button("键鼠测试",()->showScreen(true)));
        status=text("",16,MUTED);status.setPadding(0,dp(7),0,dp(8));shell.addView(status);
        actions=new LinearLayout(this);actions.setGravity(Gravity.CENTER_VERTICAL|Gravity.START);shell.addView(actions);
        qr=new ImageView(this);qr.setContentDescription("UU 远程登录二维码");qr.setScaleType(ImageView.ScaleType.FIT_CENTER);
        shell.addView(qr,new LinearLayout.LayoutParams(dp(205),dp(205)));qr.setVisibility(View.GONE);
        devices=column();shell.addView(devices);refreshHome();
    }
    private void refreshHome(){
        String detail=state.optString("detail",ready ? "正在启动客户端" : "请选择 Uviewer 客户端配置文件。");
        if (!detail.contentEquals(status.getText())) status.setText(detail);
        JSONArray rows=state.optJSONArray("devices"); String takeover=state.optString("takeoverDeviceId","");
        String signature=ready+"/"+state.optBoolean("authenticated")+"/"+state.optBoolean("streaming")+"/"+
                state.optString("stage")+"/"+String.valueOf(rows)+"/"+takeover+"/"+state.optLong("takeoverRevision");
        if(!signature.equals(rendered)){
            rendered=signature;actions.removeAllViews();devices.removeAllViews();
            if(!ready){actions.addView(button("导入连接配置",this::chooseConfig));}
            else if(state.optBoolean("streaming")){
                actions.addView(button("返回远程桌面",()->{suspended=false;showScreen(false);}));
                actions.addView(button("断开连接",()->cmd("disconnect",InputPlane.json("deviceId",state.optString("activeDeviceId")))));
            }else if(!state.optBoolean("authenticated")){
                actions.addView(button("扫码登录",()->cmd("login")));
                if("login".equals(state.optString("stage")))actions.addView(button("取消扫码",()->cmd("cancel")));
            }else{
                actions.addView(button("刷新设备",()->cmd("refresh")));
                actions.addView(button("退出账号",()->new AlertDialog.Builder(this).setMessage("退出当前 Uviewer 账号？")
                        .setNegativeButton("取消",null).setPositiveButton("退出",(d,w)->cmd("logout")).show()));
                if(rows==null||rows.length()==0)devices.addView(text("设备列表为空",16,MUTED));
                else for(int i=0;i<rows.length();i++){
                    JSONObject o=rows.optJSONObject(i);if(o==null)continue;
                    String id=o.optString("id",o.optString("device_id"));
                    String label=o.optString("label",o.optString("device_name",o.optString("name","电脑")));
                    boolean offline="offline".equals(o.optString("status")) || (o.has("online") && !o.optBoolean("online"));
                    Button b=button(label+(offline?" · 离线":"　进入桌面"),()->cmd("connect",InputPlane.json("deviceId",id)));
                    b.setEnabled(!offline&&!id.isEmpty());devices.addView(b);
                }
            }
            if(!takeover.isEmpty()){
                long rev=state.optLong("takeoverRevision");
                actions.addView(button("处理会话占用",()->new AlertDialog.Builder(this).setMessage("这台电脑正有其他连接。接管会中断该连接。")
                        .setNegativeButton("取消",(d,w)->cmd("takeover-cancel",InputPlane.json("deviceId",takeover,"revision",rev)))
                        .setPositiveButton("接管",(d,w)->cmd("takeover-connect",InputPlane.json("deviceId",takeover,"revision",rev))).show()));
            }
        }
        String link=state.optString("qrUrl","");
        if(!link.equals(lastQr)){
            lastQr=link;qr.setImageDrawable(null);qr.setVisibility(View.GONE);
            if(!link.isEmpty()){
                boolean[] modules=NativeCore.qr(link);
                if(modules!=null&&modules.length>0){
                    int n=(int)Math.sqrt(modules.length),size=n+8;
                    if(n*n==modules.length){
                        int[] pixels=new int[size*size];java.util.Arrays.fill(pixels,Color.WHITE);
                        for(int y=0;y<n;y++)for(int x=0;x<n;x++)if(modules[y*n+x])pixels[(y+4)*size+x+4]=Color.BLACK;
                        Bitmap b=Bitmap.createBitmap(pixels,size,size,Bitmap.Config.ARGB_8888);
                        android.graphics.drawable.BitmapDrawable dr=new android.graphics.drawable.BitmapDrawable(getResources(),b);
                        dr.setFilterBitmap(false);qr.setImageDrawable(dr);qr.setVisibility(View.VISIBLE);
                    }
                }
            }
        }
    }
    private void chooseConfig(){
        Intent intent=new Intent(Intent.ACTION_OPEN_DOCUMENT).addCategory(Intent.CATEGORY_OPENABLE).setType("*/*");
        startActivityForResult(intent,IMPORT);
    }
    @Override protected void onActivityResult(int request,int result,Intent data){
        super.onActivityResult(request,result,data);
        if(request!=IMPORT||result!=RESULT_OK||data==null||data.getData()==null)return;
        File out=new File(getFilesDir(),"signing.key");
        android.util.AtomicFile atomic=new android.util.AtomicFile(out);
        FileOutputStream stream=null;
        try(InputStream in=getContentResolver().openInputStream(data.getData())){
            if(in==null)throw new IOException("无法读取文件");
            byte[] buf=new byte[25];int n=0;
            while(n<buf.length){int got=in.read(buf,n,buf.length-n);if(got<0)break;n+=got;}
            if(n!=24)throw new IOException("配置文件格式与当前 Uviewer 不匹配");
            stream=atomic.startWrite();stream.write(buf,0,n);atomic.finishWrite(stream);stream=null;
            java.util.Arrays.fill(buf,(byte)0);
            NativeCore.stop(); ready=NativeCore.start(getFilesDir().getAbsolutePath());
            home();
        }catch(IOException e){if(stream!=null)atomic.failWrite(stream);Toast.makeText(this,e.getMessage(),Toast.LENGTH_LONG).show();}
    }

    private void showScreen(boolean test){
        clear();page=test?Page.TEST:Page.REMOTE;
        if(!test)getWindow().addFlags(WindowManager.LayoutParams.FLAG_KEEP_SCREEN_ON);
        shell=column();root.addView(shell,new FrameLayout.LayoutParams(-1,-1));
        LinearLayout bar=new LinearLayout(this);bar.setBackgroundColor(PANEL);bar.setGravity(Gravity.CENTER_VERTICAL);
        bar.setPadding(dp(12),0,dp(4),0);shell.addView(bar,new LinearLayout.LayoutParams(-1,dp(43)));
        bar.addView(text(test?"键鼠测试":"远程桌面",16,ACCENT),new LinearLayout.LayoutParams(0,-2,1));
        bar.addView(button("返回设备",()->{suspended=!test;home();}));
        screen=new FrameLayout(this);screen.setBackgroundColor(Color.BLACK);
        shell.addView(screen,new LinearLayout.LayoutParams(-1,0,1));
        if(!test){
            SurfaceView video=new SurfaceView(this);surface=video;
            video.getHolder().addCallback(new SurfaceHolder.Callback(){
                public void surfaceCreated(SurfaceHolder h){if(alive&&surface==video)NativeCore.surface(h.getSurface());}
                public void surfaceChanged(SurfaceHolder h,int fmt,int w,int ht){if(alive&&surface==video)NativeCore.surface(h.getSurface());}
                public void surfaceDestroyed(SurfaceHolder h){if(alive&&(surface==video||surface==null))NativeCore.surface(null);}
            });
            screen.addView(video,new FrameLayout.LayoutParams(-1,-1,Gravity.CENTER));
        }
        input=new InputPlane(this,test,(name,obj)->{if(!test)cmd(name,obj);});
        screen.addView(input,new FrameLayout.LayoutParams(-1,-1,Gravity.CENTER));
        screen.addOnLayoutChangeListener((v,l,t,r,b,ol,ot,or,ob)->{if(r-l!=or-ol || b-t!=ob-ot)fit();});
        input.requestFocus();screen.post(this::fit);
    }
    private void fit(){
        if(screen==null||input==null)return;
        int w=screen.getWidth(),h=screen.getHeight();if(w<=0||h<=0)return;
        int videoW=page==Page.TEST?16:Math.max(1,state.optInt("width",1280));
        int videoH=page==Page.TEST?9:Math.max(1,state.optInt("height",720));
        float factor=Math.min(w/(float)videoW,h/(float)videoH);
        int rw=Math.max(1,Math.round(videoW*factor)),rh=Math.max(1,Math.round(videoH*factor));
        for(View v:new View[]{surface,input})if(v!=null&&(v.getLayoutParams().width!=rw||v.getLayoutParams().height!=rh))
            v.setLayoutParams(new FrameLayout.LayoutParams(rw,rh,Gravity.CENTER));
    }
    @Override public void onBackPressed(){
        if(page!=Page.HOME){suspended=page==Page.REMOTE;home();}
        else super.onBackPressed();
    }
}
