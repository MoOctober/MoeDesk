const fs=require('fs'),vm=require('vm'),assert=require('node:assert/strict');
const script=fs.readFileSync('console/app.js','utf8');
const start=script.indexOf('  const mediaDefault='),end=script.indexOf('  mockInit();',start);
const ctx={MOCK:true,Blob,TextEncoder,console,PAGE_NAMES:{home:'首页',clock:'时钟',lyrics:'歌词',daily:'每日推荐',wallpaper:'壁纸',work:'工作看板',network:'网络监控',pc:'电脑性能'},mock:{page:'home'},sdDemo:new Map()};
vm.createContext(ctx);
vm.runInContext(script.slice(start,end)+`
(async()=>{
 const a=new Uint8Array(8*4).fill(255);
 for(const j of [0,2,7])a.fill(0,j*4,j*4+3);
 if(mediaPack(a,8,1,160,false)[0]!==161)throw Error('MSB row order');
 if(!mediaValidInterval(0)||mediaValidInterval(9)||!mediaValidInterval(10)||mediaValidInterval(601))throw Error('interval');
 sdDemo.set('/a.bin',new Blob([new Uint8Array(5460)]));
 sdDemo.set('/p1.bin',new Blob([new Uint8Array(15000)]));
 sdDemo.set('/p2.bin',new Blob([new Uint8Array(15000).fill(255)]));
 await mediaCall({op:'portrait',slot:0,path:'/a.bin'});
 if((await mediaCall()).portrait[0]!=='/a.bin')throw Error('binding');
 let rejected=false;try{await mediaCall({op:'portrait',slot:2,path:'/a.bin'})}catch{rejected=true}if(!rejected)throw Error('wrong size');
 await mediaCall({op:'wallpaper',path:'/p1.bin'});
 if(mock.page!=='wallpaper'||!(await mediaCall()).order.includes('wallpaper'))throw Error('wallpaper activation');
 await mediaCall({op:'pages',order:['clock','wallpaper'],boot:'clock',seconds:10});
 mediaDemoPageSince=Date.now()-10001;mediaDemoTick();if(mock.page!=='clock')throw Error('auto page');
 rejected=false;try{await mediaCall({op:'pages',order:['clock','clock'],boot:'clock',seconds:0})}catch{rejected=true}if(!rejected)throw Error('duplicate page');
 await mediaCall({op:'portrait',slot:0,path:''});if((await mediaCall()).portrait[0])throw Error('unbind');
 return 'P6.8 browser JS model: pixel packing, bindings, size validation, wallpaper activation, timing, nav and fallback settings passed';
})()`,ctx).then(console.log).catch(e=>{console.error(e);process.exitCode=1});
