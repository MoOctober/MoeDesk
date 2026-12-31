require('../web/digits.js');
const P=require('../web/preview-core.js'),fs=require('fs');
const s=P.defaultState();Object.assign(s,{layout:0,wifi_connected:true,battery:{valid:true,percent:97},time:{year:26,mon:12,day:23,hour:8,min:0}});
const items=[
 {type:'anime',title:'夏目友人帐',reason:'温柔奇幻的妖怪日常'},
 {type:'music',title:'日系轻音乐',reason:'清晨适合聆听的旋律'},
 {type:'light_novel',title:'狼与香辛料',reason:'旅行、奇幻与温柔的故事'},
 {type:'japanese',title:'おはよう',reason:'早上好，日常打招呼'},
 {type:'tech',title:'全反射显示屏',reason:'采用环境光，不依赖背光'}];
for(const count of [1,3,5]){
 const state={...s,daily:{config:{enabled:true,count},date:20261223,items:items.slice(0,count)}};
 fs.writeFileSync('previews/daily-'+count+'.pbm',Buffer.concat([Buffer.from('P4\n400 300\n'),Buffer.from(P.render('daily',state).toInkHex(),'hex')]));
}
