package com.moedesk.bridge;
import java.net.*;
import java.io.*;
final class Transport {
    private static final String CLIENT=java.util.UUID.randomUUID().toString().replace("-","");
    // Device uses an unencrypted LAN server. Accept a numeric private LAN address only.
    static String address(String s){
        s=s.trim();
        if(!s.matches("\\d{1,3}(\\.\\d{1,3}){3}"))throw new IllegalArgumentException("请输入设备局域网 IPv4 地址");
        String[] p=s.split("\\.");int a=Integer.parseInt(p[0]),b=Integer.parseInt(p[1]);
        for(String x:p)if(Integer.parseInt(x)>255||(x.length()>1&&x.startsWith("0")))throw new IllegalArgumentException("地址不正确");
        if(a!=10 && !(a==172&&b>=16&&b<=31) && !(a==192&&b==168))throw new IllegalArgumentException("请输入私有局域网地址");
        return s;
    }
    static void send(String address,String key,String method,String path,String mode,byte[] body)throws IOException{
        HttpURLConnection h=(HttpURLConnection)new URL("http://"+address+path).openConnection();
        try{
            h.setInstanceFollowRedirects(false);h.setConnectTimeout(3000);h.setReadTimeout(3000);
            h.setRequestMethod(method);h.setRequestProperty("X-MoeDesk-Password",key);
            if(path.equals("/api/lyrics")){h.setRequestProperty("X-Lyrics-Source","android");h.setRequestProperty("X-Lyrics-Client",CLIENT);}
            if(mode!=null)h.setRequestProperty("X-Lyrics-State",mode);
            if(body!=null){
                h.setDoOutput(true);h.setRequestProperty("Content-Type",mode==null?"application/json":"application/octet-stream");
                h.setFixedLengthStreamingMode(body.length);
                try(OutputStream out=h.getOutputStream()){out.write(body);}
            }
            int status=h.getResponseCode();
            if(status!=200)throw new IOException(status==409?"歌词被其他来源占用":"设备返回 "+status);
            try(InputStream in=h.getInputStream()){byte[] buf=new byte[512];while(in.read(buf)!=-1){}}
        }finally{h.disconnect();}
    }
}
