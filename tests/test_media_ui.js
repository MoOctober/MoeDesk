/* Smoke test actual standalone scripts in a minimal DOM and compare canvas pixels. */
const fs=require('fs'),vm=require('vm'),assert=require('node:assert/strict');
const html=fs.readFileSync('P6-离线体验.html','utf8');
const elements={},groups={};
function el(id){
  return {id,value:'',className:'',style:{},dataset:{},children:[],disabled:false,
    get textContent(){return this._text||'';},set textContent(v){this._text=v;this.children=[];},classList:{toggle(){}},focus(){},setAttribute(k,v){this[k]=v;},addEventListener(k,f){this[k]=f},
    querySelectorAll(){return this.children},getAttribute(k){return this[k]},
    appendChild(x){this.children.push(x)},click(){return this.clickHandler?.()}};
}
for(const [,id] of html.matchAll(/\bid="([\w-]+)"/g))elements[id]??=el(id);
for(const group of ['tab','layout','page','go']){
  groups[group]=[...html.matchAll(new RegExp('data-'+group+'="([^"]+)"','g'))].map(([,v])=>{
    const e=el(group+v);e.dataset[group]=v;e['data-'+group]=v;return e;
  });
}
elements.tabs.children=groups.tab;
let image,download;
elements.screen.getContext=()=>({createImageData:(w,h)=>({data:new Uint8ClampedArray(w*h*4)}),putImageData:im=>{image=im.data.slice()}});
const document={getElementById:id=>elements[id],createElement:id=>el(id),querySelectorAll:sel=>sel==='.panel'?groups.tab.map(t=>elements['tab-'+t.dataset.tab]):groups[sel.slice(6,-1)]||[]};
const db=new Map();
const context={localStorage:{getItem:k=>db.get(k),setItem:(k,v)=>db.set(k,v)},document,location:{protocol:'file:',search:''},setInterval:()=>0,clearInterval,setTimeout:()=>0,clearTimeout,console,Uint8Array,Uint8ClampedArray,TextEncoder,atob,Buffer,confirm:()=>true,Blob,URL:{createObjectURL:b=>{download=b;return 'blob:demo'},revokeObjectURL(){}}};
for(const [,js] of html.matchAll(/<script>([\s\S]*?)<\/script>/g))vm.runInNewContext(js.replace('  mockInit();','  globalThis.packTest={cropBox,mediaPack,inspectImage,sdDemo,libraryPath,libraryAction,offlineRows}; mockInit();'),context);
const wait=()=>new Promise(r=>setImmediate(r));
(async()=>{
 await wait();
 for(const id of ['media-canvas','media-screen']){
   elements[id].getContext=()=>({createImageData:(w,h)=>({data:new Uint8ClampedArray(w*h*4)}),putImageData:im=>{elements[id].pixels=im.data.slice()}});
 }
 const go=name=>elements.tabs.click({target:{closest:()=>groups.tab.find(t=>t.dataset.tab===name)}});
 const run=async(id)=>{await elements[id].click();await wait();await wait();};
 const pick=async(slot,name,n,value)=>{
   elements['media-slot'].value=String(slot);elements['media-folder'].value=slot<3?'/characters' :'/wallpapers';
   elements['media-file'].files=[{name,size:n,arrayBuffer:async()=>new Uint8Array(n).fill(value).buffer}];
   await elements['media-file'].change();await wait();await wait();
   assert(!elements['media-save'].disabled,elements['media-msg'].textContent);
   elements['media-name'].value=name;
   await run('media-save');
   assert(!elements['media-screen'].hidden,elements['media-msg'].textContent);
   assert.equal(elements['media-screen'].pixels.length,480000);
 };
 go('resources');await wait();await wait();
 await pick(0,'demo-art.bin',5460,0x55);
 assert.equal(elements['d-page'].textContent,'首页 · A');
 assert(!elements['media-apply'].disabled,elements['media-msg'].textContent);
 await run('media-apply');
 assert.match(elements['media-msg'].textContent,/已绑定/);
 await pick(3,'wallpaper.bin',15000,0x80);await run('media-wallpaper');
 assert.match(elements['media-msg'].textContent,/已应用/);
 assert.equal(elements['d-page'].textContent,'壁纸');
 go('pages');await wait();await wait();
 assert.equal(elements['pages-items'].children.length,8);
 elements['pages-boot'].value='clock';elements['pages-seconds'].value='0';
 await run('pages-save');assert.match(elements['pages-msg'].textContent,/已应用/);
 go('office');await wait();await wait();
 elements['work-text-0'].value='复查交换机';elements['work-done-0'].checked=true;
 elements['work-meeting'].value='16:00 项目例会';
 await run('office-save');assert.match(elements['office-msg'].textContent,/已保存/);
 go('monitor');await wait();await wait();assert.match(elements['monitor-state'].textContent,/模拟/);
 assert(!elements['daily-cat-light_novel']&&!elements['daily-cat-japanese']&&!elements['album-save']);
 go('daily');await wait();await wait();
 await run('offline-install');assert.match(elements['offline-message'].textContent,/400 条/);
 assert.match(elements['offline-state'].textContent,/已导入/);
 elements['daily-mode'].value='1';elements['daily-mode'].input();await run('daily-save');
 await run('daily-refresh');assert.match(elements['daily-message'].textContent,/离线内容已更新/);
 assert.equal(elements['daily-results'].children.length,3);
 await run('offline-install');assert.match(elements['offline-message'].textContent,/同名文件/);
 assert(!elements['tab-study']&&!elements['study-save']);
 const {sdDemo,libraryPath:path,libraryAction,offlineRows}=context.packTest;
 assert.throws(()=>offlineRows('constructor\tbad\tbad'));
 assert.throws(()=>offlineRows('anime\tshort'));
 await run('pack-check');assert.match(elements['offline-message'].textContent,/重复标题 0/);
 elements['pack-search'].value='乒乓';elements['pack-search'].input();
 assert(elements['pack-list'].children.length>0);
 const custom=new Blob(['anime\t夏目友人帐\t我的推荐\ncustom\t我的书桌\t保留\n']);
 sdDemo.set(path,custom);
 await libraryAction('merge');
 assert.match(elements['offline-message'].textContent,/新增 399/);
 assert.equal(sdDemo.get(path+'.bak'),custom);
 assert((await sdDemo.get(path).text()).includes('我的推荐'));
 await libraryAction('merge');assert.match(elements['offline-message'].textContent,/未修改/);
 sdDemo.delete(path);await libraryAction('recover');assert.equal(await sdDemo.get(path).text(),await custom.text());
 await libraryAction('merge');assert.match(elements['offline-message'].textContent,/备份未确认/);
 assert.equal(await sdDemo.get(path).text(),await custom.text());
 console.log('PASS SD check, search, merge, preserve, re-run, backup conflict and recovery');
 go('monitor');await wait();await wait();elements['history-enabled'].checked=true;await run('history-save');
 assert.match(elements['history-state'].textContent,/已启用/);
 go('device');await wait();await wait();assert.match(elements['diag-ota'].textContent,/禁止刷写/);
 elements.overlay.value='5';elements['tile-free'].checked=true;
 elements['show-tile-1'].checked=true;elements['show-tile-2'].checked=true;
 elements['tile-reset'].onclick();
 const tile=elements['tile-0'];tile.setPointerCapture=()=>{};
 elements['tile-board'].getBoundingClientRect=()=>({width:200,height:150});
 tile.onpointerdown({button:0,pointerId:1,clientX:0,clientY:0});
 tile.onpointermove({pointerId:1,clientX:0,clientY:40});
 assert.match(elements['tile-note'].textContent,/重叠/);
 await run('p-save');assert.match(elements['p-status'].textContent,/重叠/);
 tile.onpointermove({pointerId:1,clientX:300,clientY:300});
 tile.onpointerup({pointerId:1});assert.equal(tile.title,'X 204 · Y 230');
 tile.onkeydown({key:'ArrowLeft',shiftKey:true,preventDefault(){}});
 await run('p-save');await wait();assert.equal(tile.title,'X 194 · Y 230');
 await run('full-backup-export');const config=JSON.parse(await download.text());
 assert.deepEqual(config.display.tiles,[195+512*230,13+512*92,325+512*12]);
 const {cropBox,mediaPack,inspectImage}=context.packTest;
 assert.deepEqual([...cropBox(800,300,400,300,'cover',100,100,50)],[-400,0,800,300]);
 const g=new Uint8Array(8*3*4).fill(255);g.fill(175,40,43);
 assert.equal(mediaPack(g,8,3,160,false)[1],0);assert.equal(mediaPack(g,8,3,160,false,145)[1],32);
 elements['preset-name'].value='四糸乃';await elements['preset-save'].onclick();
 assert.equal(JSON.parse(db.get('moedesk-demo-presets-11'))[0].name,'四糸乃');
 const asset=config.media.wallpaper,prev=sdDemo.get(asset);
 sdDemo.delete(asset);await elements['preset-apply'].onclick();
 assert.match(elements['preset-note'].textContent,/文件不存在/);
 sdDemo.set(asset,prev);
 elements['tile-reset'].onclick();await run('p-save');
 await elements['preset-apply'].onclick();assert.equal(tile.title,'X 194 · Y 230');
 assert.match(elements['preset-note'].textContent,/已应用/);
 await elements['preset-delete'].onclick();
 assert.equal(JSON.parse(db.get('moedesk-demo-presets-11')).length,0);
 const img=new Uint8Array(2048);img[0]=233;img[1]=4;img[12]=9;new DataView(img.buffer).setUint32(32,0xabcd5432,true);
 img.set(new TextEncoder().encode('moedesk'),80);
 assert.match(await inspectImage(new Blob([img]),4096),/moedesk/);
 await assert.rejects(inspectImage(new Blob([img]),1024));
 for(const i of [0,12,32,80]){img[i]^=1;await assert.rejects(inspectImage(new Blob([img]),4096));img[i]^=1;}
 console.log('PASS crop, ink, preset missing SD/restore/delete, image header rejection');
 console.log('PASS drag, collision, clamp, keyboard, save, reload and backup');
 assert.equal(config.schema,'moedesk-p8');assert.equal(config.daily.mode,1);assert.equal(config.history.enabled,true);
 assert(!JSON.stringify(config).includes('api_key')&&!JSON.stringify(config).includes('password'));
 elements['full-backup-import'].files=[{size:100,text:async()=>JSON.stringify(config)}];
 await elements['full-backup-import'].change();await wait();await wait();assert.match(elements['full-backup-msg'].textContent,/已恢复/);
 console.log('P6.8 simulated console DOM: SD BIN import, candidate, portrait apply, wallpaper apply, page settings UI passed');
})().catch(e=>{console.error(e);process.exitCode=1});
