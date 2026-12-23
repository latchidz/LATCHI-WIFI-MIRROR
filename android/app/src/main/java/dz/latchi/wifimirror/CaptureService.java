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
    static volatile boolean cleanupRunning;
    static final CaptureFlow flow=new CaptureFlow();
    volatile String codecDescription="";volatile boolean audioUnavailable=false,controlEnabled=true,audioRequested;volatile int profile;
    private static final String CHANNEL="latchi_wifi_projection";private static final int NOTICE=3101;
    private final AtomicBoolean stopping=new AtomicBoolean(false);
    private final Handler main=new Handler(Looper.getMainLooper());
    private MediaProjection projection;private SessionEndpoints endpoints;private VideoEncoder video;private PlaybackAudio audio;
    private final MediaProjection.Callback projectionCallback=new MediaProjection.Callback(){
        @Override public void onStop(){main.post(()->stopSelf());}
        @Override public void onCapturedContentResize(int w,int h){VideoEncoder v=video;if(v!=null)v.resize(new Point(w,h));}
    };
    @Override public void onCreate(){super.onCreate();getSystemService(NotificationManager.class).createNotificationChannel(new NotificationChannel(CHANNEL,"مشاركة الشاشة النشطة",NotificationManager.IMPORTANCE_LOW));}
    private Notification notification(){
        PendingIntent stop=PendingIntent.getService(this,2,new Intent(this,CaptureService.class).setAction("STOP"),PendingIntent.FLAG_UPDATE_CURRENT|PendingIntent.FLAG_IMMUTABLE);
        PendingIntent open=PendingIntent.getActivity(this,1,new Intent(this,MainActivity.class),PendingIntent.FLAG_UPDATE_CURRENT|PendingIntent.FLAG_IMMUTABLE);
        return new Notification.Builder(this,CHANNEL).setSmallIcon(R.drawable.ic_mirror).setContentTitle("LATCHI • التقاط الشاشة").setContentText(flow.detail()).setContentIntent(open).setOngoing(true).setOnlyAlertOnce(true).addAction(new Notification.Action.Builder(null,"إيقاف الالتقاط والتحكّم",stop).build()).build();
    }
    private void changed(){main.post(()->{if(active==this&&!stopping.get())getSystemService(NotificationManager.class).notify(NOTICE,notification());});}
    void setState(String s){flow.note(s);changed();}
    void captureReady(){if(stopping.get())return;flow.captureReady();changed();}
    void receiver(boolean connected){if(stopping.get())return;flow.receiver(connected);changed();}
    void videoStarted(){if(stopping.get())return;flow.videoStarted();changed();}
    void videoDisplayed(){if(stopping.get())return;flow.videoDisplayed();changed();}
    void fail(String s){if(stopping.get())return;flow.fail(s,true);changed();main.post(()->stopSelf());}
    void allowControl(boolean yes){controlEnabled=yes;SessionEndpoints e=endpoints;if(e!=null)e.control(yes);}
    @Override public int onStartCommand(Intent intent,int flags,int startId){
        if(intent==null||"STOP".equals(intent.getAction())){flow.requestStop();stopSelf();return START_NOT_STICKY;}
        if(active==this)return START_NOT_STICKY;
        Intent grant=intent.getParcelableExtra("grant");if(grant==null){flow.fail("لم يصل تصريح التقاط صالح؛ ابدأ موافقة جديدة",true);stopSelf();return START_NOT_STICKY;}
        active=this;controlEnabled=intent.getBooleanExtra("control",true);audioRequested=intent.getBooleanExtra("audio",true);profile=Math.max(0,Math.min(3,intent.getIntExtra("profile",0)));
        try{
            // Consent -> visible projection FGS -> projection token -> callback -> one VirtualDisplay.
            startForeground(NOTICE,notification(),ServiceInfo.FOREGROUND_SERVICE_TYPE_MEDIA_PROJECTION);
            MediaProjectionManager manager=(MediaProjectionManager)getSystemService(MEDIA_PROJECTION_SERVICE);
            projection=manager.getMediaProjection(intent.getIntExtra("result",Activity.RESULT_CANCELED),grant);
            projection.registerCallback(projectionCallback,main);
            endpoints=new SessionEndpoints(this,controlEnabled,profile==3);
            video=new VideoEncoder(this,projection,endpoints,profile,main);video.start();
            if(audioRequested){audio=new PlaybackAudio(this,projection,endpoints);audio.start();}
        }catch(Exception e){fail("فشل بدء التقاط الشاشة: "+e.getClass().getSimpleName());}
        return START_NOT_STICKY;
    }
    @Override public void onDestroy(){if(stopping.compareAndSet(false,true)){
        cleanupRunning=true;flow.requestStop();if(active==this)active=null;
        if(endpoints!=null)endpoints.close();
        if(projection!=null){try{projection.unregisterCallback(projectionCallback);projection.stop();}catch(RuntimeException ignored){}projection=null;}
        stopForeground(STOP_FOREGROUND_REMOVE);
        // Do not block the activity/UI thread waiting for codec/audio worker joins.
        Thread cleanup=new Thread(()->{try{if(audio!=null)audio.close();}catch(RuntimeException ignored){}try{if(video!=null)video.close();}catch(RuntimeException ignored){}finally{main.post(()->{cleanupRunning=false;flow.finishStop();});}},"LWM capture cleanup");cleanup.start();
    }super.onDestroy();}
    @Override public IBinder onBind(Intent intent){return null;}
}
