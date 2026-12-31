require('../web/digits.js')
const P=require('../web/preview-core.js'),fs=require('fs');
for(let layout=0;layout<3;layout++){
 const s=P.defaultState();Object.assign(s,{layout,show_weather:true,time:{year:26,mon:12,day:22,hour:8,min:36}});
 const pbm=Buffer.concat([Buffer.from('P4\n400 300\n'),Buffer.from(P.render('home',s).toInkHex(),'hex')]);
 require('child_process').execFileSync('convert',['pbm:-','previews/home'+layout+'.png'],{input:pbm});
}
