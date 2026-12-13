import dz.latchi.wifimirror.Wire;
import java.util.*;
import java.io.*;
public final class WireTest {
  interface Checked {void run()throws Exception;}
  static void rejects(Checked r)throws Exception{boolean rejected=false;try{r.run();}catch(IllegalArgumentException|IOException expected){rejected=true;}if(!rejected)throw new AssertionError("Malformed input accepted");}
  static byte[] hex(String s){byte[] b=new byte[s.length()/2];for(int i=0;i<b.length;i++)b[i]=(byte)Integer.parseInt(s.substring(i*2,i*2+2),16);return b;}
  public static void main(String[] args)throws Exception{
    byte[] h=Wire.header(2,3,12345,123456789L,1080,1920,1240,2772,7);
    if(!Arrays.equals(h,hex("4c574d31020300200000303900000000075bcd150438078004d80ad400000007")))throw new AssertionError("Cross-language wire mismatch");
    byte[] annex=hex("000000016711223300000001684455");if(!Arrays.equals(Wire.annexB(annex),annex))throw new AssertionError();
    if(!Arrays.equals(Wire.annexB(hex("000000046711223300000003684455")),annex))throw new AssertionError();
    rejects(()->Wire.annexB(hex("000000096711")));rejects(()->Wire.annexB(new byte[0]));
    rejects(()->Wire.header(2,0,0,1,100,100,100,100,1));rejects(()->Wire.header(2,0,1,1,101,100,100,100,1));rejects(()->Wire.header(4,0,7,1,0,0,0,0,1));
    ByteArrayOutputStream bytes=new ByteArrayOutputStream();Wire.writeString(new DataOutputStream(bytes),"LATCHI الحاسوب");if(!"LATCHI الحاسوب".equals(Wire.readString(new DataInputStream(new ByteArrayInputStream(bytes.toByteArray())))))throw new AssertionError();
    String token=Wire.token(32);if(!token.matches("[0-9a-f]{64}")||!Wire.same(token,token)||Wire.same(token,token+"0"))throw new AssertionError();
    System.out.println("PASS: Java/C++ golden vector, AVC conversion, bounds, Unicode, session tokens");
  }
}
