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
    private TextView status;private Switch audio,control;private Spinner quality;
    private final Runnable refresh=new Runnable(){@Override public void run(){if(status!=null)status.setText(CaptureService.state);handler.postDelayed(this,700);}};
    private int dp(int x){return (int)(x*getResources().getDisplayMetrics().density+.5f);}
    private TextView text(String s,int size,int color){TextView v=new TextView(this);v.setText(s);v.setTextSize(size);v.setTextColor(color);v.setPadding(0,dp(6),0,dp(6));return v;}
    private GradientDrawable box(int fill){GradientDrawable d=new GradientDrawable();d.setColor(fill);d.setCornerRadius(dp(18));return d;}
    private void button(LinearLayout parent,String label,View.OnClickListener callback,boolean main){Button b=new Button(this);b.setText(label);b.setTextColor(main?Color.rgb(10,30,37):Color.WHITE);b.setAllCaps(false);b.setBackground(box(main?0xff45dfc1:0xff25324a));LinearLayout.LayoutParams p=new LinearLayout.LayoutParams(-1,dp(54));p.topMargin=dp(10);parent.addView(b,p);b.setOnClickListener(callback);}
    @Override public void onCreate(Bundle saved){super.onCreate(saved);getWindow().setStatusBarColor(0xff0b1220);getWindow().setNavigationBarColor(0xff0b1220);
        ScrollView scroll=new ScrollView(this);scroll.setBackgroundColor(0xff0b1220);LinearLayout root=new LinearLayout(this);root.setOrientation(LinearLayout.VERTICAL);root.setPadding(dp(24),dp(22),dp(24),dp(28));root.setLayoutDirection(View.LAYOUT_DIRECTION_RTL);scroll.addView(root);setContentView(scroll);
        TextView brand=text("LATCHI",16,0xff45dfc1);brand.setTypeface(Typeface.DEFAULT,Typeface.BOLD);brand.setLetterSpacing(.15f);root.addView(brand);
        TextView title=text("شاشتك، بلا كابل",30,Color.WHITE);title.setTypeface(Typeface.DEFAULT,Typeface.BOLD);root.addView(title);
        root.addView(text("صورة + صوت داخلي + تحكّم • على نفس Wi-Fi فقط",14,0xff9cacc2));
        status=text(CaptureService.state,16,0xff45dfc1);status.setPadding(dp(18),dp(16),dp(18),dp(16));status.setBackground(box(0xff172339));root.addView(status);
        root.addView(text("الإقران الأول بلا كتابة كود",19,Color.WHITE));
        root.addView(text("افتح تطبيق Windows واضغط «إقران QR». فعّل التصحيح اللاسلكي من خيارات المطوّر، ثم اختر «الإقران باستخدام رمز QR» وامسح الرمز بكاميرا النظام. بعد ذلك يُكتشف الهاتف المقترن تلقائيًا إذا سمحت الشبكة بذلك.",14,0xffb2bfd2));
        button(root,"فتح خيارات المطوّر",v->{try{startActivity(new Intent(Settings.ACTION_APPLICATION_DEVELOPMENT_SETTINGS));}catch(ActivityNotFoundException e){startActivity(new Intent(Settings.ACTION_SETTINGS));}},false);
        root.addView(text("تثق بالحاسوب؟",17,Color.WHITE));root.addView(text("الإقران الرسمي يمنح الحاسوب صلاحيات تصحيح واسعة. يمكنك حذفه من: التصحيح اللاسلكي ← الأجهزة المقترنة ← نسيان. الإقران وحده لا يبدأ بث الشاشة.",13,0xff9cacc2));
        audio=new Switch(this);audio.setText("إرسال صوت التطبيقات المسموح بالتقاطه");audio.setTextColor(Color.WHITE);audio.setChecked(true);root.addView(audio);
        control=new Switch(this);control.setText("السماح بتحكّم الحاسوب خلال هذه الجلسة");control.setTextColor(Color.WHITE);control.setChecked(true);root.addView(control);control.setOnCheckedChangeListener((b,enabled)->{CaptureService svc=CaptureService.active;if(svc!=null)svc.allowControl(enabled);});
        quality=new Spinner(this);String[] profiles={"متوازن • حتى 1600 / 60 / 10 Mbps","جودة أعلى • حتى 1920 / 60 / 16 Mbps","شبكة أبطأ • حتى 1280 / 60 / 6 Mbps"};ArrayAdapter<String> adapter=new ArrayAdapter<>(this,android.R.layout.simple_spinner_dropdown_item,profiles);quality.setAdapter(adapter);root.addView(quality);
        button(root,"بدء مشاركة الشاشة",v->prepareCapture(),true);
        button(root,"إيقاف البث والتحكّم",v->stopService(new Intent(this,CaptureService.class)),false);
        root.addView(text("يمكنك فتح لعبة أو تطبيق آخر بعد الموافقة؛ خدمة البث تبقى ظاهرة في الإشعارات. قفل الهاتف أو إيقاف Android للمشاركة ينهي الجلسة. بعض التطبيقات تمنع الصورة المحمية أو الصوت. لا نلتقط الميكروفون.",13,0xff9cacc2));
        root.addView(text("نسخة تطوير 0.1.0-alpha1 • الأداء وتوافق ColorOS/Windows 8 يحتاجان تجربة فعلية.",12,0xff6f839e));
    }
    @Override protected void onResume(){super.onResume();handler.post(refresh);}
    @Override protected void onPause(){handler.removeCallbacks(refresh);super.onPause();}
    private void prepareCapture(){if(CaptureService.active!=null){Toast.makeText(this,"الجلسة جارية؛ أوقفها قبل بدء جلسة جديدة",Toast.LENGTH_SHORT).show();return;}
        java.util.ArrayList<String> wanted=new java.util.ArrayList<>();if(audio.isChecked()&&checkSelfPermission(Manifest.permission.RECORD_AUDIO)!=PackageManager.PERMISSION_GRANTED)wanted.add(Manifest.permission.RECORD_AUDIO);
        if(Build.VERSION.SDK_INT>=33&&checkSelfPermission(Manifest.permission.POST_NOTIFICATIONS)!=PackageManager.PERMISSION_GRANTED)wanted.add(Manifest.permission.POST_NOTIFICATIONS);
        if(!wanted.isEmpty()){requestPermissions(wanted.toArray(new String[0]),PERMISSIONS);return;}askScreen();}
    @Override public void onRequestPermissionsResult(int req,String[] p,int[] result){super.onRequestPermissionsResult(req,p,result);if(req==PERMISSIONS){if(audio.isChecked()&&checkSelfPermission(Manifest.permission.RECORD_AUDIO)!=PackageManager.PERMISSION_GRANTED)audio.setChecked(false);askScreen();}}
    private void askScreen(){MediaProjectionManager manager=(MediaProjectionManager)getSystemService(MEDIA_PROJECTION_SERVICE);Intent i=Build.VERSION.SDK_INT>=34?manager.createScreenCaptureIntent(MediaProjectionConfig.createConfigForDefaultDisplay()):manager.createScreenCaptureIntent();startActivityForResult(i,CAPTURE);}
    @Override protected void onActivityResult(int req,int result,Intent data){super.onActivityResult(req,result,data);if(req!=CAPTURE||result!=RESULT_OK||data==null)return;
        Intent service=new Intent(this,CaptureService.class).putExtra("grant",data).putExtra("result",result).putExtra("audio",audio.isChecked()).putExtra("control",control.isChecked()).putExtra("profile",quality.getSelectedItemPosition());startForegroundService(service);
    }
}
