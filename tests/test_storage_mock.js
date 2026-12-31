const fs=require('fs'),vm=require('vm'),assert=require('node:assert/strict');
const script=fs.readFileSync('console/app.js','utf8');
const start=script.indexOf('  const sd={');
const end=script.indexOf('  mockInit();',start);
const ctx={MOCK:true,Blob,TextEncoder,console};
vm.createContext(ctx);
vm.runInContext(script.slice(start,end)+`
(async()=>{
 const info=await sdMeta('info');if(!info.mounted||info.total!==32000000000)throw Error('capacity');
 await sdMeta('mkdir','/测试');
 sd.path='/测试';
 const f=new Blob([new Uint8Array([0,255,10,45])]);
 const name=sdJoin(sd.path,sdValidName('数据.bin'));
 await sdTransfer(name,f);
 let rejected=false;try{await sdTransfer(name,f)}catch{rejected=true}if(!rejected)throw Error('overwrite');
 let data=await sdMeta('list',sd.path,{offset:0});
 if(data.entries.length!==1||data.entries[0].size!==4)throw Error('list');
 const bytes=[...new Uint8Array(await (await sdTransfer(name)).arrayBuffer())];if(bytes.join()!=='0,255,10,45')throw Error('download');
 await sdMeta('rename',name,{dest:'/测试/renamed.bin'});
 rejected=false;try{await sdMeta('delete','/测试')}catch{rejected=true}if(!rejected)throw Error('nonempty');
 await sdMeta('delete','/测试/renamed.bin');await sdMeta('delete','/测试');
 for(let i=0;i<35;i++) await sdMeta('mkdir','/folder'+i);
 data=await sdMeta('list','/',{offset:0});if(data.entries.length!==32||!data.more)throw Error('pagination');
 data=await sdMeta('list','/',{offset:32});if(!data.entries.length||data.more)throw Error('pagination end');
 for(const n of ['../x','..','x.','x\\\\y','x?',' x']){rejected=false;try{sdValidName(n)}catch{rejected=true}if(!rejected)throw Error('bad name '+n);}
 return 'SD mock data: capacity, UTF-8, upload/download byte match, duplicate, rename, empty-folder deletion, pagination and validation passed';
})()`,ctx).then(console.log).catch(e=>{console.error(e);process.exitCode=1});
