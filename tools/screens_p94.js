require('../web/digits.js');
const P=require('../web/preview-core.js'),fs=require('fs');
const dir='previews/p94';fs.mkdirSync(dir,{recursive:true});
const s=P.defaultState();Object.assign(s,{time:{year:26,mon:12,day:29,hour:9,min:41},show_weather:true,weather_valid:true,wmo:1,temp_c:12,humidity_pct:62,battery:{valid:true,percent:93}});
s.office={fresh:true,metrics:{cpu:28,ram:64,disk:71,rx:128,tx:32,gateway_ms:2,gateway_loss:0,server_ms:4,server_loss:0,dns:1},tasks:[{text:'检查网络',done:true},{text:'更新记录',done:false}],meeting:'今日会议'};
s.daily={config:{enabled:true},date:20261229,items:[{type:'anime',title:'夏目友人帐',reason:'温柔的妖怪故事'},{type:'music',title:'日系轻音乐',reason:'适合安静的工作时光'},{type:'trivia',title:'雪花形状',reason:'冰晶常具有六重对称'}]};
function save(name,page){fs.writeFileSync(dir+'/'+name+'.pbm',Buffer.concat([Buffer.from('P4\n400 300\n'),Buffer.from(P.render(page,s).toInkHex(),'hex')]))}
for(let i=0;i<6;i++){s.layout=i;save('home'+i,'home')}
for(const page of ['work','network','pc','clock','daily','lyrics'])save(page,page)
