package dz.latchi.wifimirror;

import android.Manifest;
import android.app.*;
import android.content.*;
import android.content.pm.PackageManager;
import android.graphics.Color;
import android.graphics.Typeface;
import android.graphics.drawable.GradientDrawable;
import android.media.projection.*;
import android.os.*;
import android.provider.Settings;
import android.view.*;
import android.widget.*;

public final class MainActivity extends Activity {
    private static final int PERMISSIONS=100,CAPTURE=101;
    private final Handler handler=new Handler(Looper.getMainLooper());
    private TextView status,profileHint;private Switch audio,control;private Spinner quality;private Button start,stop,restart;
    private SharedPreferences preferences;private boolean rendering,restartRequested;
    private final Runnable refresh=new Runnable(){@Override public void run(){render();handler.postDelayed(this,400);}};
    private int dp(int x){return (int)(x*getResources().getDisplayMetrics().density+.5f);}
    private TextView text(String s,int size,int color){TextView v=new TextView(this);v.setText(s);v.setTextSize(size);v.setTextColor(color);v.setPadding(0,dp(6),0,dp(6));return v;}
    private GradientDrawable box(int fill){GradientDrawable d=new GradientDrawable();d.setColor(fill);d.setCornerRadius(dp(18));return d;}
    private Button button(LinearLayout parent,String label,View.OnClickListener callback,boolean main){Button b=new Button(this);b.setText(label);b.setTextColor(main?0xff0a1e25:Color.WHITE);b.setAllCaps(false);b.setBackground(box(main?0xff45dfc1:0xff25324a));LinearLayout.LayoutParams p=new LinearLayout.LayoutParams(-1,-2);p.topMargin=dp(10);b.setMinHeight(dp(54));b.setPadding(dp(10),dp(10),dp(10),dp(10));parent.addView(b,p);b.setOnClickListener(callback);return b;}
    @Override public void onCreate(Bundle saved){super.onCreate(saved);preferences=getSharedPreferences("sender",MODE_PRIVATE);restartRequested=saved!=null&&saved.getBoolean("restartRequested",false);
        ScrollView scroll=new ScrollView(this);scroll.setBackgroundColor(0xff0b1220);LinearLayout root=new LinearLayout(this);root.setOrientation(LinearLayout.VERTICAL);root.setPadding(dp(24),dp(22),dp(24),dp(28));root.setLayoutDirection(View.LAYOUT_DIRECTION_RTL);scroll.addView(root);setContentView(scroll);
        root.setOnApplyWindowInsetsListener((v,insets)->{int top,bottom;if(Build.VERSION.SDK_INT>=30){android.graphics.Insets bars=insets.getInsets(WindowInsets.Type.systemBars());top=bars.top;bottom=bars.bottom;}else{top=insets.getSystemWindowInsetTop();bottom=insets.getSystemWindowInsetBottom();}v.setPadding(dp(24),dp(22)+top,dp(24),dp(28)+bottom);return insets;});root.requestApplyInsets();
        TextView brand=text("LATCHI",16,0xff45dfc1);brand.setTypeface(Typeface.DEFAULT,Typeface.BOLD);brand.setLetterSpacing(.15f);root.addView(brand);
        TextView title=text("شاشتك، بلا كابل",30,Color.WHITE);title.setTypeface(Typeface.DEFAULT,Typeface.BOLD);root.addView(title);
        root.addView(text("نفس Wi-Fi • إقران رسمي بـ QR أو كود من 6 أرقام",14,0xff9cacc2));
        status=text("",16,0xff45dfc1);status.setPadding(dp(18),dp(16),dp(18),dp(16));status.setBackground(box(0xff172339));root.addView(status);
        root.addView(text("أولًا: ربط الحاسوب",20,Color.WHITE));
        root.addView(text("QR: افتح «إقران QR» في برنامج الحاسوب، ثم امسحه من التصحيح اللاسلكي في إعدادات Android.\n\nبالكود: افتح «الإقران باستخدام رمز اقتران» في إعدادات Android، ثم اكتب العنوان والمنفذ والكود في برنامج الحاسوب. إذا تعطل الاكتشاف، أدخل عنوان الاتصال من الصفحة الرئيسية للتصحيح اللاسلكي؛ منفذه مختلف عن منفذ الاقتران.",14,0xffb2bfd2));
        button(root,"فتح التصحيح اللاسلكي / خيارات المطوّر",v->{try{startActivity(new Intent("android.settings.WIRELESS_DEBUGGING_SETTINGS"));}catch(ActivityNotFoundException|SecurityException e){try{startActivity(new Intent(Settings.ACTION_APPLICATION_DEVELOPMENT_SETTINGS));}catch(ActivityNotFoundException ignored){startActivity(new Intent(Settings.ACTION_SETTINGS));}}},false);
        root.addView(text("الإقران يمنح حاسوبك الموثوق صلاحيات تصحيح واسعة. لإلغائه استخدم «نسيان» من الأجهزة المقترنة. لا تكتب كود الاقتران في الدردشة ولا تشاركه مع أحد.",13,0xff9cacc2));
        root.addView(text("ثانيًا: التقاط الشاشة",20,Color.WHITE));
        audio=new Switch(this);audio.setText("الصوت الداخلي المسموح • لا نلتقط الميكروفون");audio.setTextColor(Color.WHITE);audio.setChecked(preferences.getBoolean("audio",true));root.addView(audio);audio.setOnCheckedChangeListener((v,yes)->{if(!rendering)preferences.edit().putBoolean("audio",yes).apply();});
        control=new Switch(this);control.setText("السماح بتحكّم الحاسوب خلال الجلسة");control.setTextColor(Color.WHITE);control.setChecked(preferences.getBoolean("control",true));root.addView(control);control.setOnCheckedChangeListener((v,yes)->{if(rendering)return;preferences.edit().putBoolean("control",yes).apply();CaptureService svc=CaptureService.active;if(svc!=null)svc.allowControl(yes);});
        quality=new Spinner(this);String[] profiles={"متوازن • حتى 1600 / طلب 60fps / 10Mbps","جودة أعلى • حتى 1920 / طلب 60fps / 16Mbps","شبكة أبطأ • حتى 1280 / طلب 60fps / 6Mbps","كابل / أصلي • الدقة الكاملة / حتى 120fps / 50Mbps"};
        ArrayAdapter<String> adapter=new ArrayAdapter<String>(this,android.R.layout.simple_spinner_item,profiles){private View style(View v){TextView t=(TextView)v;t.setTextColor(Color.WHITE);t.setBackgroundColor(0xff172339);t.setPadding(dp(10),dp(12),dp(10),dp(12));t.setTextSize(14);return t;}@Override public View getView(int p,View v,ViewGroup parent){return style(super.getView(p,v,parent));}@Override public View getDropDownView(int p,View v,ViewGroup parent){return style(super.getDropDownView(p,v,parent));}};adapter.setDropDownViewResource(android.R.layout.simple_spinner_dropdown_item);quality.setAdapter(adapter);quality.setSelection(Math.max(0,Math.min(3,preferences.getInt("profile",0))));root.addView(quality);
        quality.setOnItemSelectedListener(new AdapterView.OnItemSelectedListener(){public void onNothingSelected(AdapterView<?> p){}public void onItemSelected(AdapterView<?> p,View v,int index,long id){if(!rendering)preferences.edit().putInt("profile",index).apply();}});
        profileHint=text("",13,0xff45dfc1);profileHint.setVisibility(View.GONE);root.addView(profileHint);
        start=button(root,"بدء التقاط الشاشة",v->prepareCapture(),true);
        stop=button(root,"إيقاف الالتقاط والتحكّم",v->{restartRequested=false;stopCapture();},false);
        restart=button(root,"إيقاف وإعادة طلب مشاركة جديدة",v->{restartRequested=true;stopCapture();},false);
        root.addView(text("تشغيل الالتقاط وحده لا يعني أن الحاسوب اتصل. بعد الاتصال يمكنك مغادرة هذه الواجهة وفتح لعبة. لا يلزم ضغط بدء مرة ثانية. لتغيير الصوت أو الجودة أوقف الالتقاط أولًا.",13,0xffb2bfd2));
        root.addView(text("يوجد زر إيقاف في الإشعار. قفل الهاتف أو إيقاف Android أو موت العملية قد ينهي المشاركة. قيود الصورة المحمية والصوت لا يتم تجاوزها. مزامنة الصوت والصورة والأداء ما زالا يحتاجان تطويرًا وتجربة فعلية.",13,0xff9cacc2));
        root.addView(text("0.2.0-alpha3 • لا ضمان لأداء أو توافق غير مختبر",12,0xff6f839e));render();
    }
    // USB power state only (a charger also counts), so this suggests the cable profile, never forces it.
    private boolean usbPlugged(){Intent battery=registerReceiver(null,new IntentFilter(Intent.ACTION_BATTERY_CHANGED));
        return battery!=null&&(battery.getIntExtra(BatteryManager.EXTRA_PLUGGED,0)&BatteryManager.BATTERY_PLUGGED_USB)!=0;}
    private void render(){if(status==null)return;CaptureFlow flow=CaptureService.flow;CaptureFlow.Phase p=flow.phase();status.setText(flow.detail());rendering=true;
        boolean busy=!flow.canStart();start.setEnabled(!busy);start.setAlpha(busy?.55f:1f);
        start.setText(p==CaptureFlow.Phase.CONSENT?"انتظار موافقة Android…":p==CaptureFlow.Phase.STARTING?"جارٍ بدء الالتقاط…":p==CaptureFlow.Phase.WAITING_PC?"الالتقاط نشط • الحاسوب غير متصل":p==CaptureFlow.Phase.WAITING_VIDEO?"الحاسوب متصل • في انتظار تأكيد الصورة":p==CaptureFlow.Phase.CONNECTED?"أكد الحاسوب عرض الصورة":p==CaptureFlow.Phase.STOPPING?"جارٍ الإيقاف…":"بدء التقاط الشاشة");
        stop.setEnabled(flow.active());restart.setEnabled(p==CaptureFlow.Phase.WAITING_PC||p==CaptureFlow.Phase.WAITING_VIDEO||p==CaptureFlow.Phase.CONNECTED);audio.setEnabled(!busy);quality.setEnabled(!busy);control.setEnabled(flow.canStart()||flow.active());
        CaptureService svc=CaptureService.active;if(svc!=null){control.setChecked(svc.controlEnabled);audio.setChecked(svc.audioRequested);if(quality.getSelectedItemPosition()!=svc.profile)quality.setSelection(svc.profile);String detail=flow.detail();if(!svc.codecDescription.isEmpty())detail+="\n"+svc.codecDescription;if(svc.audioUnavailable)detail+="\nتعذرت تهيئة الصوت الداخلي؛ الصورة لا تتوقف لهذا السبب";status.setText(detail);}
        boolean usb=usbPlugged();int selected=quality.getSelectedItemPosition();
        profileHint.setText(selected==3?(usb?"":"تنبيه: ملف «كابل / أصلي» مصمم لاتصال ADB عبر USB؛ عبر Wi-Fi قد يتقطع عند 50Mbps")
            :usb&&flow.canStart()?"يبدو أن الهاتف موصول بـ USB • جرّب ملف «كابل / أصلي» للدقة الكاملة حتى 120fps":"");
        profileHint.setVisibility(profileHint.getText().length()>0?View.VISIBLE:View.GONE);rendering=false;
        if(restartRequested&&flow.canStart()&&!CaptureService.cleanupRunning){restartRequested=false;handler.post(this::prepareCapture);}
    }
    @Override protected void onResume(){super.onResume();handler.removeCallbacks(refresh);handler.post(refresh);}
    @Override protected void onPause(){handler.removeCallbacks(refresh);super.onPause();}
    @Override protected void onSaveInstanceState(Bundle out){out.putBoolean("restartRequested",restartRequested);super.onSaveInstanceState(out);}
    @Override protected void onDestroy(){if(isFinishing()&&CaptureService.flow.phase()==CaptureFlow.Phase.CONSENT)CaptureService.flow.cancelConsent();super.onDestroy();}
    private void stopCapture(){CaptureService.flow.requestStop();boolean stopped=stopService(new Intent(this,CaptureService.class));if(!stopped&&CaptureService.active==null&&!CaptureService.cleanupRunning)CaptureService.flow.finishStop();render();}
    private void prepareCapture(){if(CaptureService.cleanupRunning||!CaptureService.flow.requestConsent()){render();return;}render();
        java.util.ArrayList<String> wanted=new java.util.ArrayList<>();if(audio.isChecked()&&checkSelfPermission(Manifest.permission.RECORD_AUDIO)!=PackageManager.PERMISSION_GRANTED)wanted.add(Manifest.permission.RECORD_AUDIO);
        if(Build.VERSION.SDK_INT>=33&&checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS)!=PackageManager.PERMISSION_GRANTED&&!preferences.getBoolean("notificationsAsked",false)){wanted.add(Manifest.permission.POST_NOTIFICATIONS);preferences.edit().putBoolean("notificationsAsked",true).apply();}
        if(!wanted.isEmpty()){requestPermissions(wanted.toArray(new String[0]),PERMISSIONS);return;}askScreen();}
    @Override public void onRequestPermissionsResult(int req,String[] p,int[] result){super.onRequestPermissionsResult(req,p,result);if(req==PERMISSIONS&&CaptureService.flow.phase()==CaptureFlow.Phase.CONSENT){if(audio.isChecked()&&checkSelfPermission(Manifest.permission.RECORD_AUDIO)!=PackageManager.PERMISSION_GRANTED)audio.setChecked(false);askScreen();}}
    private void askScreen(){try{MediaProjectionManager manager=(MediaProjectionManager)getSystemService(MEDIA_PROJECTION_SERVICE);Intent i=Build.VERSION.SDK_INT>=34?manager.createScreenCaptureIntent(MediaProjectionConfig.createConfigForDefaultDisplay()):manager.createScreenCaptureIntent();startActivityForResult(i,CAPTURE);}catch(RuntimeException e){CaptureService.flow.fail("تعذر فتح موافقة الشاشة: "+e.getClass().getSimpleName(),false);render();}}
    @Override protected void onActivityResult(int req,int result,Intent data){super.onActivityResult(req,result,data);if(req!=CAPTURE)return;if(result!=RESULT_OK||data==null){CaptureService.flow.cancelConsent();render();return;}
        if(CaptureService.flow.phase()!=CaptureFlow.Phase.CONSENT){if(CaptureService.flow.canStart())CaptureService.flow.fail("انتهت محاولة الموافقة السابقة؛ اضغط بدء لطلب مشاركة جديدة",false);render();return;}
        if(!CaptureService.flow.beginService()){render();return;}
        Intent service=new Intent(this,CaptureService.class).putExtra("grant",data).putExtra("result",result).putExtra("audio",audio.isChecked()).putExtra("control",control.isChecked()).putExtra("profile",quality.getSelectedItemPosition());
        try{startForegroundService(service);}catch(RuntimeException e){CaptureService.flow.fail("تعذر بدء خدمة الالتقاط: "+e.getClass().getSimpleName(),false);}render();
    }
}
