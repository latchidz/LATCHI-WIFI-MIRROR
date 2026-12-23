package dz.latchi.wifimirror;

import android.graphics.Point;
import android.hardware.display.*;
import android.media.*;
import android.media.projection.MediaProjection;
import android.os.*;
import android.util.DisplayMetrics;
import android.view.*;
import java.io.*;
import java.nio.ByteBuffer;
import java.util.Arrays;
import java.util.concurrent.atomic.AtomicBoolean;
import java.util.concurrent.atomic.AtomicInteger;

/** Surface-input AVC: never map or copy raw display frames onto the Java heap. */
final class VideoEncoder implements AutoCloseable {
    private final CaptureService owner;private final MediaProjection projection;private final SessionEndpoints endpoints;
    // Profile 3 is Cable/Native: uncapped native resolution, display refresh up to 120 fps, 50 Mbps.
    private final boolean cable;private final int maxSize,targetBitrate;
    private volatile int currentBitrate,clampedTargetBitrate;private volatile float displayMaxRefresh;
    private final AtomicBoolean sync=new AtomicBoolean(true);
    private final AtomicInteger congestionEvents=new AtomicInteger();
    private int congestionCount;private long congestionWindowStart,lastCongestionAt,lastStepDownAt,lastStepUpAt;
    private String descriptionBase="";
    private volatile boolean running=true;private volatile Point requested;
    private Thread thread;private MediaCodec codec;private Surface surface;private VirtualDisplay display;
    private int width,height,screenWidth,screenHeight,generation,fps=60,dpi;
    private final DisplayManager displays;private final Handler callbackHandler;
    private final DisplayManager.DisplayListener listener=new DisplayManager.DisplayListener(){public void onDisplayAdded(int id){}public void onDisplayRemoved(int id){}public void onDisplayChanged(int id){if(id==Display.DEFAULT_DISPLAY)resize(realSize());}};
    VideoEncoder(CaptureService owner,MediaProjection projection,SessionEndpoints endpoints,int profile,Handler callbackHandler){
        this.owner=owner;this.projection=projection;this.endpoints=endpoints;this.callbackHandler=callbackHandler;
        cable=profile==3;
        maxSize=cable?Integer.MAX_VALUE:profile==1?1920:profile==2?1280:1600;
        targetBitrate=cable?50000000:profile==1?16000000:profile==2?6000000:10000000;
        currentBitrate=clampedTargetBitrate=targetBitrate;
        displays=(DisplayManager)owner.getSystemService(android.content.Context.DISPLAY_SERVICE);
        endpoints.requestSync=()->sync.set(true);
        endpoints.onCongestion=congestionEvents::incrementAndGet;
    }
    private Point realSize(){Display d=displays.getDisplay(Display.DEFAULT_DISPLAY);Point p=new Point();d.getRealSize(p);DisplayMetrics m=new DisplayMetrics();d.getRealMetrics(m);dpi=m.densityDpi;
        // Highest refresh the panel supports (stable across LTPO rate switching), for the cable profile.
        float refresh=d.getRefreshRate();for(Display.Mode mode:d.getSupportedModes())refresh=Math.max(refresh,mode.getRefreshRate());displayMaxRefresh=refresh;return p;}
    void resize(Point point){if(point!=null&&point.x>0&&point.y>0)requested=point;}
    void start(){requested=realSize();displays.registerDisplayListener(listener,callbackHandler);thread=new Thread(this::run,"LWM hardware AVC");thread.start();}
    private void configure(Point physical)throws IOException {
        if(display!=null)display.setSurface(null);
        if(codec!=null){try{codec.stop();}catch(IllegalStateException ignored){}codec.release();codec=null;}
        if(surface!=null){surface.release();surface=null;}
        screenWidth=physical.x;screenHeight=physical.y;generation++;
        double scale=Math.min(1.0,(double)maxSize/Math.max(screenWidth,screenHeight));
        int targetW=Math.max(2,((int)(screenWidth*scale))&~1),targetH=Math.max(2,((int)(screenHeight*scale))&~1);
        MediaCodecInfo[] candidates=new MediaCodecList(MediaCodecList.REGULAR_CODECS).getCodecInfos();Exception last=null;
        int desiredFps=cable?Math.max(30,Math.min(120,Math.round(displayMaxRefresh>0?displayMaxRefresh:120))):60;
        // Pass order: hardware at exact size, hardware scaled to fit its limits, then the same for
        // software. The scaled passes keep Cable/Native working on encoders that cap below native size.
        outer:for(int pass=0;pass<4;pass++){
            boolean hardware=pass<2,exact=(pass%2==0);
            for(MediaCodecInfo info:candidates){
                if(!info.isEncoder()||info.isHardwareAccelerated()!=hardware)continue;
                if(!Arrays.asList(info.getSupportedTypes()).contains(MediaFormat.MIMETYPE_VIDEO_AVC))continue;
                try{
                    MediaCodecInfo.CodecCapabilities caps=info.getCapabilitiesForType(MediaFormat.MIMETYPE_VIDEO_AVC);MediaCodecInfo.VideoCapabilities video=caps.getVideoCapabilities();
                    int wa=video.getWidthAlignment(),ha=video.getHeightAlignment();
                    int w=targetW,h=targetH;
                    if(!exact){double fit=Math.min(1.0,Math.min((double)video.getSupportedWidths().getUpper()/targetW,(double)video.getSupportedHeights().getUpper()/targetH));w=(int)(targetW*fit);h=(int)(targetH*fit);}
                    width=Math.max(wa,w/wa*wa);height=Math.max(ha,h/ha*ha);
                    if(!video.isSizeSupported(width,height))continue;
                    fps=(int)Math.min(desiredFps,Math.floor(video.getSupportedFrameRatesFor(width,height).getUpper()));if(fps<15)continue;
                    // Only committed on success, so a failed candidate cannot shrink the adapted rate.
                    int candidateTarget=video.getBitrateRange().clamp(targetBitrate);
                    int candidateCurrent=video.getBitrateRange().clamp(currentBitrate);
                    // Variant 0 adds optional latency/color hints; if this codec's configure rejects
                    // them, variant 1 retries the same codec without them instead of losing it.
                    for(int variant=0;variant<2&&codec==null;variant++){
                        MediaCodec trial=null;try{
                            MediaFormat format=MediaFormat.createVideoFormat(MediaFormat.MIMETYPE_VIDEO_AVC,width,height);
                            format.setInteger(MediaFormat.KEY_COLOR_FORMAT,MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface);
                            format.setInteger(MediaFormat.KEY_BIT_RATE,candidateCurrent);format.setInteger(MediaFormat.KEY_FRAME_RATE,fps);
                            // Long GOP: keyframes are forced on demand (new client, congestion, resize).
                            format.setInteger(MediaFormat.KEY_I_FRAME_INTERVAL,10);
                            format.setInteger(MediaFormat.KEY_MAX_B_FRAMES,0);format.setInteger(MediaFormat.KEY_PRIORITY,0);
                            if(caps.getEncoderCapabilities().isBitrateModeSupported(MediaCodecInfo.EncoderCapabilities.BITRATE_MODE_CBR))format.setInteger(MediaFormat.KEY_BITRATE_MODE,MediaCodecInfo.EncoderCapabilities.BITRATE_MODE_CBR);
                            if(variant==0){
                                if(Build.VERSION.SDK_INT>=30)format.setInteger(MediaFormat.KEY_LATENCY,1);
                                format.setInteger(MediaFormat.KEY_COLOR_STANDARD,MediaFormat.COLOR_STANDARD_BT709);
                                format.setInteger(MediaFormat.KEY_COLOR_RANGE,MediaFormat.COLOR_RANGE_FULL);
                                format.setInteger(MediaFormat.KEY_COLOR_TRANSFER,MediaFormat.COLOR_TRANSFER_SDR_VIDEO);
                            }
                            trial=MediaCodec.createByCodecName(info.getName());trial.configure(format,null,null,MediaCodec.CONFIGURE_FLAG_ENCODE);surface=trial.createInputSurface();trial.start();codec=trial;trial=null;
                        }catch(Exception e){last=e;if(surface!=null){surface.release();surface=null;}
                            if(trial!=null){try{trial.stop();}catch(Exception ignored){}trial.release();}}
                    }
                    if(codec==null)continue;
                    clampedTargetBitrate=candidateTarget;currentBitrate=candidateCurrent;
                    descriptionBase=(hardware?"ترميز عتادي":"ترميز برمجي احتياطي")+" • "+width+"×"+height+" • طلب "+fps+" fps";updateDescription();
                    break outer;
                }catch(Exception e){last=e;if(surface!=null){surface.release();surface=null;}}
            }
        }
        if(codec==null)throw new IOException("No compatible AVC encoder",last);
        if(display==null){display=projection.createVirtualDisplay("LATCHI authorized screen",width,height,dpi,DisplayManager.VIRTUAL_DISPLAY_FLAG_AUTO_MIRROR,surface,null,callbackHandler);if(display==null)throw new IOException("Projection display unavailable");}
        else {display.resize(width,height,dpi);display.setSurface(surface);} // Never reuse a grant to create a second VirtualDisplay.
        owner.captureReady();sync.set(true);
    }
    private void updateDescription(){
        if(!descriptionBase.isEmpty())owner.codecDescription=descriptionBase+String.format(java.util.Locale.ROOT," • %.1f Mbps",currentBitrate/1000000.0);
    }
    /**
     * Adaptive bitrate, driven by SessionEndpoints queue-overflow (GOP-drop) events and applied
     * only on the encoder thread. A single transient reset just drops the GOP and requests a sync
     * frame; repeated resets within 3 s step the rate down 25% (floor 40% of the profile target,
     * at most one step per 2 s). After 8 s without congestion it recovers in ~12.5% steps every 4 s.
     */
    private void adaptBitrate(){
        long now=SystemClock.elapsedRealtime();
        int events=congestionEvents.getAndSet(0);
        if(events>0){
            if(now-congestionWindowStart>3000){congestionWindowStart=now;congestionCount=0;}
            congestionCount+=events;lastCongestionAt=now;
            int floor=clampedTargetBitrate*2/5;
            if(congestionCount>=2&&now-lastStepDownAt>=2000&&currentBitrate>floor){
                applyBitrate(Math.max(floor,currentBitrate*3/4));congestionCount=0;congestionWindowStart=now;lastStepDownAt=now;
            }
        }else if(currentBitrate<clampedTargetBitrate&&lastCongestionAt>0&&now-lastCongestionAt>=8000&&now-lastStepUpAt>=4000){
            applyBitrate(Math.min(clampedTargetBitrate,currentBitrate+Math.max(500000,currentBitrate/8)));lastStepUpAt=now;
        }
    }
    private void applyBitrate(int bitrate){
        if(bitrate==currentBitrate)return;currentBitrate=bitrate;updateDescription();
        MediaCodec active=codec;if(active==null)return;
        try{Bundle b=new Bundle();b.putInt(MediaCodec.PARAMETER_KEY_VIDEO_BITRATE,bitrate);active.setParameters(b);}
        catch(IllegalStateException ignored){/* Reconfiguring; the new format carries currentBitrate. */}
    }
    private byte[] bytes(ByteBuffer source){ByteBuffer b=source.duplicate();byte[] out=new byte[b.remaining()];b.get(out);return out;}
    private void config(MediaFormat f)throws IOException {
        ByteArrayOutputStream out=new ByteArrayOutputStream();
        for(String key:new String[]{"csd-0","csd-1"}){ByteBuffer b=f.getByteBuffer(key);if(b!=null)out.write(Wire.annexB(bytes(b)));}
        if(out.size()>0)endpoints.video.configure(new Wire.Packet(Wire.VIDEO_CONFIG,0,0,width,height,screenWidth,screenHeight,generation,out.toByteArray()));
    }
    private void run(){MediaCodec.BufferInfo info=new MediaCodec.BufferInfo();try{
        while(running){Point p=requested;if(p!=null){requested=null;if(codec==null||p.x!=screenWidth||p.y!=screenHeight)configure(p);}
            adaptBitrate();
            if(sync.getAndSet(false)){Bundle b=new Bundle();b.putInt(MediaCodec.PARAMETER_KEY_REQUEST_SYNC_FRAME,0);codec.setParameters(b);}
            int index=codec.dequeueOutputBuffer(info,10000);
            if(index==MediaCodec.INFO_OUTPUT_FORMAT_CHANGED){config(codec.getOutputFormat());continue;}
            if(index<0)continue;
            try{if(info.size<=0)continue;if(info.size>Wire.MAX_VIDEO)throw new IOException("Encoded access unit exceeds bound");
                ByteBuffer buffer=codec.getOutputBuffer(index);if(buffer==null)continue;buffer.position(info.offset);buffer.limit(info.offset+info.size);byte[] data=Wire.annexB(bytes(buffer));
                if((info.flags&MediaCodec.BUFFER_FLAG_CODEC_CONFIG)!=0){endpoints.video.configure(new Wire.Packet(Wire.VIDEO_CONFIG,0,0,width,height,screenWidth,screenHeight,generation,data));continue;}
                int flags=(info.flags&MediaCodec.BUFFER_FLAG_KEY_FRAME)!=0?Wire.KEY:0;
                endpoints.video.offer(new Wire.Packet(Wire.VIDEO,flags,info.presentationTimeUs,width,height,screenWidth,screenHeight,generation,data));
            }finally{codec.releaseOutputBuffer(index,false);}
        }
    }catch(Exception e){if(running)owner.fail("تعذّر ترميز الشاشة: "+e.getClass().getSimpleName());}
    finally{if(display!=null){display.release();display=null;}if(codec!=null){try{codec.stop();}catch(Exception ignored){}codec.release();codec=null;}if(surface!=null){surface.release();surface=null;}}}
    @Override public void close(){running=false;displays.unregisterDisplayListener(listener);if(thread!=null&&thread!=Thread.currentThread())try{thread.join();}catch(InterruptedException e){Thread.currentThread().interrupt();}}
}
