let source=null;
const pages=['home','clock','lyrics','daily','wallpaper','work','network','pc'];
const $=id=>document.getElementById(id),canvas=document.querySelector('canvas'),ctx=canvas.getContext('2d');
let page='home',start=null;
function paint(){
 const s=MoedeskPreview.defaultState();
 s.layout=Number($("layout").value); const fixed=s.layout===6;
 s.overlay=fixed?Number($('overlay').value||0):0;
 $('overlay').disabled=!fixed;
 $("clock-options").hidden=!fixed||!!s.overlay||page!=="home";s.clock_hide=[0,1,2].reduce((v,i)=>v|($('clock-'+i).checked?0:1<<i),0);
 if(s.overlay)$('hint').textContent='导出 400 × 300 纯背景 BIN，时钟由设备叠加。';
 else if(fixed)$('hint').textContent='G 不使用立绘。切换到 A–F 后可选择文件。';
 else if($('file').disabled)$('hint').textContent='图片仅在本机处理，A–F 共用三个立绘槽位。';
 $('file').disabled=fixed&&!s.overlay;$('editor').disabled=(fixed&&!s.overlay)||!source;
 if(source&&!fixed)s.art=crop(s.layout%3);
 const mode=$('scenario').value,offline=mode==='offline',edge=mode==='edge';
 const today=(2000+s.time.year)*10000+s.time.mon*100+s.time.day;
 s.office={fresh:!offline,
   metrics:edge?{cpu:100,ram:0,disk:-1,rx:10000000,tx:-1,gateway_ms:60000,gateway_loss:99,server_ms:-1,server_loss:100,dns:0}
       :{cpu:28,ram:64,disk:71,rx:1480,tx:86,gateway_ms:2,gateway_loss:0,server_ms:18,server_loss:0,dns:1},
   tasks:offline?[]:(edge?['检查网络','下午的网络变更前需要检查所有办公设备的接入情况','备份','更新','整理']:['检查核心交换机日志','备份网关配置','','更新工位网络记录','整理本周变更清单']).map((text,i)=>({text,done:edge?i%2===0:i<2})),
   meeting:offline?'':edge?'下午的网络变更前需要检查所有办公设备的接入情况':'14:30  项目进度同步'};
 s.show_weather=$('weather').checked;s.wifi_connected=!offline&&$('wifi').checked;
 s.battery.percent=+$('battery').value;s.weather_valid=!offline;
 if(edge){s.temp_c=-25;s.humidity_pct=100;s.wmo=71;}
 $('wifi').disabled=offline;
 $('percentage').textContent=s.battery.percent+'%';
 $('caption').textContent=page==='home'?$('layout').selectedOptions[0].textContent:$(page).textContent;
 if(page==='daily'){
    const items=[{type:'anime',title:'夏目友人帐',reason:'温柔的妖怪故事，适合午休时看一集。'},
     {type:'music',title:'钢琴与冬日',reason:'给下午的工作留一点安静的时间。'},
     {type:'trivia',title:'雪花为什么有六个角',reason:'冰晶的结构决定了雪花的基本形状。'}];
    if(edge)items.push({type:'movie',title:'小森林',reason:'自然与日常。'},{type:'custom',title:'一个用于检查屏幕边界和省略号位置的长标题',reason:'这里展示五条内容时的紧凑排版。'});
    s.daily={config:{enabled:true},date:offline?0:today,items:offline?[]:items};
 }
 if((page==='wallpaper'||(page==='home'&&s.overlay))&&!offline){
    const r=MoedeskPreview.createRenderer();
    for(let y=10;y<300;y+=28)for(let x=10;x<400;x+=28){
        const radius=((x+y)/28|0)%5+1;
        r.disc(x,y,radius,1);
    }
    s.wallpaperBits=source&&s.overlay?crop(3):Uint8Array.from(r.toInkHex().match(/../g),v=>parseInt(v,16));
 }
 if(page==='lyrics'&&!offline){
    s.lyricsMode=edge?'paused':'playing';
    const sample=edge?['这是一个用于检查单色屏幕标题显示范围的长标题','MoeDesk / Demo','この文章は、長いテキストの折り返しと文字の位置を確認するための表示例です。','这是一段演示文本，用来检查长句换行、字号调整，以及两行辅助文字是否会挤到底部的状态栏。']:['午後の記録','MoeDesk / Demo','窓のそばに白い本があります','窗边有一本白色的书'];
    s.lyricsBits=MoeLyrics.render(document.createElement('canvas'),...sample);
 }
 const pixels=MoedeskPreview.render(page,s).fb, im=ctx.createImageData(400,300);
 pixels.forEach((ink,i)=>{im.data.fill(ink?0:255,4*i,4*i+3);im.data[4*i+3]=255});
 ctx.putImageData(im,0,0);
 for(const id of pages)$(id).setAttribute('aria-pressed',String(id===page));
}
for(const id of pages)$(id).onclick=()=>{page=id;paint()};
document.oninput=paint;
document.onkeydown=e=>{if(e.code==='Space'&&!["INPUT","BUTTON","SELECT","SUMMARY"].includes(e.target.tagName)){e.preventDefault();if(!e.repeat)start=performance.now()}};
document.onkeyup=e=>{if(e.code==='Space'&&start!==null){page=performance.now()-start>=1500?'home':pages[(pages.indexOf(page)+1)%pages.length];start=null;paint()}};
$('save').onclick=()=>{const link=document.createElement('a');link.href=canvas.toDataURL();link.download=page+'.png';link.click()};
paint();setInterval(paint,10000);
function crop(id){
 const c=document.createElement('canvas');
 const w=c.width=id===3?400:id===2?192:168,h=c.height=id===3?300:id===2?188:260;
 const g=c.getContext('2d');
 g.fillStyle='white';g.fillRect(0,0,w,h);
 const z=Math.max(w/source.width,h/source.height)*Number($('zoom').value)/100;
 const a=z*source.width,b=z*source.height;
 g.drawImage(source,(w-a)/2+Number($('dx').value)*a/200,(h-b)/2+Number($('dy').value)*b/200,a,b);
 return packInk(g.getImageData(0,0,w,h).data,Number($('threshold').value));
}
$('overlay').onchange=()=>{page='home';paint()};
$('layout').onchange=()=>{page='home';paint()};
$('file').onchange=async()=>{
 const f=$('file').files[0];
 if(!f)return;
 try{
  const img=await createImageBitmap(f);
  if(f!==$('file').files[0]){img.close();return}
  if(source)source.close();
  source=img;
  $('zoom').value=100;$('dx').value=$('dy').value=0;
  $('editor').disabled=false;page='home';paint();
  $('hint').textContent='调整构图后导出当前排版的 BIN 文件。';
 }catch(e){$('reset').onclick();$('hint').textContent='无法读取图片，请选择 PNG 或 JPEG。'}
};
$('reset').onclick=()=>{
 if(source)source.close();
 source=null;$('file').value='';$('editor').disabled=true;
 $('hint').textContent='已恢复内置立绘。';paint();
};
$('bin').onclick=()=>{
 if(!source)return;
 const id=+$('layout').value===6?3:Number($('layout').value)%3,data=crop(id),a=document.createElement('a');
 a.href=URL.createObjectURL(new Blob([data]));a.download=id===3?'wallpaper.bin':'ART'+id+'.BIN';a.click();
 setTimeout(()=>URL.revokeObjectURL(a.href),2000);
 if(id===3)return;
 $('hint').textContent=a.download+' · '+data.length+' 字节，请按此文件名保存到 TF 卡根目录。';
};
