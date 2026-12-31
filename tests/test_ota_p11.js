const fs=require('fs'),assert=require('node:assert/strict'),vm=require('vm');
const src=fs.readFileSync('console/app.js','utf8');
const buffer=new Uint8Array(2048);
buffer.set([233,3]);buffer[12]=9;buffer.set([50,84,205,171],32);
buffer.set(Buffer.from('moedesk'),80);
const f=new Blob([buffer]);
const ui={'ota-file':{files:[f]},'diag-msg':{},'ota-upload':{}};
const events=[];
let allow=true,fail=false;
const ctx={diagBusy:false,MOCK:false,diagState:{ota_ready:true,ota_max:4194304},
 $:id=>ui[id],state:{password:'test'},AbortController,setTimeout,clearTimeout,
 confirm:()=>{events.push('confirm');return allow||events.length===1;},
 backupSnapshot:async()=>{events.push('backup');if(fail)throw Error('failure');},
 fetch:async(url,o)=>{assert.equal(url,'/api/ota');assert.equal(o.body,f);events.push('write');return {ok:true,json:async()=>({ok:true})};},
 diagLoad:async()=>events.push('diagnostics')};
vm.runInNewContext(src.slice(src.indexOf('  async function inspectImage'),src.indexOf('  async function backupSnapshot')),ctx);
(async()=>{
 ctx.diagState.ota_pending=true;await ctx.otaUpload();assert.equal(events.length,0);
 ctx.diagState.ota_pending=false;fail=true;await ctx.otaUpload();
 assert.deepEqual(events,['confirm','backup']);events.length=0;
 fail=false;allow=false;await ctx.otaUpload();assert.deepEqual(events,['confirm','backup','confirm']);events.length=0;
 allow=true;await ctx.otaUpload();assert.deepEqual(events,['confirm','backup','confirm','write','diagnostics']);
 assert.equal(ctx.diagBusy,false);console.log('PASS OTA pending, failed backup, cancellation and confirmed upload simulation');
})().catch(e=>{console.error(e);process.exitCode=1;});
