package com.moedesk.bridge;
import android.graphics.*;
import java.util.*;
final class LyricCard {
    static List<String> wrap(Paint p,String text,int max,int width){
        List<String> out=new ArrayList<>();StringBuilder row=new StringBuilder();
        for(int i=0;i<text.length();){
            int cp=text.codePointAt(i);i+=Character.charCount(cp);String c=new String(Character.toChars(cp));
            if(cp=='\n'||p.measureText(row+c)>width){
                out.add(row.toString());row.setLength(0);
                if(out.size()==max){
                    String last=out.get(max-1);
                    while(!last.isEmpty()&&p.measureText(last+"…")>width)last=last.substring(0,last.offsetByCodePoints(last.length(),-1));
                    out.set(max-1,last+"…");return out;
                }
                if(cp!='\n')row.append(c);
            }else row.append(c);
        }
        if(row.length()>0||out.isEmpty())out.add(row.toString());
        return out;
    }
    private static void block(Canvas c,Paint p,String value,int[] sizes,boolean bold,int single,int first,int step){
        p.setTypeface(bold?Typeface.DEFAULT_BOLD:Typeface.DEFAULT);
        List<String> lines=Collections.emptyList();
        for(int size:sizes){
            p.setTextSize(size);lines=wrap(p,value,2,364);
            if(!lines.get(lines.size()-1).endsWith("…"))break;
        }
        for(int i=0;i<lines.size();i++)c.drawText(lines.get(i),200,lines.size()==1?single:first+step*i,p);
    }
    static byte[] render(String title,String artist,String line,String next){
        Bitmap b=Bitmap.createBitmap(400,224,Bitmap.Config.ARGB_8888);
        Canvas c=new Canvas(b);c.drawColor(Color.WHITE);
        Paint p=new Paint(Paint.ANTI_ALIAS_FLAG);p.setColor(Color.BLACK);
        for(int radius:new int[]{17,12,10,6,2}){
            p.setColor(radius==12||radius==6?Color.WHITE:Color.BLACK);
            c.drawCircle(34,28,radius,p);
        }
        p.setTextSize(19);p.setTypeface(Typeface.DEFAULT_BOLD);
        c.drawText(wrap(p,title.isEmpty()?"MoeDesk Music":title,1,318).get(0),64,artist.isEmpty()?35:24,p);
        if(!artist.isEmpty()){
            p.setTextSize(14);p.setTypeface(Typeface.DEFAULT);
            c.drawText(wrap(p,artist,1,318).get(0),64,45,p);
        }
        c.drawRect(16,56,384,57,p);p.setTextAlign(Paint.Align.CENTER);
        int shift=next.trim().isEmpty()?36:0;
        block(c,p,line.trim().isEmpty()?"♪":line.trim(),new int[]{27,23,20},true,113+shift,96+shift,34);
        if(shift==0){
            c.drawRect(176,148,195,149,p);c.drawRect(205,148,224,149,p);c.drawRect(198,147,202,151,p);
            block(c,p,next.trim(),new int[]{18,16,14},false,191,178,25);
        }
        int[] pixels=new int[89600];b.getPixels(pixels,0,400,0,0,400,224);b.recycle();
        byte[] data=new byte[11200];
        for(int i=0;i<pixels.length;i++){int v=pixels[i];if(299*Color.red(v)+587*Color.green(v)+114*Color.blue(v)<170000)data[i/8]|=(byte)(128>>(i%8));}
        return data;
    }
}
