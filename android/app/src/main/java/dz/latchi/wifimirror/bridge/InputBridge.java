package dz.latchi.wifimirror.bridge;

import android.net.*;
import android.os.*;
import android.system.*;
import android.view.*;
import java.io.*;
import java.lang.reflect.*;
import java.nio.*;
import java.util.*;
import dz.latchi.wifimirror.Wire;

/** Minimal, session-scoped app_process helper; refuses to run outside an authorized shell. */
public final class InputBridge {
    private static volatile boolean running=true;
    private static volatile LocalServerSocket server;private static volatile LocalSocket input;
    private final Object manager;private final Method inject;
    private long downTime;private boolean touching,inputRejected=false;private float lastX,lastY;
    private final Set<Integer> keys=new HashSet<>();private final Map<Integer,FileDescriptor> pads=new HashMap<>();
    private static final byte[] GAMEPAD_DESC={
        0x05,0x01,0x09,0x05,(byte)0xa1,0x01,
        0x05,0x09,0x19,0x01,0x29,0x10,0x15,0x00,0x25,0x01,0x75,0x01,(byte)0x95,0x10,(byte)0x81,0x02,
        0x05,0x01,0x09,0x39,0x15,0x00,0x25,0x07,0x35,0x00,0x46,0x3b,0x01,0x65,0x14,0x75,0x04,(byte)0x95,0x01,(byte)0x81,0x42,
        0x65,0x00,0x75,0x04,(byte)0x95,0x01,(byte)0x81,0x03,
        0x09,0x30,0x09,0x31,0x09,0x33,0x09,0x34,0x16,0x00,(byte)0x80,0x26,(byte)0xff,0x7f,0x75,0x10,(byte)0x95,0x04,(byte)0x81,0x02,
        0x09,0x32,0x09,0x35,0x15,0x00,0x26,(byte)0xff,0x03,0x75,0x10,(byte)0x95,0x02,(byte)0x81,0x02,(byte)0xc0
    };
    private InputBridge()throws Exception {
        Object m=null;Method method=null;
        // Framework APIs here are hidden and firmware-dependent. Failure is reported, never bypassed.
        for(String type:new String[]{"android.hardware.input.InputManagerGlobal","android.hardware.input.InputManager"}){
            try{Class<?> cls=Class.forName(type);m=cls.getDeclaredMethod("getInstance").invoke(null);method=cls.getMethod("injectInputEvent",InputEvent.class,int.class);break;}catch(ReflectiveOperationException ignored){}
        }
        if(m==null||method==null)throw new ReflectiveOperationException("Input injection API unavailable on this firmware");manager=m;inject=method;
    }
    private boolean send(InputEvent event){try{Object answer=inject.invoke(manager,event,0);boolean ok=!(answer instanceof Boolean)||((Boolean)answer);if(!ok)inputRejected=true;return ok;}catch(ReflectiveOperationException|SecurityException e){inputRejected=true;return false;}}
    private void key(int action,int code,int meta){if(action!=0&&action!=1)return;if(code<1||code>400)return;long now=SystemClock.uptimeMillis();KeyEvent event=new KeyEvent(now,now,action,code,0,meta,KeyCharacterMap.VIRTUAL_KEYBOARD,0,0,InputDevice.SOURCE_KEYBOARD);if(send(event)){if(action==0)keys.add(code);else keys.remove(code);}}
    private void touch(int action,int nx,int ny,int width,int height){
        if((action!=0&&action!=1&&action!=2)||width<=0||height<=0||width>16384||height>16384)return;
        if(action==MotionEvent.ACTION_DOWN){if(touching)releaseTouch();downTime=SystemClock.uptimeMillis();touching=true;}
        if(!touching)return;lastX=(width-1)*(nx/65535f);lastY=(height-1)*(ny/65535f);
        MotionEvent.PointerProperties p=new MotionEvent.PointerProperties();p.id=0;p.toolType=MotionEvent.TOOL_TYPE_FINGER;
        MotionEvent.PointerCoords c=new MotionEvent.PointerCoords();c.x=lastX;c.y=lastY;c.pressure=action==MotionEvent.ACTION_UP?0:1;c.size=1;
        MotionEvent e=MotionEvent.obtain(downTime,SystemClock.uptimeMillis(),action,1,new MotionEvent.PointerProperties[]{p},new MotionEvent.PointerCoords[]{c},0,0,1,1,0,0,InputDevice.SOURCE_TOUCHSCREEN,0);
        send(e);e.recycle();if(action==MotionEvent.ACTION_UP)touching=false;
    }
    private void scroll(int nx,int ny,int width,int height,int hx,int vy){
        if(width<=0||height<=0||width>16384||height>16384)return;
        MotionEvent.PointerProperties p=new MotionEvent.PointerProperties();p.id=0;p.toolType=MotionEvent.TOOL_TYPE_MOUSE;
        MotionEvent.PointerCoords c=new MotionEvent.PointerCoords();c.x=(width-1)*(nx/65535f);c.y=(height-1)*(ny/65535f);c.setAxisValue(MotionEvent.AXIS_HSCROLL,hx/120f);c.setAxisValue(MotionEvent.AXIS_VSCROLL,vy/120f);
        MotionEvent e=MotionEvent.obtain(SystemClock.uptimeMillis(),SystemClock.uptimeMillis(),MotionEvent.ACTION_SCROLL,1,new MotionEvent.PointerProperties[]{p},new MotionEvent.PointerCoords[]{c},0,0,1,1,0,0,InputDevice.SOURCE_MOUSE,0);send(e);e.recycle();
    }
    private void releaseTouch(){if(!touching)return;MotionEvent e=MotionEvent.obtain(downTime,SystemClock.uptimeMillis(),MotionEvent.ACTION_CANCEL,lastX,lastY,0);e.setSource(InputDevice.SOURCE_TOUCHSCREEN);send(e);e.recycle();touching=false;}
    private void padCreate(int id)throws Exception{
        if(id>3||pads.containsKey(id))return;FileDescriptor fd=Os.open("/dev/uhid",OsConstants.O_RDWR|OsConstants.O_NONBLOCK,0);
        try{
            // Linux UHID_CREATE2 is a packed syscall ABI, not an elevated Android service.
            ByteBuffer b=ByteBuffer.allocate(280+GAMEPAD_DESC.length).order(ByteOrder.LITTLE_ENDIAN);b.putInt(11);
            byte[] name=("LATCHI Wi-Fi Gamepad "+(id+1)).getBytes(java.nio.charset.StandardCharsets.US_ASCII);b.put(name);b.position(260);b.putShort((short)GAMEPAD_DESC.length).putShort((short)6).putInt(0).putInt(0).putInt(1).putInt(0).put(GAMEPAD_DESC);
            byte[] data=b.array();if(Os.write(fd,data,0,data.length)!=data.length)throw new IOException("UHID short write");pads.put(id,fd);
        }catch(Exception e){Os.close(fd);throw e;}
    }
    private void padReport(int id,byte[] report)throws Exception{
        FileDescriptor fd=pads.get(id);if(fd==null||report.length!=15)return;ByteBuffer b=ByteBuffer.allocate(6+report.length).order(ByteOrder.LITTLE_ENDIAN);b.putInt(12).putShort((short)report.length).put(report);byte[] data=b.array();if(Os.write(fd,data,0,data.length)!=data.length)throw new IOException("UHID short input");
        // Drain optional kernel notifications so its event queue cannot grow indefinitely.
        try{byte[] discard=new byte[4380];Os.read(fd,discard,0,discard.length);}catch(ErrnoException e){if(e.errno!=OsConstants.EAGAIN)throw e;}
    }
    private void padClose(int id){FileDescriptor fd=pads.remove(id);if(fd!=null)try{Os.close(fd);}catch(ErrnoException ignored){}}
    private void release(){for(int code:new HashSet<>(keys))key(1,code,0);keys.clear();releaseTouch();for(int id:new HashSet<>(pads.keySet()))padClose(id);}
    private void command(byte[] payload)throws Exception{
        DataInputStream in=new DataInputStream(new ByteArrayInputStream(payload));int type=in.readUnsignedByte();
        switch(type){
            case 0:if(payload.length!=13)throw new IOException("Invalid key packet");key(in.readInt(),in.readInt(),in.readInt());break;
            case 1:if(payload.length!=10)throw new IOException("Invalid touch packet");touch(in.readUnsignedByte(),in.readUnsignedShort(),in.readUnsignedShort(),in.readUnsignedShort(),in.readUnsignedShort());break;
            case 2:if(payload.length!=13)throw new IOException("Invalid wheel packet");scroll(in.readUnsignedShort(),in.readUnsignedShort(),in.readUnsignedShort(),in.readUnsignedShort(),in.readShort(),in.readShort());break;
            case 3:{if(payload.length>514)throw new IOException("Text too large");String text=Wire.readString(in);KeyEvent[] events=KeyCharacterMap.load(KeyCharacterMap.VIRTUAL_KEYBOARD).getEvents(text.toCharArray());if(events!=null)for(KeyEvent e:events)send(e);break;}
            case 4:if(payload.length!=2)throw new IOException("Invalid gamepad create");padCreate(in.readUnsignedByte());break;
            case 5:{if(payload.length!=17)throw new IOException("Invalid gamepad report");int id=in.readUnsignedByte();byte[] report=new byte[15];in.readFully(report);padReport(id,report);break;}
            case 6:if(payload.length!=2)throw new IOException("Invalid gamepad remove");padClose(in.readUnsignedByte());break;
            case 7:if(payload.length!=1)throw new IOException("Invalid reset");release();break;
            default:throw new IOException("Unknown input capability");
        }
    }
    private static void close(Closeable c){if(c!=null)try{c.close();}catch(IOException ignored){}}
    public static void main(String[] args){
        if(android.os.Process.myUid()!=2000||args.length!=4){System.err.println("LATCHI input requires an explicitly authorized shell session");return;}
        String endpoint=args[0],guardName=args[1],token=args[2],protocol=args[3];
        if(!endpoint.matches("lwm_[0-9a-f]{24}_i")||!guardName.matches("lwm_[0-9a-f]{24}_g")||!token.matches("[0-9a-f]{64}")||!"1".equals(protocol))return;
        InputBridge bridge=null;LocalSocket guard=null;
        try{
            if(Looper.myLooper()==null)Looper.prepare();
            guard=new LocalSocket();guard.connect(new LocalSocketAddress(guardName));guard.setSoTimeout(5000);DataOutputStream auth=new DataOutputStream(guard.getOutputStream());auth.writeInt(Wire.MAGIC);Wire.writeString(auth,token);auth.flush();if(new DataInputStream(guard.getInputStream()).readInt()!=1)throw new IOException("No active capture authorization");guard.setSoTimeout(0);
            bridge=new InputBridge();server=new LocalServerSocket(endpoint);final LocalSocket lifetime=guard;
            Thread watcher=new Thread(()->{try{while(lifetime.getInputStream().read()!=-1){} }catch(IOException ignored){}finally{running=false;close(server);close(input);}},"LWM input lifetime");watcher.setDaemon(true);watcher.start();
            System.out.println("LATCHI input bridge ready");
            input=server.accept();if(input.getPeerCredentials().getUid()!=2000)throw new IOException("Invalid input peer");input.setSoTimeout(6000);DataInputStream in=new DataInputStream(input.getInputStream());if(in.readInt()!=Wire.MAGIC||!Wire.same(Wire.readString(in),token))throw new IOException("Input session mismatch");input.setSoTimeout(0);DataOutputStream ready=new DataOutputStream(input.getOutputStream());ready.writeInt(Wire.MAGIC);ready.writeInt(1);ready.flush();
            while(running){int n=in.readInt();if(n<1||n>1024)throw new IOException("Input packet exceeds bound");byte[] p=new byte[n];in.readFully(p);try{bridge.command(p);if(bridge.inputRejected)throw new IOException("Device policy rejected authorized injection");}catch(ErrnoException e){System.err.println("LATCHI gamepad unavailable under this device policy");}}
        }catch(Exception e){System.err.println("LATCHI input ended: "+e.getClass().getSimpleName());}
        finally{running=false;if(bridge!=null)bridge.release();close(input);close(server);close(guard);}
    }
}
