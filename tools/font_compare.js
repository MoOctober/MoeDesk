const path=require('path'),cp=require('child_process'),fs=require('fs');
const project=path.resolve(__dirname,'..'),old=process.argv[2];
for(const [root,name] of [[old,'daily-font-before'],[project,'daily-font-after']]){
 if(!root)continue;
 require(path.join(root,'web/digits.js'));
 const P=require(path.join(root,'web/preview-core.js')),s=P.defaultState();
 Object.assign(s,{layout:0,time:{year:26,mon:12,day:23,hour:8,min:36},wifi_connected:true,battery:{valid:true,percent:97},
 daily:{config:{enabled:true},date:20261223,items:[
  {title:'葬送的芙莉莲',reason:'治愈与奇幻交织，适合日系轻小说爱好者'},
  {title:'花譜',reason:'ヨルシカ・日文假名显示示例'},
  {title:'义妹生活',reason:'日常细腻，符合治愈日常兴趣'}]}});
 const pbm=Buffer.concat([Buffer.from('P4\n400 300\n'),Buffer.from(P.render('daily',s).toInkHex(),'hex')]);
 cp.execFileSync('convert',['pbm:-','-depth','1',path.join(project,'previews',name+'.png')],{input:pbm});
}
