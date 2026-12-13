package dz.latchi.wifimirror;

/** Pure Java lifecycle model: active capture is not proof of a connected computer. */
public final class CaptureFlow {
    public enum Phase { IDLE, CONSENT, STARTING, WAITING_PC, WAITING_VIDEO, CONNECTED, STOPPING, ERROR }
    private Phase phase=Phase.IDLE;
    private boolean captureReady,receiver,video,displayed;
    private String detail="جاهز • اقترن من الحاسوب بـ QR أو كود الاقتران ثم ابدأ الالتقاط";
    private String failure;
    public synchronized Phase phase(){return phase;}
    public synchronized String detail(){return detail;}
    public synchronized boolean canStart(){return phase==Phase.IDLE||phase==Phase.ERROR;}
    public synchronized boolean active(){return phase==Phase.STARTING||phase==Phase.WAITING_PC||phase==Phase.WAITING_VIDEO||phase==Phase.CONNECTED;}
    public synchronized boolean requestConsent(){
        if(!canStart())return false;
        phase=Phase.CONSENT;failure=null;receiver=false;video=false;displayed=false;captureReady=false;
        detail="في انتظار موافقتك في شاشة Android • الالتقاط لم يبدأ بعد";return true;
    }
    public synchronized void cancelConsent(){if(phase==Phase.CONSENT){phase=Phase.IDLE;detail="أُلغيت الموافقة • يمكنك البدء من جديد";}}
    public synchronized boolean beginService(){if(phase!=Phase.CONSENT)return false;phase=Phase.STARTING;detail="جارٍ تهيئة التقاط الشاشة • لم يتصل الحاسوب بعد";return true;}
    public synchronized void captureReady(){if(!active())return;captureReady=true;connectionMessage();}
    public synchronized void receiver(boolean connected){if(!active())return;receiver=connected;if(!connected){video=false;displayed=false;}connectionMessage();}
    public synchronized void videoStarted(){if(!active()||!receiver)return;video=true;connectionMessage();}
    public synchronized void videoDisplayed(){if(!active()||!receiver)return;displayed=true;connectionMessage();}
    private void connectionMessage(){
        if(!captureReady){phase=Phase.STARTING;detail=receiver?"الحاسوب متصل • جارٍ تهيئة المرمّز":"جارٍ تهيئة الالتقاط • الحاسوب غير متصل";return;}
        phase=receiver?(displayed?Phase.CONNECTED:Phase.WAITING_VIDEO):Phase.WAITING_PC;
        detail=receiver?(displayed?"متصل • أكد الحاسوب عرض أول إطار من الشاشة":video?"أُرسلت بيانات الصورة • في انتظار تأكيد عرضها من الحاسوب":"الحاسوب متصل • في انتظار بدء مسار الصورة"):
            "التقاط الشاشة نشط، لكن الحاسوب غير متصل • أكمل اتصال الحاسوب؛ لا تضغط بدء مرة أخرى";
    }
    public synchronized void note(String message){if(active())detail=message;}
    public synchronized void requestStop(){if(phase==Phase.CONSENT){cancelConsent();return;}if(active()){phase=Phase.STOPPING;detail="جارٍ إيقاف الالتقاط والتحكّم…";}}
    public synchronized void fail(String message,boolean cleanupRequired){failure=message;detail=message;phase=cleanupRequired?Phase.STOPPING:Phase.ERROR;}
    public synchronized void finishStop(){
        captureReady=false;receiver=false;video=false;displayed=false;
        if(failure!=null){phase=Phase.ERROR;detail=failure;}
        else {phase=Phase.IDLE;detail="توقف الالتقاط والتحكّم • يمكنك بدء جلسة جديدة";}
    }
}
