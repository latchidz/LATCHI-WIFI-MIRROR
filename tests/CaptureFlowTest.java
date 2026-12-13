import dz.latchi.wifimirror.CaptureFlow;
import dz.latchi.wifimirror.CaptureFlow.Phase;
public final class CaptureFlowTest {
    private static void ok(boolean value){if(!value)throw new AssertionError();}
    public static void main(String[] args){
        CaptureFlow f=new CaptureFlow();ok(f.canStart());ok(f.requestConsent());ok(!f.requestConsent());ok(!f.active());
        f.cancelConsent();ok(f.canStart());ok(!f.beginService());
        ok(f.requestConsent());ok(f.beginService());ok(!f.beginService());ok(f.active());ok(!f.canStart());
        f.receiver(true);ok(f.phase()==Phase.STARTING);f.captureReady();ok(f.phase()==Phase.WAITING_VIDEO);
        f.videoStarted();ok(f.phase()==Phase.WAITING_VIDEO&&f.detail().contains("بيانات الصورة"));f.videoDisplayed();ok(f.phase()==Phase.CONNECTED);f.receiver(false);ok(f.phase()==Phase.WAITING_PC&&f.active()&&!f.canStart());
        f.requestStop();ok(f.phase()==Phase.STOPPING);f.receiver(true);f.captureReady();ok(f.phase()==Phase.STOPPING);
        f.finishStop();ok(f.phase()==Phase.IDLE&&f.canStart());
        ok(f.requestConsent());ok(f.beginService());f.fail("encoder failed",true);ok(!f.canStart());f.note("wrong success");ok(f.detail().equals("encoder failed"));f.finishStop();ok(f.phase()==Phase.ERROR&&f.detail().equals("encoder failed"));
        ok(f.requestConsent());f.fail("service launch failed",false);ok(f.canStart());ok(f.phase()==Phase.ERROR);
        for(int i=0;i<10000;i++){ok(f.requestConsent());ok(!f.requestConsent());ok(f.beginService());f.captureReady();ok(f.phase()==Phase.WAITING_PC);f.receiver(true);ok(f.phase()==Phase.WAITING_VIDEO);f.videoDisplayed();ok(f.phase()==Phase.CONNECTED);f.requestStop();f.finishStop();ok(f.canStart());}
        System.out.println("PASS: capture/consent/receiver distinct states, duplicate taps, cancellation, cleanup and preserved errors; 10000 lifecycles");
    }
}
