package dz.latchi.wifimirror;

import android.app.*;
import android.content.*;
import android.content.pm.ServiceInfo;
import android.graphics.Point;
import android.media.projection.*;
import android.os.*;
import java.util.concurrent.atomic.AtomicBoolean;

public final class CaptureService extends Service {
    static volatile CaptureService active;
    static volatile String state="جاهز • امسح QR من إعدادات التصحيح اللاسلكي ثم ابدأ المشاركة";
    volatile String codecDescription="";volatile boolean audioUnavailable=false;
    private static final String CHANNEL="latchi_wifi_projection";private static final int NOTICE=3101;
    private final AtomicBoolean stopping=new AtomicBoolean(false);
    private final Handler main=new Handler(Looper.getMainLooper());
    private MediaProjection projection;private SessionEndpoints endpoints;private VideoEncoder video;private PlaybackAudio audio;
    private final MediaProjection.Callback projectionCallback=new MediaProjection.Callback(){
        @Override public void onStop(){main.post(()->stopSelf());}
        @Override public void onCapturedContentResize(int w,int h){VideoEncoder v=video;if(v!=null)v.resize(new Point(w,h));}
    };
    @Override public void onCreate(){super.onCreate();NotificationManager n=getSystemService(NotificationManager.class);n.createNotificationChannel(new NotificationChannel(CHANNEL,"مشاركة الشاشة النشطة",NotificationManager.IMPORTANCE_LOW));}
    private Notification notification(){
        Intent stop=new Intent(this,CaptureService.class).setAction("STOP");PendingIntent stopIntent=PendingIntent.getService(this,2,stop,PendingIntent.FLAG_UPDATE_CURRENT|PendingIntent.FLAG_IMMUTABLE);
        PendingIntent open=PendingIntent.getActivity(this,1,new Intent(this,MainActivity.class),PendingIntent.FLAG_UPDATE_CURRENT|PendingIntent.FLAG_IMMUTABLE);
        return new Notification.Builder(this,CHANNEL).setSmallIcon(dz.latchi.wifimirror.R.drawable.ic_mirror).setContentTitle("LATCHI • مشاركة الشاشة مفعّلة").setContentText(state).setContentIntent(open).setOngoing(true).setOnlyAlertOnce(true).addAction(new Notification.Action.Builder(null,"إيقاف البث والتحكّم",stopIntent).build()).build();
    }
    void setState(String s){state=s;main.post(()->{if(active==this&&!stopping.get())getSystemService(NotificationManager.class).notify(NOTICE,notification());});}
    void fail(String s){setState(s);main.post(()->stopSelf());}
    void allowControl(boolean yes){SessionEndpoints e=endpoints;if(e!=null)e.control(yes);}
    @Override public int onStartCommand(Intent intent,int flags,int startId){
        if(intent==null||"STOP".equals(intent.getAction())){stopSelf();return START_NOT_STICKY;}
        if(active==this)return START_NOT_STICKY;
        Intent grant=intent.getParcelableExtra("grant");if(grant==null){stopSelf();return START_NOT_STICKY;}
        active=this;state="المشاركة مفعّلة • في انتظار الحاسوب المقترن";
        // Required order: the activity's consent result, projection FGS, then getMediaProjection, then one VirtualDisplay.
        startForeground(NOTICE,notification(),ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION);
        try{
            MediaProjectionManager manager=(MediaProjectionManager)getSystemService(MEDIA_PROJECTION_SERVICE);
            projection=manager.getMediaProjection(intent.getIntExtra("result",Activity.RESULT_CANCELED),grant);
            projection.registerCallback(projectionCallback,main);
            endpoints=new SessionEndpoints(this,intent.getBooleanExtra("control",true));
            video=new VideoEncoder(this,projection,endpoints,intent.getIntExtra("profile",0),main);video.start();
            if(intent.getBooleanExtra("audio",true)){audio=new PlaybackAudio(this,projection,endpoints);audio.start();}
        }catch(Exception e){fail("تعذّر بدء المشاركة: "+e.getClass().getSimpleName());}
        return START_NOT_STICKY; // A grant must never be replayed after process death.
    }
    @Override public void onDestroy(){if(stopping.compareAndSet(false,true)){
        active=null;if(endpoints!=null)endpoints.close();if(audio!=null)audio.close();if(video!=null)video.close();
        if(projection!=null){projection.unregisterCallback(projectionCallback);projection.stop();projection=null;}
        stopForeground(STOP_FOREGROUND_REMOVE);state="انتهت المشاركة • ابدأ جلسة جديدة عند الحاجة";
    }super.onDestroy();}
    @Override public IBinder onBind(Intent intent){return null;}
}
