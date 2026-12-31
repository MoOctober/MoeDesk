package com.moedesk.bridge;
import android.app.*;
import android.content.*;
import android.os.*;
import android.provider.Settings;
import android.text.InputType;
import android.view.View;
import android.widget.*;
import java.io.*;
import java.nio.charset.StandardCharsets;

public class MainActivity extends Activity {
    private EditText ip,password,player;
    private TextView state,track,file;
    private Handler handler=new Handler(Looper.getMainLooper());
    private final Runnable update=new Runnable(){public void run(){
        state.setText(MediaBridge.status);track.setText(MediaBridge.track);
        handler.postDelayed(this,500);
    }};
    @Override public void onCreate(Bundle saved){
        super.onCreate(saved);
        LinearLayout box=new LinearLayout(this);box.setOrientation(LinearLayout.VERTICAL);box.setPadding(28,38,28,38);
        ScrollView scroll=new ScrollView(this);scroll.addView(box);setContentView(scroll);
        TextView title=new TextView(this);title.setText("MoeDesk  •  Music");title.setTextSize(28);box.addView(title);
        text(box,"仅同步已授权播放器的歌曲与播放进度。先导入匹配 LRC，再绑定当前歌曲。LAN 通信为 HTTP，请使用可信 Wi-Fi。");
        ip=input(box,"设备 IPv4（如 192.168.1.10）");ip.setInputType(InputType.TYPE_CLASS_TEXT);
        password=input(box,"设备管理密码");password.setInputType(InputType.TYPE_CLASS_TEXT|InputType.TYPE_TEXT_VARIATION_PASSWORD);
        player=input(box,"播放器包名（可留空，自动选择）");
        button(box,"1  授权通知使用权",()->startActivity(new Intent(Settings.ACTION_NOTIFICATION_LISTENER_SETTINGS)));
        button(box,"2  导入 LRC",()->{Intent i=new Intent(Intent.ACTION_OPEN_DOCUMENT);i.setType("*/*");i.addCategory(Intent.CATEGORY_OPENABLE);startActivityForResult(i,10);});
        file=text(box,"尚未导入");
        button(box,"3  将 LRC 绑定当前歌曲",()->action(()->MediaBridge.bindLrc()));
        button(box,"开始同步",()->action(()->MediaBridge.start(ip.getText().toString(),password.getText().toString(),player.getText().toString())));
        button(box,"打开设备歌词页",()->MediaBridge.showLyrics());
        button(box,"停止同步并清除",()->MediaBridge.stop());
        track=text(box,"");state=text(box,"");
        text(box,"歌曲切换后需要重新导入并绑定匹配歌词；没有匹配 LRC 时仅发送歌曲信息。退出或系统终止服务后设备会自动停止显示。");
    }
    private TextView text(LinearLayout parent,String s){TextView t=new TextView(this);t.setText(s);t.setTextSize(16);t.setPadding(0,12,0,12);parent.addView(t);return t;}
    private EditText input(LinearLayout p,String hint){EditText e=new EditText(this);e.setSingleLine(true);e.setHint(hint);p.addView(e);return e;}
    private void button(LinearLayout p,String title,Runnable r){Button b=new Button(this);b.setText(title);b.setOnClickListener(v->r.run());p.addView(b);}
    private void action(Runnable r){try{r.run();}catch(Exception e){Toast.makeText(this,e.getMessage(),Toast.LENGTH_LONG).show();}}
    @Override protected void onResume(){super.onResume();handler.post(update);}
    @Override protected void onPause(){handler.removeCallbacks(update);super.onPause();}
    @Override protected void onActivityResult(int request,int result,Intent data){
        super.onActivityResult(request,result,data);
        if(request!=10||result!=RESULT_OK||data==null||data.getData()==null)return;
        try(InputStream in=getContentResolver().openInputStream(data.getData())){
            ByteArrayOutputStream out=new ByteArrayOutputStream();byte[] chunk=new byte[4096];int n;
            while((n=in.read(chunk))>0){if(out.size()+n>524288)throw new IOException("文件太大");out.write(chunk,0,n);}
            MediaBridge.lrc=Lrc.parse(new String(out.toByteArray(),StandardCharsets.UTF_8));MediaBridge.boundId="";
            file.setText("已导入 "+MediaBridge.lrc.rows.size()+" 行 · "+MediaBridge.lrc.title);
        }catch(Exception e){file.setText("导入失败："+e.getMessage());}
    }
}
