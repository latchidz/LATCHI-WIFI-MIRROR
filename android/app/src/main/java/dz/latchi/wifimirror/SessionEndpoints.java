package dz.latchi.wifimirror;

import android.net.LocalServerSocket;
import android.net.LocalSocket;
import android.os.Handler;
import java.io.*;
import java.util.*;
import java.util.concurrent.*;
import java.util.concurrent.atomic.AtomicBoolean;

/** All sockets are AF_UNIX; media only crosses Wi-Fi inside authorized ADB TLS forwards. */
final class SessionEndpoints implements Closeable {
    static final String COORDINATOR="latchi_wifi_coordinator_v1";
    final String token=Wire.token(32), prefix="lwm_"+Wire.token(12);
    final Sink video,audio;
    private final CaptureService owner;
    private final LocalServerSocket coordinator,guard;
    private volatile LocalSocket coordinatorClient;
    private final List<LocalSocket> guards=Collections.synchronizedList(new ArrayList<>());
    private final AtomicBoolean occupied=new AtomicBoolean(false);
    volatile boolean alive=true,controlAllowed;
    final boolean cable;
    volatile Runnable requestSync=()->{};
    /** Fired when the video send queue overflows and the GOP is dropped; the encoder lowers its bitrate. */
    volatile Runnable onCongestion=()->{};
    private final Handler main=new Handler(android.os.Looper.getMainLooper());
    SessionEndpoints(CaptureService owner,boolean control,boolean cableProfile)throws IOException {
        this.owner=owner;controlAllowed=control;cable=cableProfile;
        // Construction is transactional; a failed bind must not leak earlier listeners.
        LocalServerSocket co=null,gu=null;Sink v=null,a=null;
        try {co=new LocalServerSocket(COORDINATOR);gu=new LocalServerSocket(prefix+"_g");v=new Sink(prefix+"_v",true);a=new Sink(prefix+"_a",false);}
        catch(IOException e){if(co!=null)co.close();if(gu!=null)gu.close();if(v!=null)v.close();if(a!=null)a.close();throw e;}
        coordinator=co;guard=gu;video=v;audio=a;
        start("LWM coordinator",()->acceptCoordinator());start("LWM input guard",()->acceptGuard());
    }
    private static void start(String name,Runnable r){Thread t=new Thread(r,name);t.setDaemon(true);t.start();}
    static boolean shell(LocalSocket s)throws IOException{return s.getPeerCredentials().getUid()==2000;}
    private void authenticate(LocalSocket client)throws IOException {
        if(!shell(client))throw new IOException("Only an authorized shell peer is permitted");
        client.setSoTimeout(4000);DataInputStream in=new DataInputStream(client.getInputStream());
        if(in.readInt()!=Wire.MAGIC||!Wire.same(Wire.readString(in),token))throw new IOException("Session authentication failed");
        client.setSoTimeout(1000);
    }
    private void acceptCoordinator(){
        while(alive){LocalSocket client=null;boolean own=false;try{
            client=coordinator.accept();if(!shell(client)||!occupied.compareAndSet(false,true)){client.close();continue;}own=true;coordinatorClient=client;client.setSoTimeout(5000);
            DataInputStream in=new DataInputStream(client.getInputStream());DataOutputStream out=new DataOutputStream(client.getOutputStream());
            if(in.readInt()!=Wire.MAGIC||in.readInt()!=Wire.VERSION){out.writeInt(Wire.MAGIC);out.writeInt(Wire.VERSION);out.flush();throw new IOException("Update both sender and receiver");}
            String pc=Wire.readString(in).replaceAll("[\\p{Cntrl}]","");if(pc.length()>80)pc=pc.substring(0,80);
            out.writeInt(Wire.MAGIC);out.writeInt(Wire.VERSION);Wire.writeString(out,token);Wire.writeString(out,video.name);Wire.writeString(out,audio.name);Wire.writeString(out,prefix+"_i");Wire.writeString(out,prefix+"_g");out.writeBoolean(controlAllowed);out.flush();
            owner.receiver(true);
            client.setSoTimeout(30000);
            while(alive){int command=in.readInt();if(command==1){out.writeInt(1);out.writeBoolean(controlAllowed);out.flush();}else if(command==2){main.post(()->owner.stopSelf());break;}else if(command==3){requestSync.run();}else if(command==4){owner.videoDisplayed();}else throw new IOException("Unknown session command");}
        }catch(IOException e){/* Disconnection is a normal lifecycle event; no tokens or endpoints logged. */}
        finally {closeQuiet(client);if(own){coordinatorClient=null;occupied.set(false);closeGuards();video.disconnect();audio.disconnect();if(alive)owner.receiver(false);}}}
    }
    private void acceptGuard(){
        while(alive){LocalSocket client=null;try{
            client=guard.accept();authenticate(client);
            if(!occupied.get()||!controlAllowed)throw new IOException("Input not authorized for an active session");
            guards.add(client);DataOutputStream out=new DataOutputStream(client.getOutputStream());out.writeInt(1);out.flush();
            final LocalSocket connected=client;start("LWM guard lifetime",()->{try{connected.setSoTimeout(0);while(connected.getInputStream().read()!=-1){} }catch(IOException ignored){}finally{guards.remove(connected);closeQuiet(connected);}});client=null;
        }catch(IOException ignored){}finally{closeQuiet(client);}}
    }
    void control(boolean allowed){controlAllowed=allowed;if(!allowed)closeGuards();}
    private void closeGuards(){synchronized(guards){for(LocalSocket c:guards)closeQuiet(c);guards.clear();}}
    static void closeQuiet(Closeable c){if(c!=null)try{c.close();}catch(IOException ignored){}}
    @Override public void close(){alive=false;closeQuiet(coordinator);closeQuiet(guard);closeQuiet(coordinatorClient);closeGuards();video.close();audio.close();}

    final class Sink implements Closeable {
        final String name;final boolean isVideo;private final LocalServerSocket server;
        private final ArrayBlockingQueue<Wire.Packet> queue;
        private volatile LocalSocket client;private volatile boolean running=true;
        private boolean needsKey=true;private Wire.Packet config;
        long queueResets=0;
        Sink(String name,boolean video)throws IOException{this.name=name;isVideo=video;queue=new ArrayBlockingQueue<>(video&&cable?8:4);server=new LocalServerSocket(name);start(video?"LWM video writer":"LWM audio writer",()->run());}
        synchronized void configure(Wire.Packet p){config=p;queue.clear();needsKey=isVideo;if(!isVideo&&client!=null)queue.offer(config);}
        synchronized void offer(Wire.Packet p){
            if(client==null)return;
            if(isVideo){
                if(needsKey){if((p.flags&Wire.KEY)==0||config==null)return;queue.clear();queue.offer(config);queue.offer(p.flags(p.flags|Wire.DISCONTINUITY));needsKey=false;return;}
                if(!queue.offer(p)){queue.clear();needsKey=true;queueResets++;requestSync.run();onCongestion.run();}
            }else{if(!queue.offer(p)){queue.poll();queue.offer(p);queueResets++;}}
        }
        private void run(){while(running&&alive){LocalSocket socket=null;try{
            socket=server.accept();authenticate(socket);socket.setSendBufferSize(isVideo?(cable?512*1024:128*1024):16*1024);socket.setSoTimeout(800);
            synchronized(this){if(!occupied.get())throw new IOException("No active session");client=socket;queue.clear();needsKey=isVideo;if(!isVideo&&config!=null)queue.offer(config);}
            if(isVideo)requestSync.run();boolean firstVideo=true;DataOutputStream out=new DataOutputStream(new BufferedOutputStream(socket.getOutputStream(),isVideo&&cable?65536:16384));
            while(running&&alive&&client==socket){Wire.Packet p=queue.poll(250,TimeUnit.MILLISECONDS);if(p!=null){p.write(out);out.flush();if(isVideo&&p.type==Wire.VIDEO&&firstVideo){firstVideo=false;owner.videoStarted();}}}
        }catch(IOException ignored){}catch(InterruptedException e){Thread.currentThread().interrupt();return;}
        finally{closeQuiet(socket);synchronized(this){if(client==socket)client=null;queue.clear();needsKey=isVideo;}}}}
        synchronized void disconnect(){LocalSocket c=client;client=null;queue.clear();needsKey=isVideo;closeQuiet(c);}
        @Override public void close(){running=false;closeQuiet(server);disconnect();}
    }
}
