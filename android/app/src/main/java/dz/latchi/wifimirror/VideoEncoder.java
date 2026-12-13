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

/** Surface-input AVC: never map or copy raw display frames onto the Java heap. */
final class VideoEncoder implements AutoCloseable {
    private final CaptureService owner;private final MediaProjection projection;private final SessionEndpoints endpoints;
    private final int maxSize,bitrate;private final AtomicBoolean sync=new AtomicBoolean(true);
    private volatile boolean running=true;private volatile Point requested;
    private Thread thread;private MediaCodec codec;private Surface surface;private VirtualDisplay display;
    private int width,height,screenWidth,screenHeight,generation,fps=60,dpi;
    private final DisplayManager displays;private final Handler callbackHandler;
    private final DisplayManager.DisplayListener listener=new DisplayManager.DisplayListener(){public void onDisplayAdded(int id){}public void onDisplayRemoved(int id){}public void onDisplayChanged(int id){if(id==Display.DEFAULT_DISPLAY)resize(realSize());}};
    VideoEncoder(CaptureService owner,MediaProjection projection,SessionEndpoints endpoints,int profile,Handler callbackHandler){
        this.owner=owner;this.projection=projection;this.endpoints=endpoints;this.callbackHandler=callbackHandler;
        maxSize=profile==1?1920:profile==2?1280:1600;bitrate=profile==1?16000000:profile==2?6000000:10000000;
        displays=(DisplayManager)owner.getSystemService(android.content.Context.DISPLAY_SERVICE);endpoints.requestSync=()->sync.set(true);
    }
    private Point realSize(){Display d=displays.getDisplay(Display.DEFAULT_DISPLAY);Point p=new Point();d.getRealSize(p);DisplayMetrics m=new DisplayMetrics();d.getRealMetrics(m);dpi=m.densityDpi;return p;}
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
        // A hardware codec is preferred, with an honest software fallback if no hardware configuration succeeds.
        outer:for(int pass=0;pass<2;pass++)for(MediaCodecInfo info:candidates){
            if(!info.isEncoder()||(pass==0&&!info.isHardwareAccelerated())||(pass==1&&info.isHardwareAccelerated()))continue;
            if(!Arrays.asList(info.getSupportedTypes()).contains(MediaFormat.MIMETYPE_VIDEO_AVC))continue;
            MediaCodec trial=null;try{
                MediaCodecInfo.CodecCapabilities caps=info.getCapabilitiesForType(MediaFormat.MIMETYPE_VIDEO_AVC);MediaCodecInfo.VideoCapabilities video=caps.getVideoCapabilities();
                int wa=video.getWidthAlignment(),ha=video.getHeightAlignment();width=Math.max(wa,targetW/wa*wa);height=Math.max(ha,targetH/ha*ha);
                if(!video.isSizeSupported(width,height))continue;
                fps=(int)Math.min(60,Math.floor(video.getSupportedFrameRatesFor(width,height).getUpper()));if(fps<15)continue;
                MediaFormat format=MediaFormat.createVideoFormat(MediaFormat.MIMETYPE_VIDEO_AVC,width,height);
                format.setInteger(MediaFormat.KEY_COLOR_FORMAT,MediaCodecInfo.CodecCapabilities.COLOR_FormatSurface);
                format.setInteger(MediaFormat.KEY_BIT_RATE,video.getBitrateRange().clamp(bitrate));format.setInteger(MediaFormat.KEY_FRAME_RATE,fps);format.setInteger(MediaFormat.KEY_I_FRAME_INTERVAL,1);
                format.setInteger(MediaFormat.KEY_MAX_B_FRAMES,0);format.setInteger(MediaFormat.KEY_PRIORITY,0);
                if(caps.getEncoderCapabilities().isBitrateModeSupported(MediaCodecInfo.EncoderCapabilities.BITRATE_MODE_CBR))format.setInteger(MediaFormat.KEY_BITRATE_MODE,MediaCodecInfo.EncoderCapabilities.BITRATE_MODE_CBR);
                // Optional encoder hints are not decoder-only KEY_LOW_LATENCY and not a latency guarantee.
                trial=MediaCodec.createByCodecName(info.getName());trial.configure(format,null,null,MediaCodec.CONFIGURE_FLAG_ENCODE);surface=trial.createInputSurface();trial.start();codec=trial;trial=null;
                owner.codecDescription=(info.isHardwareAccelerated()?"ترميز عتادي":"ترميز برمجي احتياطي")+" • "+width+"×"+height+" • طلب "+fps+" fps";
                break outer;
            }catch(Exception e){last=e;if(surface!=null){surface.release();surface=null;}}
            finally{if(trial!=null)trial.release();}
        }
        if(codec==null)throw new IOException("No compatible AVC encoder",last);
        if(display==null){display=projection.createVirtualDisplay("LATCHI authorized screen",width,height,dpi,DisplayManager.VIRTUAL_DISPLAY_FLAG_AUTO_MIRROR,surface,null,callbackHandler);if(display==null)throw new IOException("Projection display unavailable");}
        else {display.resize(width,height,dpi);display.setSurface(surface);} // Never reuse a grant to create a second VirtualDisplay.
        owner.captureReady();sync.set(true);
    }
    private byte[] bytes(ByteBuffer source){ByteBuffer b=source.duplicate();byte[] out=new byte[b.remaining()];b.get(out);return out;}
    private void config(MediaFormat f)throws IOException {
        ByteArrayOutputStream out=new ByteArrayOutputStream();
        for(String key:new String[]{"csd-0","csd-1"}){ByteBuffer b=f.getByteBuffer(key);if(b!=null)out.write(Wire.annexB(bytes(b)));}
        if(out.size()>0)endpoints.video.configure(new Wire.Packet(Wire.VIDEO_CONFIG,0,0,width,height,screenWidth,screenHeight,generation,out.toByteArray()));
    }
    private void run(){MediaCodec.BufferInfo info=new MediaCodec.BufferInfo();try{
        while(running){Point p=requested;if(p!=null){requested=null;if(codec==null||p.x!=screenWidth||p.y!=screenHeight)configure(p);}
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
