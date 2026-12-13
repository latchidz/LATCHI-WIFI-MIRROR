package dz.latchi.wifimirror;

import android.Manifest;
import android.annotation.SuppressLint;
import android.content.pm.PackageManager;
import android.media.*;
import android.media.projection.MediaProjection;
import android.os.*;
import java.nio.*;
import java.util.Arrays;

final class PlaybackAudio implements AutoCloseable {
    private final CaptureService owner;private final MediaProjection projection;private final SessionEndpoints endpoints;
    private volatile boolean running=true;private Thread thread;private volatile AudioRecord activeRecord;
    PlaybackAudio(CaptureService owner,MediaProjection projection,SessionEndpoints endpoints){this.owner=owner;this.projection=projection;this.endpoints=endpoints;}
    void start(){thread=new Thread(this::run,"LWM internal playback audio");thread.start();}
    @SuppressLint("MissingPermission")
    private void run(){AudioRecord record=null;try{
        if(owner.checkSelfPermission(Manifest.permission.RECORD_AUDIO)!=PackageManager.PERMISSION_GRANTED)return;
        android.os.Process.setThreadPriority(android.os.Process.THREAD_PRIORITY_AUDIO);
        AudioPlaybackCaptureConfiguration config=new AudioPlaybackCaptureConfiguration.Builder(projection).addMatchingUsage(AudioAttributes.USAGE_MEDIA).addMatchingUsage(AudioAttributes.USAGE_GAME).addMatchingUsage(AudioAttributes.USAGE_UNKNOWN).build();
        AudioFormat format=new AudioFormat.Builder().setEncoding(AudioFormat.ENCODING_PCM_16BIT).setSampleRate(48000).setChannelMask(AudioFormat.CHANNEL_IN_STEREO).build();
        int chunk=1920,min=AudioRecord.getMinBufferSize(48000,AudioFormat.CHANNEL_IN_STEREO,AudioFormat.ENCODING_PCM_16BIT);if(min<=0)throw new IllegalStateException("Playback format unavailable");
        record=new AudioRecord.Builder().setAudioFormat(format).setBufferSizeInBytes(Math.max(min,chunk*4)).setAudioPlaybackCaptureConfig(config).build();
        if(record.getState()!=AudioRecord.STATE_INITIALIZED)throw new IllegalStateException("Playback capture unavailable");
        byte[] description=ByteBuffer.allocate(8).order(ByteOrder.BIG_ENDIAN).putInt(48000).putShort((short)2).putShort((short)16).array();
        endpoints.audio.configure(new Wire.Packet(Wire.AUDIO_CONFIG,0,0,0,0,0,0,0,description));
        activeRecord=record;if(!running)return;record.startRecording();byte[] block=new byte[chunk];
        while(running){int n=record.read(block,0,block.length,AudioRecord.READ_BLOCKING);if(n<0)throw new IllegalStateException("Playback capture stopped");if(n==0)continue;n-=n%4;if(n>0)endpoints.audio.offer(new Wire.Packet(Wire.AUDIO,0,SystemClock.elapsedRealtimeNanos()/1000,0,0,0,0,0,Arrays.copyOf(block,n)));}
    }catch(Exception e){if(running)owner.audioUnavailable=true;}
    finally{activeRecord=null;if(record!=null){try{record.stop();}catch(Exception ignored){}record.release();}}}
    @Override public void close(){running=false;AudioRecord r=activeRecord;if(r!=null)try{r.stop();}catch(RuntimeException ignored){}if(thread!=null&&thread!=Thread.currentThread())try{thread.join();}catch(InterruptedException e){Thread.currentThread().interrupt();}}
}
