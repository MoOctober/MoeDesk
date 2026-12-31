require('../web/digits.js');
const P=require('../web/preview-core.js'),cp=require('child_process');
const s=P.defaultState();Object.assign(s,{layout:0,show_weather:true,time:{year:26,mon:12,day:23,hour:8,min:36}});
function frame(name,page,state=s){
 const pbm=Buffer.concat([Buffer.from('P4\n400 300\n'),Buffer.from(P.render(page,state).toInkHex(),'hex')]);
 cp.execFileSync('convert',['pbm:-','-depth','1','previews/'+name+'.png'],{input:pbm});
}
for(let i=0;i<3;i++)frame('home'+i,'home',{...s,layout:i});
frame('clock','clock');frame('lyrics-waiting','lyrics',{...s,lyricsMode:'waiting'});
frame('daily-waiting','daily',{...s,daily:{config:{enabled:true},date:0,items:[]}});
frame('daily','daily',{...s,daily:{config:{enabled:true},date:20261223,items:[
 {title:'夏目友人帐',reason:'温柔奇幻的妖怪日常'},{title:'Aimer - Ref:rain',reason:'细腻浪漫的旋律'},{title:'狼与香辛料',reason:'旅行、奇幻与温柔的故事'}]}});
