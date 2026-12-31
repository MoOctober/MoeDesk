package com.moedesk.bridge;
import java.nio.file.*;
public class TestLrc {
  public static void main(String[] args)throws Exception{
    Lrc l=Lrc.parse(Files.readString(Path.of(args[0])));
    if(!l.title.equals("雪光")||l.rows.size()!=4||l.rows.get(0).ms!=1100||l.rows.get(1).ms!=3300||l.rows.get(2).ms!=5300||l.rows.get(3).ms!=8900)throw new AssertionError();
    if(l.at(1099)!=-1||l.at(1100)!=0||l.at(5300)!=2||l.at(20000)!=3)throw new AssertionError();
    Lrc pair=Lrc.parse("[00:01]Test A\n[00:01]Test A\n[00:01]测试甲\n[00:02]Test B");
    if(pair.rows.size()!=2||!pair.rows.get(0).secondary.equals("测试甲")||!pair.rows.get(0).text.equals("Test A")||pair.at(2000)!=1)throw new AssertionError();
    if(!Transport.address("192.168.4.1").equals("192.168.4.1"))throw new AssertionError();
    for(String ip:new String[]{"8.8.8.8","192.168.1.999","192.168.1.1/path"}){try{Transport.address(ip);throw new AssertionError();}catch(IllegalArgumentException expected){}}
    System.out.println("Java LRC and private LAN address checks OK");
  }
}
