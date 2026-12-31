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
let image,download,candidate;
function mockElement(id){
 if(id!=='canvas')return el(id);
 return {getContext:()=>({createImageData:(w,h)=>({data:new Uint8ClampedArray(w*h*4)}),
   putImageData:im=>{candidate=im.data.slice()}}),toDataURL:()=>'data:image/png;base64,preview'};
}
elements.screen.getContext=()=>({createImageData:(w,h)=>({data:new Uint8ClampedArray(w*h*4)}),putImageData:im=>{image=im.data.slice()}});
const document={getElementById:id=>elements[id],createElement:mockElement,querySelectorAll:sel=>sel==='.panel'?groups.tab.map(t=>elements['tab-'+t.dataset.tab]):groups[sel.slice(6,-1)]||[]};
const context={document,location:{protocol:'file:',search:''},setInterval:()=>0,clearInterval,setTimeout:()=>0,clearTimeout,console,Uint8Array,Uint8ClampedArray,TextEncoder,atob,Buffer,confirm:()=>true,Blob,URL:{createObjectURL:b=>{download=b;return 'blob:demo'},revokeObjectURL(){}}};
for(const [,js] of html.matchAll(/<script>([\s\S]*?)<\/script>/g))vm.runInNewContext(js,context);
const wait=()=>new Promise(r=>setImmediate(r));
(async()=>{
 await wait();assert.equal(elements.workspace.className,'');
 assert.equal(elements['preview-state'].textContent,'模拟画面');
 assert(image.length===480000 && image.some(x=>x===0));
 const first=image.slice();
 await groups.layout[1].click();await wait();
 assert.equal(elements['d-page'].textContent,'首页 · A');assert.deepEqual(image,first);
 await elements['layout-cancel'].click();await wait();assert.deepEqual(image,first);
 await groups.layout[1].click();await elements['layout-apply'].click();await wait();
 assert.equal(elements['d-page'].textContent,'首页 · B');
 assert.notDeepEqual(image,first);
 const second=image.slice();
 await groups.page[1].click();await wait();
 assert.equal(elements['d-page'].textContent,'首页 · B');
 assert.match(elements['preview-state'].textContent,/候选.*时钟.*未应用/);
 assert.notDeepEqual(image,second);const clockCandidate=image.slice();
 await elements['page-cancel'].click();await wait();
 assert.deepEqual(image,second);assert.equal(elements['d-page'].textContent,'首页 · B');
 await groups.page[1].click();await wait();assert.deepEqual(image,clockCandidate);
 await elements['page-apply'].click();await wait();
 assert.equal(elements['d-page'].textContent,'时钟');assert.deepEqual(image,clockCandidate);
 await groups.page[2].click();await wait();assert.equal(elements['d-page'].textContent,'时钟');
 assert.match(elements['preview-state'].textContent,/候选.*歌词/);const lyricsCandidate=image.slice();
 await elements['page-apply'].click();await wait();assert.equal(elements['d-page'].textContent,'歌词');assert.deepEqual(image,lyricsCandidate);
 elements['backup-export'].click();
 const data=JSON.parse(await download.text());assert.equal(data.schema,'moedesk-p6');
 assert.deepEqual(Object.keys(data).sort(),['character','display','schema']);
 assert.equal(data.display.layout,1);assert(!JSON.stringify(data).includes('key'));
 elements['backup-import'].files=[{size:100,text:async()=>JSON.stringify({...data,display:{...data.display,layout:2},ai:{api_key:'ignored'}})}];
 await elements['backup-import'].change();await wait();
 assert.equal(elements['backup-status'].textContent,'已导入设置');
 await groups.page[0].click();await elements['page-apply'].click();await wait();assert.equal(elements['d-page'].textContent,'首页 · C');
 assert.equal(groups.layout.length,7);
 const oldHome=image.slice();
 for(let i=3;i<7;i++){
   const before=image.slice();
   candidate=null;await groups.layout[i].click();await wait();assert.deepEqual(image,before);
   assert(candidate?.length===480000);const candidatePixels=candidate.slice();
   await elements['layout-apply'].click();await wait();
   assert.equal(elements['d-page'].textContent,'首页 · '+'ABCDEFG'[i]);assert.notDeepEqual(image,before);assert.deepEqual(image,candidatePixels);
 }
 elements['backup-export'].click();const newBackup=JSON.parse(await download.text());assert.equal(newBackup.display.layout,6);
 await groups.layout[2].click();await elements['layout-apply'].click();await wait();assert.deepEqual(image,oldHome);
 elements['backup-import'].files=[{size:100,text:async()=>JSON.stringify(newBackup)}];await elements['backup-import'].change();await wait();
 assert.equal(elements['d-page'].textContent,'首页 · G');
 await groups.layout[2].click();await elements['layout-apply'].click();await wait();
 for(const id of ['music-windows-download','music-android-download','music-guide-download','music-demo-download']){
   const match=html.match(new RegExp('id="'+id+'"[^>]*href="([^"]+)"[^>]*download="([^"]+)"'));
   assert(match);elements[id].href=match[1];elements[id].download=match[2];
   let prevented=false;elements[id].click({preventDefault(){prevented=true;}});
   assert(prevented);assert.deepEqual(Buffer.from(await download.arrayBuffer()),fs.readFileSync('music_resources/'+match[2]));
 }
 // New dedicated menu, category multi-selection, custom topic and variable count.
 elements.tabs.click({target:{closest:()=>groups.tab.find(t=>t.dataset.tab==='daily')}});
 await wait();await wait();
 assert.equal(elements['tab-daily'].className,'panel');
 assert.equal(elements['daily-cat-anime'].checked,true);
 assert.equal(elements['daily-count-3'].checked,true);
 for(const type of ['anime','music'])elements['daily-cat-'+type].checked=false;
 elements['daily-cat-custom'].checked=true;elements['daily-cat-tech'].checked=true;
 elements['daily-cat-custom'].input();
 assert.equal(elements['daily-custom-row'].className,'');
 await elements['daily-save'].click();assert.match(elements['daily-message'].textContent,/自定义分类必须/);
 elements['daily-custom-topic'].value='摄影技巧';elements['daily-custom-topic'].input();
 elements['daily-count-3'].checked=false;elements['daily-count-5'].checked=true;elements['daily-count-5'].input();
 assert.match(elements['daily-allocation'].textContent,/5 条/);
 await elements['daily-save'].click();await wait();
 assert.equal(elements['daily-count-5'].checked,true);
 assert.equal(elements['daily-cat-tech'].checked,true);
 assert.equal(elements['daily-dirty'].textContent,'');
 await elements['daily-refresh'].click();await wait();
 assert.match(elements['daily-message'].textContent,/模拟推荐已更新/);
 assert.equal(elements['daily-results'].children.length,5);assert(elements['daily-results'].children.every(row=>['科技资讯','自定义'].includes(row.children[0].textContent)));
 elements['daily-count-5'].checked=false;elements['daily-count-1'].checked=true;elements['daily-count-1'].input();
 assert.equal(elements['daily-refresh'].disabled,true);
 await elements['daily-save'].click();await wait();
 await elements['daily-refresh'].click();await wait();
 assert.match(elements['daily-message'].textContent,/模拟推荐已更新/);
 assert.equal(elements['daily-results'].children.length,1);
 elements.tabs.click({target:{closest:()=>groups.tab.find(t=>t.dataset.tab==='dashboard')}});
 await wait();
 await elements['daily-refresh'].click();await wait();
 assert.match(elements['daily-message'].textContent,/模拟推荐已更新/);
 await groups.page[3].click();await wait();assert.equal(elements['d-page'].textContent,'首页 · C');
 assert.match(elements['preview-state'].textContent,/候选.*每日推荐/);const dailyCandidate=image.slice();
 await elements['page-apply'].click();await wait();assert.equal(elements['d-page'].textContent,'每日推荐');assert.deepEqual(image,dailyCandidate);
 assert(!html.includes('id="alarm-enabled"'));
 assert(!html.includes('id="quote-gen"'));assert(!html.includes('id="shuffle"'));
 console.log('P6.2.1 offline: real candidate pixels, cancel restores applied page, apply matches candidate; daily and downloads OK');
})().catch(e=>{console.error(e);process.exitCode=1});
