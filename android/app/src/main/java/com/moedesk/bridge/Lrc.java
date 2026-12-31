package com.moedesk.bridge;
import java.util.*;
import java.util.regex.*;
public final class Lrc {
    public static final class Row {
        public final long ms; public final String text,secondary;
        Row(long m,String t){this(m,t,"");}
        Row(long m,String t,String tr){ms=m;text=t;secondary=tr;}
    }
    public final String title,artist;
    public final List<Row> rows;
    private Lrc(String t,String a,List<Row> r){title=t;artist=a;rows=Collections.unmodifiableList(r);}
    private static String tag(String s,String key){
        Matcher m=Pattern.compile("\\["+key+":([^\\]\\r\\n]*)\\]",Pattern.CASE_INSENSITIVE).matcher(s);
        return m.find()?m.group(1):"";
    }
    public static Lrc parse(String s){
        if(s.length()>262144)throw new IllegalArgumentException("LRC 文件太大");
        long offset=0;try{offset=Long.parseLong(tag(s,"offset"));}catch(NumberFormatException ignored){}
        offset=Math.min(60000000,Math.max(-60000000,offset));
        Pattern timestamp=Pattern.compile("\\[(\\d{1,3}):([0-5]\\d)(?:[.:](\\d{1,3}))?\\]");
        List<Row> rows=new ArrayList<>();
        for(String line:s.split("\\r?\\n")){
            Matcher m=timestamp.matcher(line);List<Long> times=new ArrayList<>();int end=0;
            while(m.find()){
                String fraction=m.group(3)==null?"":m.group(3);
                long ms=Long.parseLong(m.group(1))*60000+Long.parseLong(m.group(2))*1000+
                        Long.parseLong((fraction+"000").substring(0,3))+offset;
                times.add(Math.max(0,ms));end=m.end();
            }
            if(times.isEmpty())continue;
            String text=line.substring(end).trim();
            if(text.codePointCount(0,text.length())>240)text=text.substring(0,text.offsetByCodePoints(0,240));
            for(long ms:times){rows.add(new Row(ms,text));if(rows.size()>10000)throw new IllegalArgumentException("LRC 行数过多");}
        }
        if(rows.isEmpty())throw new IllegalArgumentException("找不到有效时间戳");
        rows.sort(Comparator.comparingLong(r->r.ms));
        List<Row> grouped=new ArrayList<>();
        for(Row row:rows){
            int index=grouped.size()-1;
            if(index<0||grouped.get(index).ms!=row.ms){grouped.add(row);continue;}
            Row last=grouped.get(index);
            if(last.text.isEmpty())grouped.set(index,row);
            else if(!row.text.isEmpty()&&!row.text.equals(last.text)&&last.secondary.isEmpty())
                grouped.set(index,new Row(last.ms,last.text,row.text));
        }
        return new Lrc(tag(s,"ti"),tag(s,"ar"),grouped);
    }
    public int at(long ms){
        int lo=0,hi=rows.size();while(lo<hi){int i=(lo+hi)>>>1;if(rows.get(i).ms<=ms)lo=i+1;else hi=i;}return lo-1;
    }
}
