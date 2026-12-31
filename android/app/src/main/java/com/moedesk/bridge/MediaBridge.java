package com.moedesk.bridge;
import android.content.*;
import android.media.MediaMetadata;
import android.media.session.*;
import android.os.*;
import android.service.notification.NotificationListenerService;
import java.util.*;
import java.util.concurrent.*;
import java.nio.charset.StandardCharsets;

public class MediaBridge extends NotificationListenerService {
    static volatile MediaBridge instance;
    static volatile String status="等待通知使用权";
    static volatile String track="尚无播放信息";
    static volatile Lrc lrc;
    static String boundId="";
    private static String address="",password="";
    private static boolean running=false;
    private static int generation;
    private final Handler handler=new Handler(Looper.getMainLooper());
    private final ExecutorService net=Executors.newSingleThreadExecutor();
    private boolean busy=false;private long retryAfter=0;private String lastKey="";private long lastSend=0;
    private String currentId="";
    private String selectedPackage="";
    public static void start(String ip,String pass,String player){
        MediaBridge b=instance;
        if(b==null)throw new IllegalStateException("请先授权通知使用权");
        address=Transport.address(ip);
        if(!pass.matches("[ -~]{4,32}"))throw new IllegalArgumentException("请输入设备管理密码");
        password=pass;b.selectedPackage=player.trim();
        running=true;generation++;b.lastKey="";b.retryAfter=0;
        status="等待媒体会话";
    }
    public static void bindLrc(){
        MediaBridge b=instance;
        if(lrc==null||b==null||b.currentId.isEmpty())throw new IllegalStateException("请先播放歌曲并导入 LRC");
        boundId=b.currentId;b.lastKey="";status="已绑定当前歌曲";
    }
    public static void stop(){
        running=false;generation++;
        MediaBridge b=instance;
        String ip=address,key=password;
        password="";status="已停止";
        if(b!=null&&!ip.isEmpty()&&!key.isEmpty())b.net.execute(()->{
            try{Transport.send(ip,key,"DELETE","/api/lyrics",null,null);}catch(Exception ignored){}
        });
    }
    public static void showLyrics(){
        MediaBridge b=instance;
        if(b==null||!running)return;
        String ip=address,key=password;
        b.net.execute(()->{try{Transport.send(ip,key,"PUT","/api/page",null,"{\"page\":\"lyrics\"}".getBytes(StandardCharsets.UTF_8));}catch(Exception e){status="切页失败";}});
    }
    @Override public void onListenerConnected(){
        super.onListenerConnected();instance=this;status="已授权";
        handler.removeCallbacks(tick);handler.post(tick);
    }
    @Override public void onListenerDisconnected(){
        handler.removeCallbacks(tick);stop();instance=null;status="通知使用权已断开";
        super.onListenerDisconnected();
    }
    @Override public void onDestroy(){handler.removeCallbacks(tick);if(instance==this){stop();instance=null;}net.shutdown();super.onDestroy();}
    private final Runnable tick=new Runnable(){public void run(){
        try{poll();}catch(Exception e){status="媒体会话不可用";}
        handler.postDelayed(this,350);
    }};
    private void poll(){
        MediaSessionManager manager=getSystemService(MediaSessionManager.class);
        List<MediaController> list=manager.getActiveSessions(new ComponentName(this,MediaBridge.class));
        MediaController c=null;
        for(MediaController a:list){
            if(!selectedPackage.isEmpty()&&!a.getPackageName().equals(selectedPackage))continue;
            if(a.getMetadata()==null||a.getPlaybackState()==null)continue;
            if(c==null)c=a;
            if(a.getPlaybackState().getState()==PlaybackState.STATE_PLAYING){c=a;break;}
        }
        if(c==null){track="未发现媒体会话";currentId="";if(running)status="等待播放器";return;}
        MediaMetadata m=c.getMetadata();PlaybackState p=c.getPlaybackState();
        if(m==null||p==null)return;
        String title=val(m.getString(MediaMetadata.METADATA_KEY_TITLE)),artist=val(m.getString(MediaMetadata.METADATA_KEY_ARTIST));
        currentId=c.getPackageName()+"|"+val(m.getString(MediaMetadata.METADATA_KEY_MEDIA_ID))+"|"+title+"|"+artist;
        long now=SystemClock.elapsedRealtime(),pos=Math.max(0,p.getPosition());
        boolean playing=p.getState()==PlaybackState.STATE_PLAYING;
        if(playing&&p.getLastPositionUpdateTime()>0)pos=Math.max(0,pos+(long)(Math.max(0,now-p.getLastPositionUpdateTime())*p.getPlaybackSpeed()));
        long duration=m.getLong(MediaMetadata.METADATA_KEY_DURATION);if(duration>0)pos=Math.min(duration,pos);
        track=title+" / "+artist+" · "+(pos/1000)+"s\n"+c.getPackageName();
        if(!running||busy||now<retryAfter)return;
        String line="♪",next="请导入 LRC 并绑定当前歌曲";
        Lrc local=lrc;
        if(local!=null&&currentId.equals(boundId)&&p.getPosition()>=0){
            int i=local.at(pos);line=i<0?"♪":local.rows.get(i).text;next=i+1<local.rows.size()?local.rows.get(i+1).text:"";
            if(i>=0&&!local.rows.get(i).secondary.isEmpty())next=local.rows.get(i).secondary;
        }
        String mode=playing?"playing":"paused",key=currentId+"|"+line+"|"+next+"|"+mode;
        if(key.equals(lastKey)&&now-lastSend<5000)return;
        final byte[] bits=LyricCard.render(title,artist,line,next);
        int token=generation;String ip=address,pass=password;busy=true;
        net.execute(()->{
            boolean ok=false;String error="";
            try{Transport.send(ip,pass,"PUT","/api/lyrics",mode,bits);ok=true;}catch(Exception e){error=e.getMessage();}
            final boolean result=ok;final String failure=error;
            handler.post(()->{busy=false;if(token!=generation)return;
                if(result){lastKey=key;lastSend=SystemClock.elapsedRealtime();status="已同步 · "+mode;}
                else {lastKey="";retryAfter=SystemClock.elapsedRealtime()+2000;lastSend=SystemClock.elapsedRealtime();status=failure!=null&&failure.contains("占用")?failure:"连接失败，请检查 LAN / 密码";}
            });
        });
    }
    private static String val(String s){return s==null?"":s;}
}
