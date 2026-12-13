package dz.latchi.wifimirror;

import java.io.*;
import java.nio.*;
import java.nio.charset.StandardCharsets;
import java.security.MessageDigest;
import java.security.SecureRandom;

public final class Wire {
    public static final int MAGIC=0x4c574d31, VERSION=1, MAX_VIDEO=4*1024*1024;
    public static final int VIDEO_CONFIG=1, VIDEO=2, AUDIO_CONFIG=3, AUDIO=4, KEY=1, DISCONTINUITY=2;
    private Wire() {}
    public static String token(int count) {
        byte[] b=new byte[count];new SecureRandom().nextBytes(b);StringBuilder s=new StringBuilder(count*2);
        for(byte value:b)s.append(String.format(java.util.Locale.ROOT,"%02x",value&255));return s.toString();
    }
    public static void writeString(DataOutputStream out,String text)throws IOException {
        byte[] b=text.getBytes(StandardCharsets.UTF_8);if(b.length>512)throw new IOException("String too large");out.writeShort(b.length);out.write(b);
    }
    public static String readString(DataInputStream in)throws IOException {
        int n=in.readUnsignedShort();if(n>512)throw new IOException("String too large");byte[] b=new byte[n];in.readFully(b);return new String(b,StandardCharsets.UTF_8);
    }
    public static boolean same(String a,String b) {return MessageDigest.isEqual(a.getBytes(StandardCharsets.UTF_8),b.getBytes(StandardCharsets.UTF_8));}
    public static byte[] header(int type,int flags,int size,long pts,int w,int h,int sw,int sh,int generation) {
        if(type<1||type>4||(flags&~3)!=0||size<=0||size>(type<=2?MAX_VIDEO:19200)||pts<0||pts>Long.MAX_VALUE/10)throw new IllegalArgumentException("Invalid packet");
        if(type<=2&&(w<=0||h<=0||w>4096||h>4096||(w&1)!=0||(h&1)!=0||sw<=0||sh<=0||sw>16384||sh>16384))throw new IllegalArgumentException("Invalid geometry");
        if((type==AUDIO&&size%4!=0)||(type==AUDIO_CONFIG&&size!=8))throw new IllegalArgumentException("Invalid audio packet");
        return ByteBuffer.allocate(32).order(ByteOrder.BIG_ENDIAN).putInt(MAGIC).put((byte)type).put((byte)flags).putShort((short)32).putInt(size).putLong(pts).putShort((short)w).putShort((short)h).putShort((short)sw).putShort((short)sh).putInt(generation).array();
    }
    public static byte[] annexB(byte[] data) throws IOException {
        if(data.length>=4&&data[0]==0&&data[1]==0&&(data[2]==1||(data[2]==0&&data[3]==1)))return data;
        ByteArrayOutputStream out=new ByteArrayOutputStream(data.length+32);int i=0;
        while(i<data.length) {if(data.length-i<4)throw new IOException("Invalid AVC length");int n=ByteBuffer.wrap(data,i,4).getInt();i+=4;if(n<=0||n>data.length-i)throw new IOException("Invalid AVC NAL");out.write(new byte[]{0,0,0,1});out.write(data,i,n);i+=n;}
        if(out.size()==0)throw new IOException("Empty AVC");return out.toByteArray();
    }
    public static final class Packet {
        public final int type,flags,w,h,sw,sh,generation;public final long pts;public final byte[] data;
        public Packet(int type,int flags,long pts,int w,int h,int sw,int sh,int generation,byte[] data) {
            this.type=type;this.flags=flags;this.pts=pts;this.w=w;this.h=h;this.sw=sw;this.sh=sh;this.generation=generation;this.data=data;
        }
        public Packet flags(int f){return new Packet(type,f,pts,w,h,sw,sh,generation,data);}
        public void write(DataOutputStream out)throws IOException{out.write(header(type,flags,data.length,pts,w,h,sw,sh,generation));out.write(data);}
    }
}
