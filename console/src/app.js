/*
 * MoeDesk web console.
 *
 * Talks to the firmware's REST API (main/pet_http.c) on the same device that
 * served this page. Open the page with "?mock=1" to run it without a device:
 * every call then goes to a small simulation at the bottom of this file.
 *
 * The console password is kept in page memory only and is
 * sent with each request in the "X-MoeDesk-Password" header. The API key and
 * the Wi-Fi password are never returned by the device, so they never exist in
 * this script's memory either.
 */
'use strict';

(function () {
  var MOCK = location.protocol === 'file:' || /[?&]mock=1(&|$)/.test(location.search);
  var OFFLINE = false;
  let themePreview=null,pendingLayout=null,pendingPage=null,layoutBusy=false,pageBusy=false,dailyEditing=false;
  let pageReady=false,previewEpoch=0,previewQueued=false;
  var PAGE_NAMES = { home: '首页', clock: '时钟', lyrics:'歌词',daily:'每日推荐',wallpaper:'壁纸',work:'工作看板',network:'网络监控',pc:'电脑性能' };
  const DAILY_TYPES={anime:'动漫',music:'音乐',movie:'电影',trivia:'冷知识',tech:'科技资讯',custom:'自定义'};
  const DAILY_COUNTS=[1,3,5];
  var NAME_MAX = 8, LINE_MAX = 9, AUTHOR_MAX = 15;

  var $ = function (id) { return document.getElementById(id); };
  var state = {
    password: "",
    status: null,
    settings: null,
    chars: null,          /* Set of characters the screen can draw, or null */
    tab: 'dashboard',
    timer: null, previewBusy:false
  };

  /* ---------------------------------------------------------------- */
  /* transport                                                         */
  /* ---------------------------------------------------------------- */

  function call(method, path, body, extraHeaders) {
    if (MOCK) {
      return mockCall(method, path, body, state.password);
    }
    var headers = Object.assign({},extraHeaders||{});
    if (state.password) {
      headers['X-MoeDesk-Password'] = state.password;
    }
    var init = { method: method, headers: headers, cache: 'no-store' };
    if (body !== undefined) {
      headers['Content-Type'] = 'application/json';
      init.body = JSON.stringify(body);
    }
    return fetch(path, init).then(function (res) {
      return res.text().then(function (text) {
        var data = null;
        try { data = text ? JSON.parse(text) : null; } catch (e) { /* not JSON */ }
        if (!res.ok) {
          var err = new Error((data && data.error) || ('设备返回错误 ' + res.status));
          err.status = res.status;
          throw err;
        }
        // The font coverage endpoint is UTF-8 plain text, not JSON.
        if(path==='/api/font/chars')return text;
        return data;
      });
    });
  }

  function fail(err) {
    if (err && err.status === 401) {
      showGate(state.password ? 'login' : 'setup');
      return;
    }
    toast((err && err.message) || '连接设备失败', true);
  }

  /* ---------------------------------------------------------------- */
  /* helpers                                                           */
  /* ---------------------------------------------------------------- */

  var toastTimer = null;
  function toast(text, bad) {
    var el = $('toast');
    el.textContent = text;
    el.className = 'toast' + (bad ? ' bad' : '');
    clearTimeout(toastTimer);
    toastTimer = setTimeout(function () { el.className = 'toast hidden'; }, 3500);
  }

  function chars(text) { return Array.from(text || ''); }
  function unsupported(text) {
    if (!state.chars && typeof MoedeskPreview==='undefined') return '';
    return chars(text).filter(function (ch) {
      return ch.codePointAt(0)>0x7F && !(state.chars?state.chars.has(ch):MoedeskPreview.fontHas(ch));
    }).join('');
  }
  function fmtUptime(sec) {
    var m = Math.floor(sec / 60), h = Math.floor(m / 60);
    return (h ? h + ' 小时 ' : '') + (m % 60) + ' 分钟';
  }

  function showTab(name) {
    state.tab = name;
    var tabs = $('tabs').querySelectorAll('button');
    for (var i = 0; i < tabs.length; i++) {
      tabs[i].className = (tabs[i].getAttribute('data-tab')===name?'active':'');
    }
    var panels = document.querySelectorAll('.panel');
    for (var j = 0; j < panels.length; j++) {
      panels[j].className = panels[j].id === 'tab-' + name ? 'panel' : 'panel hidden';
    }
    if (name === 'dashboard') { refresh(); }
    if(name==='daily')loadDaily(true);
    if(name==='storage')sdRun(sdRefresh);
    if(['office','monitor'].includes(name))officeLoad(name);
    if(name==='monitor'){if(monitorExpiry&&Date.now()>=monitorExpiry)monitorDown();historyLoad(false,true);trendRender(true);}
    if(name==='device')diagLoad();
    if(name==='resources'||name==='pages')mediaRun(()=>mediaReload(name),name==='pages'?'pages-msg':'media-msg');
  }

  /* ---------------------------------------------------------------- */
  /* password gate                                                     */
  /* ---------------------------------------------------------------- */

  function showGate(mode) {
    clearInterval(state.timer);
    state.timer = null;
    $('workspace').className = 'hidden';
    $('gate').className = 'gate';
    $('gate-error').className = 'error hidden';
    $('gate-confirm-row').className = 'hidden';
    $('gate-confirm').value = '';
    $('gate-password').value = '';
    if (mode === 'setup') {
      $('gate-title').textContent = '设置管理密码';
      $('gate-text').textContent = '这是第一次使用控制台。请设置一个管理密码，之后每次打开控制台都要输入它。';
      $('gate-confirm-row').className = '';
      $('gate-submit').textContent = '保存并进入控制台';
    } else {
      $('gate-title').textContent = '请输入管理密码';
      $('gate-text').textContent = '这台设备已经设置了管理密码。';
      $('gate-submit').textContent = '进入控制台';
    }
    state.password = '';
    $('gate-password').focus();
  }

  function gateSubmit(ev) {
    ev.preventDefault();
    var err = $('gate-error');
    err.className = 'error hidden';
    var password = $('gate-password').value;
    if (!/^[\x21-\x7E]{4,32}$/.test(password)) {
      err.textContent = '密码需为 4 到 32 个英文字母、数字或符号，不能有空格。';
      err.className = 'error';
      return;
    }
    var setting = !$('gate-confirm-row').className.match(/hidden/);
    if (setting && password !== $('gate-confirm').value) {
      err.textContent = '两次输入的密码不一样。';
      err.className = 'error';
      return;
    }
    if (!setting) state.password = password;
    var step = setting
      ? call('POST', '/api/auth/password', { password: password })
      : call('GET', '/api/status');
    step.then(function () {
      state.password = password;
      enterWorkspace();
    }).catch(function (e) {
      err.textContent = e.status === 401 ? '密码不正确。' : (e.message || '连接设备失败');
      err.className = 'error';
    });
  }

  /* ---------------------------------------------------------------- */
  /* data                                                              */
  /* ---------------------------------------------------------------- */

  function refresh() {
    return call('GET', '/api/status')
      .then(function (result) {
        state.status = result;
        renderStatus();
        setConn(true);
        if(state.tab==="daily"||result.page==="daily")loadDaily(false);
        if(state.tab==="monitor"){
          officeLoad("monitor");
          if(trend.source==='device'&&Date.now()-trend.last>=60000)historyLoad(false,true);
        }
        return paintPreview();
      })
      .catch(function (e) {
        if(state.tab==='monitor')monitorDown();
        if (e.status === 401) { fail(e); } else { setConn(false); $('preview-state').textContent='连接中断 · 上次画面'; }
      });
  }

  function loadSettings() {
    return call('GET', '/api/settings').then(function (s) {
      state.settings = s;
      fillCharacter();
      fillAi();
      fillDisplay();
      fillDevice();
      $('dash-character').textContent='角色 · '+s.character.name;
      syncLayout();
      paintPreview();
    }).catch(fail);
  }

  function setConn(ok) {
    var el = $('conn');
    el.textContent = ok ? (MOCK ? '演示模式' : '已连接设备') : '连接断开，正在重试…';
    el.className = 'conn ' + (ok ? 'ok' : 'bad');
  }

  function enterWorkspace() {
    $('gate').className = 'gate hidden';
    $('workspace').className = '';
    if (MOCK) { $('mockbar').className = 'mockbar'; }
    call('GET', '/api/font/chars').then(function (text) {
      state.chars = text ? new Set(chars(text)) : null;
    }).catch(function () { /* the device still validates on save */ });
    loadSettings();
    showTab('dashboard');
    clearInterval(state.timer);
    state.timer = setInterval(refresh, 3000);
  }

  /* ---------------------------------------------------------------- */
  /* rendering                                                         */
  /* ---------------------------------------------------------------- */

  function renderStatus() {
    var s = state.status;
    if (!s) { return; }
    var wifi = s.wifi;
    var ap = wifi.ap_active;
    var ip = wifi.connected ? wifi.ip : (ap ? wifi.ap_ip : '');
    $('d-wifi').textContent = wifi.connected ? '已连接' : (ap ? '未连接，配置热点已开启' : '未连接');
    $('d-ssid').textContent = wifi.has_network ? wifi.ssid : '尚未配置';
    $('d-ip').textContent = ip || '—';
    $('d-battery').textContent = s.battery.valid ? ('约 ' + s.battery.percent + '%') : '无法读取';
    $('d-time').textContent = s.time.valid
      ? s.time.year + '-' + s.time.month + '-' + s.time.day + ' ' + s.time.hour + ':' + String(s.time.minute).padStart(2, '0')
      : '时间未校准';
    $('d-page').textContent = (PAGE_NAMES[s.page] || s.page)+(s.page==='home'&&Number.isInteger(s.layout)?' · '+('ABCDEFG'[s.layout]||''):'');
    $('battery-fill').style.width=s.battery.valid?Math.max(0,Math.min(100,s.battery.percent))+'%':'0%';
    $('d-weather').textContent=s.weather?.valid?s.weather.temp_c+'°C · '+s.weather.humidity+'%':'暂无数据';
    $('dash-ai').textContent=s.ai?.configured?'已配置':'未配置';
    $('dash-music').textContent=({playing:'同步中',paused:'暂停'})[s.lyrics]||'等待同步';
    syncPage();
    syncLayout();
    $('music-status').textContent=({playing:'设备正在显示歌词',paused:'设备歌词已暂停',waiting:'等待同步'})[s.lyrics]||'等待同步';
    const names={auto:'自动',windows:'Windows',android:'Android',web:'网页',legacy:'P3 旧版',none:'未连接'};
    $('music-active').textContent='来源策略：'+(names[s.lyrics_policy]||'自动')+' · 当前：'+(names[s.lyrics_source]||'未连接');
    $('music-ip').textContent=MOCK?'离线模拟 · 不连接设备':(ip?'设备 IPv4 · '+ip:'设备尚未联网');
    if(!policyPending)$('music-policy').value=['auto','windows','android','web'].includes(s.lyrics_policy)?s.lyrics_policy:'auto';

    $('v-version').textContent = s.device.version;
    $('v-uptime').textContent = fmtUptime(s.device.uptime_s);
    $('v-heap').textContent = Math.round(s.device.free_heap / 1024) + ' KB';
    $('v-sd').textContent = s.sd.available ? '已识别' : '未检测到卡';
    var note = $('v-ap-note');
    if (ap) {
      note.textContent = '设备当前开着配置热点「' + wifi.ap_ssid + '」。连接这个热点后，用 ' +
        wifi.ap_ip + ' 打开控制台；设备成功连上 Wi-Fi 并重启后热点会关闭。';
      note.className = 'muted';
    } else {
      note.className = 'muted hidden';
    }
  }

  /* ---- character tab ---- */

  function checkName() {
    var name = $('c-name').value.trim();
    var n = chars(name).length;
    $('c-name-count').textContent = n + ' / ' + NAME_MAX;
    var problems = [];
    if (!name) { problems.push('角色名称不能为空'); }
    if (n > NAME_MAX) { problems.push('角色名称最多 ' + NAME_MAX + ' 个字'); }
    var bad = unsupported(name);
    if (bad) { problems.push('屏幕无法显示：' + bad); }
    $('c-name').className = problems.length ? 'bad' : '';
    $('c-name-warn').textContent = problems.join('；');
    $('c-name-warn').className = problems.length ? 'warn' : 'warn hidden';
    return problems.length === 0;
  }

  function fillCharacter() {
    $('c-name').value = state.settings.character.name;
    checkName();
    $('c-status').textContent = '';
  }

  function saveCharacter() {
    var ok = checkName();
    if (!ok) {
      $('c-status').textContent = '还有内容需要修改，见上方提示。';
      return;
    }
    call('PUT', '/api/settings', { character: { name: $('c-name').value.trim() } })
      .then(function () {
        $('c-status').textContent = '已保存，屏幕会立即更新。';
        toast('角色设置已保存');
        return Promise.all([loadSettings(), refresh()]);
      })
      .catch(function (e) {
        $('c-status').textContent = e.message || '保存失败';
      });
  }

  /* ---- AI tab ---- */

  let source=null,packed=null,serial=0;
  function previewArt(){
    const cover=Number($('art-slot').value)===2,w=cover?192:168,h=cover?188:260;
    const c=$('art-preview'),msg=$('art-msg');
    packed=null;c.hidden=true;$('art-send').disabled=$('art-download').disabled=true;
    if(!source)return;
    c.width=w;c.height=h;
    const ctx=c.getContext('2d'),raw=source instanceof Uint8Array;
    if(raw&&source.length!==w*h/8){msg.textContent='BIN 长度与位置不符';return}
    if(!raw){
      ctx.fillStyle='white';ctx.fillRect(0,0,w,h);
      const z=Math.max(w/source.width,h/source.height)*Number($('art-z').value)/100;
      const a=z*source.width,b=z*source.height;
      ctx.drawImage(source,(w-a)/2+a*Number($('art-x').value)/100,(h-b)/2+b*Number($('art-y').value)/100,a,b);
    }
    const im=ctx.getImageData(0,0,w,h),p=im.data,t=Number($('art-t').value)*1000;
    packed=raw?source:new Uint8Array(w*h/8);
    for(let j=0;j<w*h;j++){
      const i=j*4,mask=128>>(j%8);
      if(!raw&&299*p[i]+587*p[i+1]+114*p[i+2]<t)packed[j>>3]|=mask;
      p[i]=p[i+1]=p[i+2]=(packed[j>>3]&mask)?0:255;p[i+3]=255;
    }
    ctx.putImageData(im,0,0);c.hidden=false;$('art-send').disabled=$('art-download').disabled=false;
    msg.textContent=w+' × '+h+' · '+packed.length+' 字节'+(raw?' · BIN 不可裁切':'');
  }
  async function chooseArt(){
    const f=$('art-source').files[0],ticket=++serial;
    if(source&&source.close)source.close();
    source=null;previewArt();
    if(!f)return;
    try{
      const next=/\.bin$/i.test(f.name)?new Uint8Array(await f.arrayBuffer()):await createImageBitmap(f);
      if(ticket!==serial){if(next.close)next.close();return}
      source=next;previewArt();
    }catch(e){$('art-msg').textContent='读取失败，请换一张图片或 BIN 文件'}
  }
  async function upload(clear){
    const id=$('art-slot').value,slot='ABC'[Number(id)];
    if(!clear&&!packed)return;
    if(!confirm((clear?'移除':'覆盖')+slot+' 的上传立绘？'))return;
    const msg=$('art-msg');
    try{
      if(!MOCK){
        const r=await fetch('/api/art',{method:clear?'DELETE':'PUT',body:clear?undefined:packed,
          headers:{'X-MoeDesk-Password':state.password,'X-Art-Slot':id,'Content-Type':'application/octet-stream'}});
        if(!r.ok)throw new Error((await r.json()).error||'保存失败');
      }else{mock.art[id]=clear?null:packed.slice();paintPreview();}
      msg.textContent=(MOCK?'模拟 · ':'')+slot+(clear?' 已移除上传图':' 已保存，请切换至对应首页');
    }catch(e){msg.textContent=e.message}
  }
  async function ask(balance){
    const prompt=$('question').value.trim(),out=$(balance?'funds':'answer');
    if(!balance&&!prompt){out.textContent='请先输入问题';return}
    $('ask').disabled=$('balance').disabled=true;
    if(!balance)$('usage').textContent='';
    out.textContent='请求中…';
    try{
      const r=await call('POST','/api/ai',balance?{balance:true}:{prompt});
      out.textContent=(MOCK?'模拟数据 · ':'')+(balance?'余额 '+r.balances.map(x=>x.amount+' '+x.currency).join(' / '):r.reply);
      if(!balance)$('usage').textContent=r.tokens==null?'服务未返回用量':'本次用量 '+r.tokens+' Token';
    }catch(e){out.textContent=e.message}
    finally{$('ask').disabled=$('balance').disabled=false}
  }
  function fillAi() {
    var ai = state.settings.ai;
    $('ai-preset').value='';
    $('a-url').value = ai.base_url;
    $('a-model').value = ai.model;
    $('a-key').value = '';
    $('a-key').placeholder = ai.api_key_set ? '已保存（不再显示）' : 'sk-…';
    $('a-key-state').textContent = ai.api_key_set ? '（已保存）' : '（未设置）';
    $('a-key-clear').checked = false;
    $('a-status').textContent = '';
  }

  function saveAi() {
    var body = { base_url: $('a-url').value.trim(), model: $('a-model').value.trim() };
    var key = $('a-key').value.trim();
    var clear = $('a-key-clear').checked;
    if (!/^[\x21-\x7E]*$/.test(body.base_url) || !/^[\x21-\x7E]*$/.test(body.model)) {
      $('a-status').textContent = '接口地址和模型名只能包含英文字符，不能有空格。';
      return;
    }
    if (clear) {
      body.clear_api_key = true;
    } else if (key) {
      if (!/^[\x21-\x7E]+$/.test(key)) {
        $('a-status').textContent = 'API Key 只能包含英文字符，不能有空格。';
        return;
      }
      body.api_key = key;
    }
    call('PUT', '/api/settings', { ai: body })
      .then(function () {
        $('a-status').textContent = clear ? 'API Key 已清除。' : 'AI 设置已保存。';
        toast('AI 设置已保存');
        return loadSettings();
      })
      .catch(function (e) { $('a-status').textContent = e.message; });
  }

  /* ---- display tab ---- */

  function fillDisplay() {
    const d=state.settings.display;
    $('overlay').value=String(d.overlay||0);loadTiles(d.tiles);
    for(let i=0;i<3;i++)$('clock-'+i).checked=!(d.clock_hide&(1<<i));
    $('cycle').checked=!!d.cycle;
    $('p-weather').checked = !!state.settings.display.show_weather;
    $('p-status').textContent = '';
  }

  const tileDefaults=()=>[[12,12],[12,92],[324,12]];
  let points=tileDefaults(),dragTile=null;
  function tileSize(i){
    return i===0?(+$('overlay').value>4?[196,70]:[124,48]):i===1?[80,32]:[64,32];
  }
  function tileOn(i){return !i||$('show-tile-'+i).checked;}
  function tileValues(){
    return points.map(([x,y],i)=>$('tile-free').checked&&tileOn(i)?1+x+512*y:0);
  }
  function validTiles(v){
    return v===undefined||(Array.isArray(v)&&v.length===3&&v.every(n=>Number.isInteger(n)&&n>=0&&n<=153488&&(!n||(n-1)%512<400))&&(!!v[0]||!v[1]&&!v[2]));
  }
  function loadTiles(v){
    if(!validTiles(v))v=null;
    $('tile-free').checked=!!v?.[0];
    points=tileDefaults().map((p,i)=>{
      if(i)$('show-tile-'+i).checked=!v?.[0]||!!v[i];
      return v?.[i]?[(v[i]-1)%512,Math.floor((v[i]-1)/512)]:p;
    });
    paintTiles();
  }
  function paintTiles(){
    const active=+$('overlay').value>0,free=$('tile-free').checked;
    $('tile-tools').hidden=!active;
    $('tile-panel').hidden=!free;
    if(!active||!free)return true;
    const boxes=[];
    let conflict=false;
    points.forEach((p,i)=>{
      const b=$('tile-'+i),[w,h]=tileSize(i);
      b.hidden=!tileOn(i);
      if(b.hidden)return;
      const x=p[0]=Math.max(0,Math.min(400-w,Math.round(p[0])));
      const y=p[1]=Math.max(0,Math.min(300-h,Math.round(p[1])));
      if(boxes.some(([a,b,c,d])=>x<c&&y<d&&x+w>a&&y+h>b))conflict=true;
      boxes.push([x,y,x+w,y+h]);
      Object.assign(b.style,{left:x/4+'%',top:y/3+'%',width:w/4+'%',height:h/3+'%',fontSize:(i?4:w===124?8:13)+'cqw'});
      b.title='X '+x+' · Y '+y;
    });
    $('tile-note').textContent=conflict?'组件重叠，请移开后再保存。':points.map(([x,y],i)=>tileOn(i)?['时间','日期','状态'][i]+' ('+x+', '+y+')':'').filter(Boolean).join('  ·  ');
    return !conflict;
  }
  function bindTiles(){
    for(const id of ['overlay','tile-free','show-tile-1','show-tile-2'])$(id).addEventListener('change',paintTiles);
    $('tile-reset').onclick=()=>{points=tileDefaults();paintTiles();};
    $('tile-load').onclick=async()=>{
      const c=$('tile-bg');c.hidden=true;
      try{
        const path=(await mediaCall()).wallpaper;
        if(!path)throw Error('请先应用 SD 壁纸');
        const blob=await sdTransfer(path);
        if(blob.size!==15000)throw Error('壁纸应为 400 × 300 单色 BIN');
        mediaBitmap(c,new Uint8Array(await blob.arrayBuffer()),400,300);
        $('tile-msg').textContent='已载入 '+path;
      }catch(e){$('tile-msg').textContent=e.message;}
    };
    points.forEach((_,i)=>{
      const b=$('tile-'+i);
      b.onpointerdown=e=>{
        if(e.button!==0||dragTile)return;
        const r=$('tile-board').getBoundingClientRect();
        b.setPointerCapture(e.pointerId);
        dragTile={id:e.pointerId,i,x:e.clientX,y:e.clientY,p:points[i].slice(),sx:400/r.width,sy:300/r.height};
      };
      b.onpointermove=e=>{
        const d=dragTile;
        if(d?.id!==e.pointerId||d.i!==i)return;
        points[i]=[d.p[0]+(e.clientX-d.x)*d.sx,d.p[1]+(e.clientY-d.y)*d.sy];
        paintTiles();
      };
      b.onlostpointercapture=b.onpointercancel=b.onpointerup=e=>{if(dragTile?.id===e.pointerId)dragTile=null;};
      b.onkeydown=e=>{
        const dir={ArrowLeft:[-1,0],ArrowRight:[1,0],ArrowUp:[0,-1],ArrowDown:[0,1]}[e.key];
        if(!dir)return;
        e.preventDefault();points[i]=points[i].map((n,j)=>n+dir[j]*(e.shiftKey?10:1));paintTiles();
      };
    });
  }
  function saveDisplay() {
    if(!paintTiles()){$('p-status').textContent='请先移开重叠的组件';return;}
    call('PUT', '/api/settings', { display: { tiles:tileValues(),overlay:Number($('overlay').value||0),clock_hide:[0,1,2].reduce((v,i)=>v|($('clock-'+i).checked?0:1<<i),0), cycle: $('cycle').checked, show_weather: $('p-weather').checked } })
      .then(function () {
        $('p-status').textContent = '已保存，首页会立即更新。';
        toast('显示设置已保存');
        return loadSettings().then(refresh);
      })
      .catch(function (e) { $('p-status').textContent = e.message; });
  }

  /* ---- device tab ---- */

  function fillDevice() {
    $('v-ssid').value = state.settings.wifi.ssid;
    $('v-pass').value = '';
  }

  function saveWifi(ev) {
    ev.preventDefault();
    var ssid = $('v-ssid').value.trim();
    var pass = $('v-pass').value;
    var status = $('v-status');
    if (!ssid) { status.textContent = '请填写 Wi-Fi 名称。'; return; }
    if (state.settings.wifi.ssid === ssid && pass === '') {
      status.textContent = '网络没有变化，没有重新连接。';
      return;
    }
    $('v-wifi-save').disabled = true;
    status.textContent = '正在连接，最多需要十几秒…';
    call('POST', '/api/wifi', { ssid: ssid, password: pass })
      .then(function (r) {
        $('v-wifi-save').disabled = false;
        if (r.ok) {
          status.textContent = '已连接。以后请用 http://' + r.ip + ' 打开控制台。';
          toast('Wi-Fi 已切换');
          return Promise.all([loadSettings(), refresh()]);
        }
        status.textContent = r.error + ' 设备仍在原来的网络或配置热点上。';
      })
      .catch(function (e) {
        $('v-wifi-save').disabled = false;
        status.textContent = e.message;
      });
  }

  function changePassword(ev) {
    ev.preventDefault();
    var password = $('v-pass-new').value, status = $('v-pass-status');
    if (!/^[\x21-\x7E]{4,32}$/.test(password)) {
      status.textContent = '密码需为 4 到 32 个英文字母、数字或符号，不能有空格。';
      return;
    }
    if (password !== $('v-pass-confirm').value) {
      status.textContent = '两次输入的密码不一样。';
      return;
    }
    call('POST', '/api/auth/password', { password: password })
      .then(function () {
        state.password = password;
        $('v-pass-new').value = '';
        $('v-pass-confirm').value = '';
        status.textContent = '密码已修改。';
        toast('管理密码已修改');
      })
      .catch(function (e) { status.textContent = e.message; });
  }

  function reboot() {
    if (!confirm('确定重启设备吗？重启大约需要 10 秒。')) { return; }
    call('POST', '/api/reboot', {})
      .then(function () {
        $('v-reboot-status').textContent = '设备正在重启，稍等片刻页面会自动恢复。';
        toast('设备正在重启');
        setConn(false);
      })
      .catch(fail);
  }

  /* ---------------------------------------------------------------- */
  /* start                                                             */
  /* ---------------------------------------------------------------- */

  const lyricClient=Array.from({length:16},()=>Math.floor(Math.random()*256).toString(16).padStart(2,'0')).join('');
  const lyricHeaders={'X-Lyrics-Source':'web','X-Lyrics-Client':lyricClient};
  let lrc=null,base=0,anchor=0,playing=false,sync=false,busy=false,lastKey='',lastSent=0,fileRevision=0,seekDirty=false,policyPending=false;
  const position=()=>base+(playing?performance.now()-anchor:0);
  async function musicTick(force=false){
    if(!sync||!state.password||busy||!lrc)return;
    if(!force&&performance.now()-lastSent<250)return;
    const ms=position(),idx=MoeLyrics.at(lrc.rows,ms);
    const current=idx<0?'♪':lrc.rows[idx].text,next=lrc.rows[idx]?.secondary||lrc.rows[idx+1]?.text||'';
    const key=JSON.stringify([idx,current,next,$('music-title').value,$('music-artist').value,playing]);
    if(!seekDirty&&document.activeElement!==$('music-seek'))$('music-seek').value=Math.floor(ms/100)/10;
    if(!force&&key===lastKey&&performance.now()-lastSent<5000)return;
    busy=true;
    try{
      const bits=MoeLyrics.render($('music-canvas'),$('music-title').value,$('music-artist').value,current,next);
      if(MOCK){
        if(mock.status.lyrics_policy!=='auto'&&mock.status.lyrics_policy!=='web')throw Error('歌词来源已锁定');
        if(mock.status.lyrics_source&&mock.status.lyrics_source!=='none'&&mock.status.lyrics_source!=='web')throw Error('歌词由其他客户端占用');
        mock.status.lyrics=playing?'playing':'paused';mock.status.lyrics_source='web';mock.lyricsBits=bits.slice();paintPreview();
      }else{
        const r=await fetch('/api/lyrics',{method:'PUT',body:bits,signal:typeof AbortSignal!=='undefined'&&AbortSignal.timeout?AbortSignal.timeout(6000):undefined,headers:Object.assign({},lyricHeaders,{'X-MoeDesk-Password':state.password,'X-Lyrics-State':playing?'playing':'paused','Content-Type':'application/octet-stream'})});
        if(!r.ok)throw Error(r.status===409?'另一来源正在同步，请先切换来源':('设备拒绝歌词帧 '+r.status));
      }
      lastKey=key;lastSent=performance.now();
      $('music-message').textContent=(MOCK?'模拟 · ':'')+(playing?'同步中':'已暂停')+' · '+(idx+1)+' / '+lrc.rows.length;
    }catch(e){lastSent=performance.now();$('music-message').textContent='同步失败：'+e.message}
    finally{busy=false}
  }
  async function MusicStop(){
    playing=false;sync=false;base=0;lastKey='';seekDirty=false;
    $('music-seek').value=0;
    // Wait for previous frame to finish, then clear so it cannot overwrite the stop.
    while(busy)await new Promise(r=>setTimeout(r,100));
    try{
      await call('DELETE','/api/lyrics',undefined,lyricHeaders);await refresh();
      $('music-message').textContent='同步停止';
    }catch(e){$('music-message').textContent='清除失败，将在超时后停止显示'}
  }
  async function applyMusicPolicy(){
    const source=$('music-policy').value;
    if(!['auto','windows','android','web'].includes(source))return;
    if(!confirm('释放当前歌词来源并应用新选择？'))return;
    if(source!=='web'&&source!=='auto'){sync=false;playing=false;}
    while(busy)await new Promise(r=>setTimeout(r,100));
    try{
      await call('PUT','/api/lyrics/source',{source});
      lastKey='';policyPending=false;$('music-policy-status').textContent='已应用';
      await refresh();
    }catch(e){$('music-policy-status').textContent=e.message;}
  }
  function MusicPage(page){return call('PUT','/api/page',{page}).then(()=>{setPageCandidate(null);return refresh();}).catch(e=>{$('music-message').textContent=e.message;fail(e)})}
  async function loadMusicText(text,fallback,rev){
    const parsed=MoeLyrics.parse(text);
    if(rev!==fileRevision)return;
    if(sync)await MusicStop();
    if(rev!==fileRevision)return;
    lrc=parsed;base=0;playing=false;sync=false;seekDirty=false;lastKey='';
    $('music-seek').value=0;
    $('music-title').value=lrc.title||fallback;
    $('music-artist').value=lrc.artist;
    MoeLyrics.render($('music-canvas'),$('music-title').value,$('music-artist').value,'♪',lrc.rows[0].text);
    $('music-message').textContent='已导入 '+lrc.rows.length+' 行，点击开始同步';
  }
  async function chooseMusic(){
    const rev=++fileRevision,f=$('music-file').files[0];
    if(!f)return;
    try{
      if(f.size>524288)throw Error('文件太大');
      await loadMusicText(await f.text(),f.name.replace(/\.lrc$/i,''),rev);
    }catch(e){if(rev===fileRevision)$('music-message').textContent=e.message}
  }
  async function loadMusicDemo(){
    const rev=++fileRevision;
    try{
      const uri=$('music-demo-download').getAttribute('href');
      const prefix='data:text/plain;charset=utf-8,';
      if(!uri||!uri.startsWith(prefix))throw Error('示例资源不可用');
      $('music-file').value='';
      await loadMusicText(decodeURIComponent(uri.slice(prefix.length)),'MoeDesk 原创测试',rev);
    }catch(e){if(rev===fileRevision)$('music-message').textContent=e.message}
  }
  function musicStart(){
    if(!lrc){$('music-message').textContent='请先导入 LRC';return}
    if(!playing){anchor=performance.now();playing=true}
    sync=true;musicTick(true);
  }
  function musicPause(){if(!sync)return;base=position();playing=false;musicTick(true)}
  function musicSeek(){
    const n=Number($('music-seek').value);
    if(!Number.isFinite(n)||n<0||n>60000)return;
    base=n*1000;anchor=performance.now();seekDirty=false;musicTick(true)
  }

  function syncLayout(){
    if(!state.settings)return;
    const applied=Number(state.settings.display.layout||0);
    document.querySelectorAll('[data-layout]').forEach(b=>{
      const n=Number(b.dataset.layout);
      b.classList.toggle('selected',n===applied);
      b.classList.toggle('pending',n===pendingLayout);
      b.setAttribute('aria-pressed',String(n===(pendingLayout??applied)));
    });
    $('layout-applied').textContent='已保存 '+ 'ABCDEFG'[applied];
    $('layout-pending').textContent=pendingLayout===null?'尚未修改':'待应用 '+ 'ABCDEFG'[pendingLayout];
    $('layout-candidate').hidden=pendingLayout===null;
    if(pendingLayout!==null){
      $('layout-candidate-image').src=themePreview?.id===pendingLayout?themePreview.src:$('layout-thumb-'+pendingLayout).src;
      $('layout-candidate-label').textContent='样式 '+ 'ABCDEFG'[pendingLayout]+' · 未应用';
    }
    $('layout-apply').disabled=pendingLayout===null||layoutBusy;
    $('layout-cancel').disabled=pendingLayout===null||layoutBusy;
  }
  function syncPage(){
    const applied=state.status?.page||'home';
    document.querySelectorAll('[data-page]').forEach(b=>{
      b.disabled=Array.isArray(state.status?.enabled_pages)&&!state.status.enabled_pages.includes(b.dataset.page);
      b.classList.toggle('selected',b.dataset.page===applied);
      b.classList.toggle('pending',b.dataset.page===pendingPage);
      b.setAttribute('aria-pressed',String(b.dataset.page===(pendingPage??applied)));
    });
    $('page-pending').textContent=pendingPage?'待应用 '+PAGE_NAMES[pendingPage]:'当前：'+PAGE_NAMES[applied];
    $('page-apply').disabled=!pendingPage||!pageReady||pageBusy;
    $('page-cancel').disabled=!pendingPage||pageBusy;
  }
  function setPageCandidate(page){
    pendingPage=page;pageReady=false;previewEpoch++;
    $('screen-save').disabled=true;
    $('screen').style.opacity='0.45';
    $('preview-state').textContent=page?'候选预览加载中':'设备画面加载中';
    $('screen-note').textContent=page?'正在生成 '+PAGE_NAMES[page]+' 候选画面；设备未切换。':'正在读取已应用页面。';
    syncPage();
    return paintPreview();
  }
  async function applyPage(){
    if(!pendingPage||!pageReady||pageBusy)return;
    if(Array.isArray(state.status?.enabled_pages)&&!state.status.enabled_pages.includes(pendingPage)){toast('请先在页面管理启用该页',true);return;}
    const page=pendingPage;
    pageBusy=true;syncPage();
    try{
      await call('PUT','/api/page',{page});
      // Candidate was not transmitted to the panel. Device now commits page.
      pendingPage=null;pageReady=false;previewEpoch++;
      $('preview-state').textContent='已应用 · 正在读取设备帧';
      await refresh();
    }
    catch(e){fail(e);}finally{pageBusy=false;syncPage();}
  }
  // Both the saved frame and the candidate use the current mock clock, weather,
  // bindings and SD data. Rendering a candidate never mutates the applied state.
  async function mockScreenFrame(page,layout){
    if(typeof MoedeskPreview==='undefined')throw Error('请打开离线体验文件');
    const status=state.status,d=state.settings.display,t=status.time;
    const s=MoedeskPreview.defaultState();
    Object.assign(s,{tiles:d.tiles,overlay:d.overlay||0,clock_hide:d.clock_hide||0,character_name:state.settings.character.name,layout:Number(layout??status.layout??d.layout??0),show_weather:!!d.show_weather,
      time_valid:t.valid,time:{year:t.year%100,mon:t.month,day:t.day,hour:t.hour,min:t.minute},
      weather_valid:status.weather.valid,wmo:2,temp_c:status.weather.temp_c,humidity_pct:status.weather.humidity,
      battery:status.battery,wifi_connected:status.wifi.connected,
      lyricsMode:status.lyrics,lyricsBits:mock.lyricsBits,daily:mock.daily});
    if(page==='wallpaper'||(page==='home'&&s.layout===6&&s.overlay)){
      const blob=sdDemo.get(mediaDemo.wallpaper);
      s.wallpaperBits=blob?.size===15000?new Uint8Array(await blob.arrayBuffer()):null;
    }else if(['work','network','pc'].includes(page))s.office=await officeCall();
    else if(page==='home'&&s.layout!==6){
      const slot=s.layout%3,blob=sdDemo.get(mediaDemo.portrait[slot]);
      s.art=mock.art[slot];
      if(blob?.size===mediaDimensions(slot).reduce((a,b)=>a*b,1)/8)s.art=new Uint8Array(await blob.arrayBuffer());
    }
    return MoedeskPreview.render(page,s).fb;
  }
  async function quickLayout(id){
    if(layoutBusy)return;
    pendingLayout=id;themePreview=null;syncLayout();
    // Firmware uses current time, settings and mapped custom portrait in an offscreen frame.
    try{
      if(MOCK){
        const fb=await mockScreenFrame('home',id);if(pendingLayout!==id)return;
        const c=document.createElement('canvas');c.width=400;c.height=300;
        const g=c.getContext('2d'),im=g.createImageData(400,300);
        fb.forEach((ink,i)=>{im.data.fill(ink?0:255,4*i,4*i+3);im.data[4*i+3]=255;});
        g.putImageData(im,0,0);themePreview={id,src:c.toDataURL('image/png')};syncLayout();return;
      }
      const res=await fetch('/api/preview',{method:'POST',headers:{'X-MoeDesk-Password':state.password,'Content-Type':'application/json'},body:JSON.stringify({page:'home',layout:id}),cache:'no-store',signal:typeof AbortSignal!=='undefined'&&AbortSignal.timeout?AbortSignal.timeout(6000):undefined});
      if(!res.ok)throw Error('候选画面暂不可用');
      const raw=new Uint8Array(await res.arrayBuffer());if(raw.length!==15000||pendingLayout!==id)return;
      const c=document.createElement('canvas');c.width=400;c.height=300;mediaPanelBitmap(c,raw);
      themePreview={id,src:c.toDataURL('image/png')};syncLayout();
    }catch(e){if(pendingLayout===id)$('layout-candidate-label').textContent='静态参考图 · 实机候选预览暂不可用';}
  }
  async function applyLayout(){
    if(pendingLayout===null||layoutBusy)return;
    layoutBusy=true;syncLayout();
    try{
      await call('PUT','/api/layout',{layout:pendingLayout});
      pendingLayout=null;themePreview=null;pendingPage=null;pageReady=false;previewEpoch++;
      await loadSettings();await refresh();toast('已应用首页样式');
    }catch(e){fail(e);await loadSettings();await refresh();}
    finally{layoutBusy=false;syncLayout();syncPage();}
  }
  const offlinePack = "MOEDESK_OFFLINE_TSV";
  let offlineBusy=false,offlineMockRows=[];
  function offlineRows(raw){
    const rows=[];let physical=0;for(const line of raw.split(/\r?\n/)){
      if(++physical>100000+(raw.endsWith('\n')?1:0))throw Error('最多 10 万行');
      if(!line)continue;const p=line.split('\t');
      if(p.length!==3||!Object.prototype.hasOwnProperty.call(DAILY_TYPES,p[0])||!p[1].trim()||!p[2].trim()||new TextEncoder().encode(p[1]).length>=100||new TextEncoder().encode(p[2]).length>=145||/[\x00-\x1f\x7f]/.test(p[1]+p[2]))throw Error('内容格式错误：'+line.slice(0,35));
      rows.push({type:p[0],title:p[1],reason:p[2]});if(rows.length>100000)throw Error('最多 10 万条');
    }if(!rows.length)throw Error('内容包为空');return rows;
  }
  const libraryPath='/moedesk-offline.tsv';
  const libraryKey=r=>r.title.trim().normalize('NFKC').toLowerCase();
  async function readPack(file){
    if(!file.size||file.size>8388608)throw Error('文件为空或超过 8 MiB');
    const bytes=await file.arrayBuffer();
    const text=typeof TextDecoder!=='undefined'?new TextDecoder('utf-8',{fatal:true}).decode(bytes):await file.text();
    return offlineRows(text.replace(/^\uFEFF/,''));
  }
  function encodePack(rows){
    const blob=new Blob([rows.map(r=>[r.type,r.title,r.reason].join('\t')).join('\n')+'\n'],{type:'text/tab-separated-values'});
    if(blob.size>8388608||rows.length>100000)throw Error('合并后超过文件限制');
    return blob;
  }
  async function verifiedUpload(path,file){
    await sdTransfer(path,file);
    const copy=await sdTransfer(path);
    const a=new Uint8Array(await file.arrayBuffer()),b=new Uint8Array(await copy.arrayBuffer());
    if(a.length!==b.length||a.some((v,i)=>v!==b[i]))throw Error('回读校验失败，请检查 '+path);
  }
  let catalogue=[],catalogueSource='内置';
  function showCatalogue(rows,source){
    catalogue=rows;catalogueSource=source;
    const type=$('pack-type').value,query=$('pack-search').value.trim().toLowerCase();
    const matches=rows.filter(r=>(!type||r.type===type)&&(!query||(r.title+' '+r.reason).toLowerCase().includes(query)));
    $('pack-count').textContent=source+'库 · '+matches.length+' / '+rows.length+' 条'+(matches.length>12?' · 显示前 12 条':'');
    const box=$('pack-list');box.textContent='';
    for(const r of matches.slice(0,12)){
      const item=document.createElement('div');
      for(const [tag,value] of [['small',DAILY_TYPES[r.type]],['strong',r.title],['span',r.reason]]){
        const node=document.createElement(tag);node.textContent=value;item.appendChild(node);
      }
      box.appendChild(item);
    }
  }
  async function libraryAction(mode,file){
    if(offlineBusy)return;
    offlineBusy=true;
    const message=$('offline-message');
    const controls=['offline-install','offline-custom','pack-check','pack-merge','pack-recover'];
    controls.forEach(id=>$(id).disabled=true);
    message.textContent='正在检查内容库…';
    try{
      const backup=libraryPath+'.bak',stage='/daily-'+Date.now()+'.tmp';
      let rows,report;
      if(mode==='recover'){
        const old=await sdTransfer(backup);rows=await readPack(old);
        if(!confirm('从备用库恢复 '+rows.length+' 条。现有主文件须先在存储管理中改名保留。'))return;
        await verifiedUpload(libraryPath,old);
        report='已从备用库恢复 '+rows.length+' 条';
      }else if(mode==='install'){
        rows=await readPack(file);
        await verifiedUpload(libraryPath,encodePack(rows));
        report='已导入 '+rows.length+' 条，回读一致。保存离线或自动模式后可立即生成。';
      }else{
        const original=await sdTransfer(libraryPath);
        rows=await readPack(original);
        const keys=new Set(rows.map(libraryKey));
        report='结构检查通过，共 '+rows.length+' 条，重复标题 '+(rows.length-keys.size)+' 条。';
        if(mode==='merge'){
          const extra=offlineRows(offlinePack).filter(r=>!keys.has(libraryKey(r)));
          if(!extra.length){message.textContent='内置标题均已存在，未修改文件。';showCatalogue(rows,'SD');return;}
          const merged=rows.concat(extra),output=encodePack(merged);
          if(!confirm('保留原有 '+rows.length+' 条，新增 '+extra.length+' 条。同名以原库为准。原文件将另存为 .bak，已有备份时停止。'))return;
          await verifiedUpload(stage,output);
          const current=new Uint8Array(await (await sdTransfer(libraryPath)).arrayBuffer());
          const before=new Uint8Array(await original.arrayBuffer());
          if(current.length!==before.length||before.some((v,i)=>v!==current[i]))throw Error('内容库已变化，停止更新。临时文件 '+stage);
          try{await sdMeta('rename',libraryPath,{dest:backup});}
          catch(e){throw Error('备份未确认，请检查主库和 .bak。临时文件 '+stage+'。'+e.message);}
          try{await sdMeta('rename',stage,{dest:libraryPath});}
          catch(e){
            try{await sdMeta('rename',backup,{dest:libraryPath});}
            catch(err){throw Error('请核对主库、备用库和 '+stage+'，未执行覆盖。');}
            throw Error('已回退至原库。临时文件 '+stage);
          }
          rows=merged;report='已新增 '+extra.length+' 条，原库保存在 '+backup;
        }
      }
      if(MOCK)offlineMockRows=rows;
      showCatalogue(rows,'SD');message.textContent=report;
      await loadDaily(false);
    }catch(e){message.textContent=e.message;if(e.status===401)fail(e);}
    finally{
      if(message.textContent==='正在检查内容库…')message.textContent='操作已取消';
      offlineBusy=false;controls.forEach(id=>$(id).disabled=false);
    }
  }
  const offlineInstall=file=>libraryAction('install',file);
  async function loadDaily(fill){
    try{
      const d=await call('GET','/api/daily');
      state.daily=d;
      if((fill||state.tab==='daily')&&!dailyEditing){
        $('daily-enabled').checked=d.config.enabled;
        $('daily-mode').value=String(d.config.mode||0);
        $('daily-time').value=String(Math.floor(d.config.minute/60)).padStart(2,'0')+':'+String(d.config.minute%60).padStart(2,'0');
        $('daily-preference').value=d.config.preference;
        $('daily-custom-topic').value=d.config.custom_topic||'';
        for(const id of Object.keys(DAILY_TYPES))$('daily-cat-'+id).checked=(d.config.categories||['anime','music']).includes(id);
        for(const n of DAILY_COUNTS)$('daily-count-'+n).checked=n===(d.config.count||3);
        syncDailyForm();
      }
      $('offline-state').textContent=d.offline_bytes?'已导入 · '+sdBytes(d.offline_bytes):'尚未导入';
      $('daily-badge').textContent=d.busy?'生成中':d.config.enabled?'已启用':'已关闭';
      $('daily-message').textContent=(d.date?'缓存日期 '+d.date+' · ':'')+d.message+(d.tokens?' · 本次 '+d.tokens+' Token':'')+(MOCK?' · 示例数据，未调用 AI':'');
      $('daily-refresh').disabled=d.busy||!d.config.enabled||dailyEditing;
      $('daily-save').disabled=d.busy;
      const list=$('daily-results');list.textContent='';
      if(d.config.enabled)for(const row of d.items){
        const card=document.createElement('article');card.className='daily-result';
        const type=document.createElement('span');type.className='muted';type.textContent=DAILY_TYPES[row.type]||'其他';
        const h=document.createElement('h3');h.textContent=row.title;
        const p=document.createElement('p');p.textContent=row.reason;
        card.appendChild(type);card.appendChild(h);card.appendChild(p);
        const missing=[...new Set(unsupported(row.title+row.reason))].slice(0,20).join('');
        if(missing){const warn=document.createElement('p');warn.className='hint';warn.textContent='屏幕字库未覆盖：'+missing+'（板上显示方框，网页保留原文）';card.appendChild(warn);}
        list.appendChild(card);
      }
      if((state.status?.page==='daily'||pendingPage==='daily')&&MOCK)paintPreview();
    }catch(e){$('daily-message').textContent=e.message;}
  }
  function dailySelection(){
    return Object.keys(DAILY_TYPES).filter(id=>$('daily-cat-'+id).checked);
  }
  function dailyQuantity(){
    return DAILY_COUNTS.find(n=>$('daily-count-'+n).checked)||0;
  }
  function syncDailyForm(){
    const categories=dailySelection(),count=dailyQuantity(),n=categories.length;
    $('daily-custom-row').className=categories.includes('custom')&&Number($('daily-mode').value)!==1?'':'hidden';
    $('daily-selected').textContent='已选 '+n+' 类';
    $('daily-allocation').textContent=!n?'请至少选择一类内容。':count<n?'每日共 '+count+' 条，所选分类逐日轮换。':count===n?'每日共 '+count+' 条，每类 1 条。':'每日共 '+count+' 条，均衡分配至 '+n+' 个分类，多余条目逐日轮换。';
    $('daily-dirty').textContent=dailyEditing?'有未保存的设置':'';
    $('daily-refresh').disabled=dailyEditing||!!state.daily?.busy||!state.daily?.config.enabled;
  }
  async function saveDaily(){
    const t=$('daily-time').value,p=$('daily-preference').value.trim(),categories=dailySelection(),count=dailyQuantity();
    const topic=$('daily-custom-topic').value.trim(),bytes=x=>new TextEncoder().encode(x).length;
    if(!/^([01]\d|2[0-3]):[0-5]\d$/.test(t)||bytes(p)>240||bytes(topic)>120||!categories.length||!DAILY_COUNTS.includes(count)||(Number($('daily-mode').value)!==1&&categories.includes('custom')&&!topic)||/[\x00-\x1f\x7f]/.test(p+topic)){
      $('daily-message').textContent='请检查时间、分类、推荐数量及字节长度，自定义分类必须填写主题。';return;
    }
    if(state.daily?.busy)return;
    $('daily-save').disabled=true;
    try{await call('PUT','/api/daily',{mode:Number($('daily-mode').value||0),enabled:$('daily-enabled').checked,minute:Number(t.slice(0,2))*60+Number(t.slice(3)),preference:p,categories,count,custom_topic:topic});dailyEditing=false;await loadDaily(true);toast('推荐设置已保存');}
    catch(e){$('daily-message').textContent=e.message;}
    finally{$('daily-save').disabled=!!state.daily?.busy;syncDailyForm();}
  }
  async function refreshDaily(){
    if(dailyEditing){$('daily-message').textContent='请先保存推荐设置。';return;}
    const local=Number(state.daily?.config.mode)===1;
    if(!confirm(MOCK?'生成本地模拟推荐？':local?'确定从 SD 卡生成今天的推荐？不会调用 AI。':'确定生成今天的推荐？在线模式可能产生 API 费用。'))return;
    $('daily-refresh').disabled=true;
    try{await call('POST','/api/daily');await loadDaily(false);}
    catch(e){$('daily-message').textContent=e.message;}
    finally{syncDailyForm();}
  }
  async function paintPreview(){
    if(state.tab!=='dashboard'||!state.status||!state.settings)return;
    const canvas=$('screen');
    if(!canvas.getContext)return;
    if(state.previewBusy){previewQueued=true;return;}
    state.previewBusy=true;
    const epoch=previewEpoch,candidate=pendingPage;
    const page=candidate||state.status.page;
    try{
      const ctx=canvas.getContext('2d'),im=ctx.createImageData(400,300);
      let ink;
      if(MOCK){
        const fb=await mockScreenFrame(page);
        ink=(x,y)=>fb[y*400+x]!==0;
      }else{
        const opts={headers:{'X-MoeDesk-Password':state.password},cache:'no-store',signal:typeof AbortSignal!=='undefined'&&AbortSignal.timeout?AbortSignal.timeout(6000):undefined};
        if(candidate){
          opts.method='POST';opts.headers['Content-Type']='application/json';opts.body=JSON.stringify({page});
        }
        const res=await fetch(candidate?'/api/preview':'/api/screen',opts);
        if(epoch!==previewEpoch)return;
        if(res.status===401){fail(Object.assign(new Error('登录过期'),{status:401}));return;}
        if(!res.ok)throw Error(candidate?'候选画面暂不可用，请重新选择或刷新':'屏幕数据暂不可用');
        const raw=new Uint8Array(await res.arrayBuffer());
        if(raw.length!==15000)throw Error('屏幕数据长度异常');
        ink=(x,y)=>{const inv=299-y;return !(raw[(x>>1)*75+(inv>>2)]&(1<<(7-((inv%4)*2+x%2))))};
      }
      // Ignore an old response after rapid selection, cancel, or apply.
      if(epoch!==previewEpoch||state.tab!=='dashboard')return;
      for(let y=0;y<300;y++)for(let x=0;x<400;x++){let i=(y*400+x)*4,c=ink(x,y)?0:255;im.data[i]=im.data[i+1]=im.data[i+2]=c;im.data[i+3]=255}
      ctx.putImageData(im,0,0);canvas.style.opacity='1';$('screen-save').disabled=false;
      if(candidate){
        pageReady=true;
        $('preview-state').textContent='候选 · '+PAGE_NAMES[candidate]+' · 未应用';
        $('screen-note').textContent='正在预览 '+PAGE_NAMES[candidate]+'。设备仍显示 '+PAGE_NAMES[state.status.page]+'；点击应用页面才切换，取消恢复设备画面。';
      }else{
        $('preview-state').textContent=MOCK?'模拟画面':'设备帧 · '+new Date().toLocaleTimeString();
        $('screen-note').textContent=MOCK?'选择页面可先预览；应用才切换模拟设备。':'设备最近一次完成的绘制帧；选择页面先预览，点击应用才切换实板。';
      }
      syncPage();
    }catch(e){
      if(epoch!==previewEpoch)return;
      if(candidate){pageReady=false;syncPage();canvas.style.opacity='0.45';$('screen-save').disabled=true;}
      $('preview-state').textContent=candidate?'候选预览不可用':'预览不可用';
      $('screen-note').textContent=e.message+'；保留上次画面。';
    }finally{
      state.previewBusy=false;
      if(previewQueued){previewQueued=false;void paintPreview();}
    }
  }
  function download(data,name,type){
    const a=document.createElement('a');a.href=URL.createObjectURL(new Blob([data],{type}));a.download=name;a.click();setTimeout(()=>URL.revokeObjectURL(a.href),2000);
  }
  // The only supported input is the device's numeric CSV. No file is uploaded.
  const HISTORY_KEYS='date,minute,cpu,ram,disk,rx,tx,gateway_ms,gateway_loss,server_ms,server_loss,dns'.split(',');
  const PLOTS={
    pc:[['cpu','CPU','%'],['ram','内存','%'],['disk','系统盘','%']],
    traffic:[['rx','下载',' KiB/s'],['tx','上传',' KiB/s']],
    rtt:[['gateway_ms','网关',' ms'],['server_ms','服务器',' ms']],
    loss:[['gateway_loss','网关丢包','%'],['server_loss','服务器丢包','%']]
  };
  const PENS=['#276a96','#18836e','#b86a34'];
  function minuteOf(row){
    const d=row.date,y=Math.floor(d/10000),m=Math.floor(d/100)%100,day=d%100;
    if(y<2000||y>2099||row.minute<0||row.minute>=1440)return NaN;
    const time=Date.UTC(y,m-1,day);
    if(new Date(time).getUTCDate()!==day||m<1||m>12)return NaN;
    return time/60000+row.minute;
  }
  function historyRows(rows){
    const byMinute=new Map();
    let bad=0,duplicates=0;
    const limits=[20991231,1439,100,100,100,10000000,10000000,60000,100,60000,100,1];
    for(const r of rows){
      if(!r||!HISTORY_KEYS.every((k,i)=>Number.isInteger(r[k])&&r[k]>=-1&&r[k]<=limits[i])){
        bad++;continue;
      }
      const t=minuteOf(r);
      if(!Number.isFinite(t)||['gateway','server'].some(k=>{
        const loss=r[k+'_loss'],ms=r[k+'_ms'];
        return (loss<0||loss===100)?ms!==-1:ms<0;
      })){bad++;continue;}
      if(byMinute.has(t))duplicates++;
      byMinute.set(t,{...r,t});
    }
    return {rows:[...byMinute.values()].sort((a,b)=>a.t-b.t),bad,duplicates};
  }
  function readHistoryCSV(text){
    const lines=text.replace(/^\uFEFF/,'').trimEnd().split(/\r?\n/);
    if(lines.shift()!==HISTORY_KEYS.join(','))throw Error('文件表头不匹配，请使用 MoeDesk 监控 CSV。');
    if(lines.length>25000)throw Error('文件超过 25,000 条记录。');
    const rows=lines.map(line=>{
      const v=line.split(',');
      if(v.length!==HISTORY_KEYS.length||v.some(x=>!/^(-1|[0-9]{1,8})$/.test(x)))return null;
      const row={};HISTORY_KEYS.forEach((k,i)=>row[k]=Number(v[i]));return row;
    });
    return rows;
  }
  function makeHistoryCSV(rows){
    return [HISTORY_KEYS.join(','),...rows.map(r=>HISTORY_KEYS.map(k=>r[k]).join(','))].join('\r\n')+'\r\n';
  }
  function demoSamples(n){
    const rows=[];
    for(let i=0;i<n;i++){
      const x=i-n+60;
      if(x===32||x===33)continue;
      const dt=new Date(Date.UTC(2026,11,30,15,0)+x*60000);
      const r={date:dt.getUTCFullYear()*10000+(dt.getUTCMonth()+1)*100+dt.getUTCDate(),minute:dt.getUTCHours()*60+dt.getUTCMinutes(),
        cpu:Math.round(27+14*Math.sin(x/3)+7*Math.cos(x*1.3))+(x>=39&&x<=42?46:0),
        ram:Math.round(58+7*Math.cos(x/6)),disk:47,
        rx:Math.round(1320+910*Math.sin(x/3.3)+290*Math.cos(x)),tx:Math.round(220+120*Math.cos(x/4)),
        gateway_ms:2+Math.abs(x%4),gateway_loss:0,server_ms:12+Math.abs(x%7),server_loss:0,dns:1};
      if(x===14){r.gateway_ms=35;r.gateway_loss=33;r.server_ms=80;r.server_loss=67;}
      if(x===45){r.server_ms=-1;r.server_loss=100;}
      if(x===25||x===26)r.dns=0;
      rows.push(r);
    }
    return rows;
  }
  function rangeRows(rows,minutes){
    if(!rows.length||!minutes)return rows;
    return rows.filter(r=>r.t>rows[rows.length-1].t-minutes);
  }
  function sampleTime(r,full=true){
    const d=String(r.date);
    return (full?d.slice(4,6)+'/'+d.slice(-2)+' ':'')+String(Math.floor(r.minute/60)).padStart(2,'0')+':'+String(r.minute%60).padStart(2,'0');
  }
  function trendEvents(rows){
    const events=[];
    rows.forEach((r,i)=>{
      const tags=[];
      if(i&&r.t-rows[i-1].t>1)tags.push('此前缺少 '+(r.t-rows[i-1].t-1)+' 分钟样本');
      for(const key of ['gateway','server']){
        const loss=r[key+'_loss'];
        if(loss>0)tags.push((key==='gateway'?'网关':'服务器')+(loss===100?'无响应':'丢包 '+loss+'%'));
      }
      if(r.dns===0)tags.push('DNS 解析失败');
      if(tags.length)events.push({i,text:sampleTime(r)+'　'+tags.join(' · ')});
    });
    return events;
  }

  let historyBusy=false,diagBusy=false,diagState=null;
  const trend={source:'device',plot:'pc',range:60,rows:[],view:[],pos:0,last:0,failures:0,loading:false,
               duplicates:0,bad:0,scale:100,epoch:0};
  function trendSample(pos){
    const rows=trend.view,defs=PLOTS[trend.plot],slider=$('trend-cursor');
    const first=rows[0],last=rows[rows.length-1];
    trend.pos=Math.min(Math.max(0,pos),Math.max(0,rows.length-1));
    const r=rows[trend.pos];
    slider.value=String(trend.pos);
    const detail=r?sampleTime(r)+'　'+defs.map(([k,name,unit])=>{
      let value=r[k]>=0?r[k]+unit:'—';
      if(k.endsWith('_ms')&&r[k.replace('_ms','_loss')]===100)value='无响应';
      return name+' '+value;
    }).join(' · ')+' · DNS '+(r.dns===0?'失败':r.dns===1?'正常':'—'):'';
    $('trend-detail').textContent=detail;
    slider.setAttribute('aria-valuetext',detail);
    const canvas=$('history-chart');
    if(!canvas.getContext||!canvas.clientWidth)return;
    const g=canvas.getContext('2d');if(!g||!g.clearRect)return;
    const w=canvas.clientWidth,h=202,ratio=Math.min(2,globalThis.devicePixelRatio||1);
    canvas.width=Math.round(w*ratio);canvas.height=Math.round(h*ratio);g.scale(ratio,ratio);
    if(!r)return;
    const left=53,right=w-12,top=13,bottom=h-29;
    const span=last.t-first.t,max=trend.scale;
    const x=a=>span?left+(a.t-first.t)/span*(right-left):(left+right)/2;
    const y=v=>bottom-v/max*(bottom-top);
    g.font='11px system-ui';g.textAlign='right';g.fillStyle='#577083';g.lineWidth=1;
    for(let l=0;l<=4;l++){
      const v=l*max/4,b=y(v);
      g.strokeStyle='#e4ebef';g.beginPath();g.moveTo(left,b);g.lineTo(right,b);g.stroke();
      g.fillText(v>=10000?(v/1000).toFixed(1)+'k':String(+v.toFixed(1)),left-7,b+4);
    }
    g.textAlign='left';g.fillText(sampleTime(first,span>=1440),left,h-6);
    if(span){g.textAlign='right';g.fillText(sampleTime(last,span>=1440),right,h-6);}
    if(span&&w>430){g.textAlign='center';const mid=rows[Math.floor(rows.length/2)];
      if(x(mid)>left+95&&x(mid)<right-95)g.fillText(sampleTime(mid,span>=1440),x(mid),h-6);}
    // Break lines across an absent minute, a clock jump or an unknown metric.
    defs.forEach(([k],j)=>{
      g.strokeStyle=PENS[j];g.fillStyle=PENS[j];g.lineWidth=2;g.lineJoin='round';g.beginPath();
      let prev=null;
      for(const row of rows){
        if(row[k]<0){prev=null;continue;}
        if(prev&&row.t===prev.t+1)g.lineTo(x(row),y(row[k]));
        else{g.moveTo(x(row),y(row[k]));g.fillRect(x(row)-1.5,y(row[k])-1.5,3,3);}
        prev=row;
      }
      g.stroke();
    });
    g.strokeStyle='#8195a8';g.lineWidth=1;g.setLineDash([3,4]);
    g.beginPath();g.moveTo(x(r),top);g.lineTo(x(r),bottom);g.stroke();g.setLineDash([]);
    defs.forEach(([k],j)=>{if(r[k]>=0){
      g.fillStyle=PENS[j];g.strokeStyle='white';g.lineWidth=2;g.beginPath();g.arc(x(r),y(r[k]),4.7,0,Math.PI*2);g.fill();g.stroke();
    }});
  }
  function trendRender(keep=false){
    const selected=keep?trend.view[trend.pos]?.t:null;
    const rows=trend.view=rangeRows(trend.rows,trend.range);
    for(const key of Object.keys(PLOTS))$('trend-'+key).setAttribute('aria-pressed',String(key===trend.plot));
    const stats=$('trend-stats');stats.textContent='';
    let max=0,found=false;
    PLOTS[trend.plot].forEach(([k,name,unit],j)=>{
      let sum=0,n=0,peak=0;
      for(const r of rows)if(r[k]>=0){sum+=r[k];n++;peak=Math.max(peak,r[k]);}
      max=Math.max(max,peak);found=found||n>0;
      const box=document.createElement('div'),title=document.createElement('strong'),extra=document.createElement('small');
      box.style.borderLeftColor=PENS[j];
      title.textContent=name+' '+(n?+(sum/n).toFixed(1)+unit:'—');
      extra.textContent=n?'均值 · 峰值 '+peak+unit+' · '+n+' 条':'无有效样本';
      box.appendChild(title);box.appendChild(extra);stats.appendChild(box);
    });
    const dns=rows.filter(r=>r.dns>=0),failed=dns.filter(r=>!r.dns).length;
    const events=trendEvents(rows);
    $('trend-events').textContent='异常或缺样 '+events.length+' 处'+(dns.length?'　DNS 失败 '+failed+' / '+dns.length:'　DNS 无样本');
    const list=$('history-rows');list.textContent='';
    for(const e of events.slice(-80).reverse()){
      const line=document.createElement('button');line.className='history-row';line.textContent=e.text;
      line.addEventListener('click',()=>trendSample(e.i));list.appendChild(line);
    }
    if(events.length>80)$('trend-events').textContent+=' · 显示最近 80 处';
    const empty=$('trend-empty');empty.className=found?'hidden':'';
    empty.textContent=rows.length?'所选指标没有有效数据，请检查采集设置。':'暂无历史样本，可开启 SD 记录或打开本机 CSV。';
    $('trend-cursor').disabled=!rows.length;
    $('trend-cursor').max=String(Math.max(0,rows.length-1));
    $('trend-export').disabled=!rows.length;
    trend.scale=['pc','loss'].includes(trend.plot)?100:Math.max(4,Math.ceil(max/4)*4);
    const label={device:'设备最近样本',sd:'SD 历史快照',local:'本机 CSV'}[trend.source];
    $('trend-source').textContent=(MOCK&&trend.source!=='local'?'模拟 · ':'')+label;
    $('history-summary').textContent=(rows.length?sampleTime(rows[0])+' 至 '+sampleTime(rows[rows.length-1])+' · ':'')+
       rows.length+' 条记录'+(trend.source==='device'?' · 写入失败 '+trend.failures+' 次':'')+
       (trend.duplicates?' · 同一分钟合并 '+trend.duplicates+' 条':'')+(trend.bad?' · 已跳过无效行 '+trend.bad+' 条':'');
    const index=rows.findIndex(r=>r.t===selected);
    trendSample(index<0?rows.length-1:index);
  }
  function setTrend(source,raw){
    const data=historyRows(raw);
    if(raw.length&&!data.rows.length)throw Error('未找到有效的监控样本，已保留原图。');
    const keep=source===trend.source&&trend.pos!==trend.view.length-1;
    Object.assign(trend,data,{source});trendRender(keep);
  }
  async function historyLoad(save=false,automatic=false){
    if(historyBusy||trend.loading)return;
    historyBusy=true;trend.last=Date.now();
    const ticket=++trend.epoch;
    const toggle=$('history-enabled'),initial=toggle.checked;
    for(const id of ['history-save','history-refresh','history-sd','trend-import'])$(id).disabled=true;
    try{
      const v=await call(save?'PUT':'GET','/api/history',save?{enabled:initial}:undefined);
      if(ticket!==trend.epoch)return;
      if(!v||!Array.isArray(v.rows))throw Error('历史响应不完整。');
      if(!toggle.dataset.dirty||save&&toggle.checked===initial){toggle.checked=!!v.enabled;toggle.dataset.dirty='';}
      $('history-state').textContent=v.enabled?'已启用':'已关闭';
      trend.failures=v.failures||0;
      if(!trend.loading&&(trend.source==='device'||(!save&&!automatic))){
        setTrend('device',v.rows);
        $('trend-msg').textContent='';
      }
      $('history-msg').textContent=save?'设置已保存':'';
    }catch(e){
      $('history-msg').textContent=e.message+' 当前图表未更新。';
      if(e.status===401)fail(e);
    }finally{
      historyBusy=false;
      if(!trend.loading)for(const id of ['history-save','history-refresh','history-sd','trend-import'])$(id).disabled=false;
    }
  }
  async function historyCSV(file){
    if(file.size>1048576)throw Error('单个监控 CSV 限 1 MiB。');
    return readHistoryCSV(await file.text());
  }
  async function trendImport(file){
    if(trend.loading)return;
    trend.loading=true;
    for(const id of ['history-save','history-refresh','history-sd','trend-import'])$(id).disabled=true;
    $('trend-msg').textContent='正在读取监控样本…';
    try{
      let rows=[],notice='';
      if(file)rows=await historyCSV(file);
      else if(MOCK)rows=demoSamples(1440);
      else{
        for(const path of ['/moedesk-monitor-prev.csv','/moedesk-monitor.csv']){
          try{rows.push(...await historyCSV(await sdTransfer(path)));}
          catch(e){
            if(e.status===401)throw e;
            notice+='未读取 '+path+'（'+e.message+'）。';
          }
        }
      }
      if(!rows.length)throw Error(notice||'没有可用样本，已保留原图。');
      setTrend(file?'local':'sd',rows);
      $('trend-msg').textContent=notice;
    }catch(e){$('trend-msg').textContent=e.message;if(e.status===401)fail(e);}
    finally{
      trend.loading=false;
      if(!historyBusy)for(const id of ['history-save','history-refresh','history-sd','trend-import'])$(id).disabled=false;
    }
  }
  async function historyDownload(){
    try{
      const file=MOCK?new Blob([makeHistoryCSV(demoSamples(60))],{type:'text/csv'}):await sdTransfer('/moedesk-monitor.csv');
      download(file,MOCK?'moedesk-demo.csv':'moedesk-monitor.csv','text/csv');
    }catch(e){$('history-msg').textContent=e.message;}
  }
  function bindTrends(){
    for(const key of Object.keys(PLOTS))$('trend-'+key).addEventListener('click',()=>{trend.plot=key;trendRender(true);});
    $('trend-range').addEventListener('change',()=>{trend.range=Number($('trend-range').value);trendRender();});
    $('trend-cursor').addEventListener('input',()=>trendSample(Number($('trend-cursor').value)));
    $('history-enabled').addEventListener('change',()=>{$('history-enabled').dataset.dirty='1';});
    $('history-sd').addEventListener('click',()=>trendImport(null));
    $('trend-import').addEventListener('click',()=>$('trend-file').click());
    $('trend-file').addEventListener('change',async()=>{
      const f=$('trend-file').files[0];if(f)await trendImport(f);$('trend-file').value='';
    });
    $('trend-export').addEventListener('click',()=>{
      if(trend.view.length)download(makeHistoryCSV(trend.view),MOCK&&trend.source!=='local'?'moedesk-demo-range.csv':'moedesk-range.csv','text/csv');
    });
    const c=$('history-chart');
    function pick(e){
      const rows=trend.view;if(!rows.length)return;
      const x=Math.max(0,Math.min(1,(e.clientX-c.getBoundingClientRect().left-53)/(c.clientWidth-65)));
      const t=rows[0].t+(rows[rows.length-1].t-rows[0].t)*x;
      let l=0,h=rows.length-1;
      while(l<h){const k=(l+h)>>1;if(rows[k].t<t)l=k+1;else h=k;}
      trendSample(l&&t-rows[l-1].t<rows[l].t-t?l-1:l);
    }
    c.addEventListener('pointerdown',pick);
    c.addEventListener('pointermove',e=>{if(e.buttons===1)pick(e);});
    if(typeof ResizeObserver!=='undefined')new ResizeObserver(()=>{if(c.clientWidth)trendSample(trend.pos);}).observe(c);
    trendRender();
  }
  let diagSerial=0,diagReport=null;
  function safeDiagnostics(d,demo){
    const uint=v=>Number.isInteger(v)&&v>=0&&v<=4294967295;
    const r={schema:'moedesk-diagnostics-v1',demo:Boolean(demo),captured:new Date().toISOString()};
    if(typeof d.version==='string'&&/^\d+\.\d+\.\d+-p[0-9.]+$/.test(d.version))r.version=d.version;
    for(const k of ['heap_free','heap_min','uptime_s','reset_reason'])if(uint(d[k]))r[k]=d[k];
    for(const k of ['frame_ready','sd_mounted','ota_ready','ota_pending'])if(typeof d[k]==='boolean')r[k]=d[k];
    const keys=['up','free','low','largest','sd','io','miss','wr'],h=d.health;
    if(h&&keys.every(k=>uint(h[k]))&&h.sd<=2){
      r.health={};
      for(const k of keys)r.health[k]=h[k];
    }
    return r;
  }
  async function diagLoad(){
    if(diagBusy)return;
    const serial=++diagSerial;
    diagState=diagReport=null;
    $('diag-export').disabled=$('ota-upload').disabled=true;
    $('diag-stamp').textContent='正在读取…';
    try{
      const d=await call('GET','/api/diagnostics');
      if(serial!==diagSerial)return;
      const report=safeDiagnostics(d,MOCK),h=report.health,sec=h?.up??report.uptime_s;
      $('diag-uptime').textContent=sec===undefined?'—':Math.floor(sec/3600)+' 时 '+Math.floor(sec/60)%60+' 分 '+sec%60+' 秒';
      $('diag-frame').textContent=report.frame_ready===undefined?'未提供':report.frame_ready?'已生成':'等待生成';
      $('diag-internal').textContent=h?'可用 '+sdBytes(h.free)+' · 最低 '+sdBytes(h.low)+' · 最大连续块 '+sdBytes(h.largest):'固件未提供';
      $('diag-sd').textContent=h?['未挂载','根目录可读','根目录读取异常'][h.sd]:report.sd_mounted===undefined?'未提供':report.sd_mounted?'已挂载，未探测':'未挂载';
      $('diag-errors').textContent=h?'目录 '+h.io+' · 资源 '+h.miss+' · 历史写入 '+h.wr:'未提供';
      $('diag-heap').textContent=report.heap_min===undefined?'—':sdBytes(report.heap_min);
      $('diag-reset').textContent=String(report.reset_reason??'—');
      $('diag-slot').textContent=d.running+' / '+d.boot;$('diag-ota').textContent=MOCK?'离线演示，禁止刷写':d.ota_pending?'等待当前固件首次启动验证':d.ota_ready?'可上传 · 上限 '+sdBytes(d.ota_max):'分区不可用或待重启';
      $('diag-stamp').textContent=(MOCK?'演示 · ':'')+new Date(report.captured).toLocaleTimeString()+' 更新 · SD 探测约每分钟一次';
      diagState=d;diagReport=report;
      $('diag-export').disabled=false;
      $('ota-upload').disabled=MOCK||d.ota_pending||!d.ota_ready||diagBusy;
    }catch(e){
      if(serial!==diagSerial)return;
      for(const key of ['uptime','frame','internal','sd','errors','heap','reset','slot','ota'])$('diag-'+key).textContent='—';
      $('diag-stamp').textContent='读取失败，请刷新诊断。'+e.message;
    }
  }
  function presetDisplay(d){
    if(!d||!validTiles(d.tiles)||![0,1,2,3,4,5,6].includes(d.layout??0)||
       ![0,1,2,3,4,5,6,7,8].includes(d.overlay??0)||![0,1,2,3,4,5,6,7].includes(d.clock_hide??0))throw Error('主题布局无效');
    return {layout:d.layout??0,show_weather:!!d.show_weather,overlay:d.overlay??0,
      clock_hide:d.clock_hide??0,tiles:d.tiles||[0,0,0],cycle:!!d.cycle};
  }
  function presetAssets(m){
    if(!Array.isArray(m?.portrait)||m.portrait.length!==3||[...m.portrait,m.wallpaper].some(p=>
      typeof p!=='string'||p&&(!p.startsWith('/')||p.split('/').includes('..')||p.includes('\0')||new TextEncoder().encode(p).length>240)))throw Error('资源路径无效');
    return {op:'theme',portrait:m.portrait.slice(),wallpaper:m.wallpaper};
  }
  async function checkAssets(m){
    const a=presetAssets(m);
    for(const [i,path] of [...a.portrait,a.wallpaper].entries()){
      if(!path)continue;
      try{
        const file=await sdTransfer(path);
        if(file.size!==[5460,5460,4512,15000][i])throw Error('尺寸错误');
      }catch(e){throw Error(path+' · '+e.message);}
    }
    return a;
  }
  function bindPresets(){
    const key=MOCK?'moedesk-demo-presets-11':'moedesk-presets-11';
    const list=$('preset-list'),note=$('preset-note'),input=$('preset-name');
    let items=[],busy=false;
    function render(index){
      list.textContent='';
      items.forEach((p,i)=>{
        const opt=document.createElement('option');
        opt.value=String(i);opt.textContent=p.name+' · '+'ABCDEFG'[p.display.layout];list.appendChild(opt);
      });
      list.value=String(Math.max(0,Math.min(index,items.length-1)));
      $('preset-apply').disabled=$('preset-delete').disabled=!items.length;
    }
    try{
      const saved=JSON.parse(localStorage.getItem(key)||'[]');
      if(!Array.isArray(saved)||saved.length>12)throw Error();
      items=saved.map(p=>({name:String(p.name).slice(0,24),display:presetDisplay(p.display),assets:presetAssets(p.assets)}));
    }catch(_){note.textContent='浏览器存储不可用或数据无效，当前会话仍可使用。';}
    render(0);
    for(const action of ['save','apply','delete'])$('preset-'+action).onclick=async()=>{
      if(busy)return;
      busy=true;
      try{
        const i=Number(list.value),p=items[i];
        if(action==='apply'){
          if(!p||!confirm('应用「'+p.name+'」的显示设置与 SD 资源绑定？'))return;
          note.textContent='检查 SD 资源…';
          const a=await checkAssets(p.assets),old=presetAssets(await mediaCall());
          const prev=presetDisplay((await call('GET','/api/settings')).display);
          const changed=JSON.stringify(a)!==JSON.stringify(old);
          if(changed)await mediaCall(a);
          try{await call('PUT','/api/settings',{display:p.display});}
          catch(e){
            try{if(changed)await mediaCall(old);await call('PUT','/api/settings',{display:prev});}
            catch(_){throw Error('恢复未完成，请检查显示设置和 SD 绑定');}
            throw e;
          }
          pendingLayout=themePreview=null;
          $('tile-bg').hidden=true;
          $('tile-msg').textContent='如需预览，请重新载入壁纸';
          await loadSettings();await refresh();note.textContent='已应用 · '+p.name+'，切到首页查看';
          return;
        }
        let index=i;
        if(action==='delete'){
          if(!p||!confirm('删除收藏「'+p.name+'」？SD 文件会保留。'))return;
          items.splice(i,1);
        }else{
          const name=input.value.trim();
          if(!name||name.length>24)throw Error('请输入 1–24 个字符的名称');
          index=items.findIndex(v=>v.name===name);
          if(index<0&&items.length===12)throw Error('最多收藏 12 套');
          if(index>=0&&!confirm('替换同名主题？'))return;
          const d=presetDisplay((await call('GET','/api/settings')).display);
          const assets=presetAssets(await mediaCall());
          if(index<0)index=items.length;
          items[index]={name,display:d,assets};
        }
        render(index);
        try{localStorage.setItem(key,JSON.stringify(items));note.textContent=action==='save'?'主题已收藏':'已删除收藏';}
        catch(_){note.textContent='仅在当前会话更新，浏览器未持久保存。';}
      }catch(e){note.textContent=e.message;}finally{busy=false;}
    };
  }
  async function inspectImage(file,limit){
    if(!file||file.size<1024||!Number.isInteger(limit)||file.size>limit)throw Error('应用镜像大小不符合备用分区');
    const a=new Uint8Array(await file.slice(0,112).arrayBuffer());
    if(a.length!==112||a[0]!==233||a[1]<1||a[1]>16||a[12]!==9||a[13]!==0||
       new DataView(a.buffer).getUint32(32,true)!==0xabcd5432)throw Error('需要 ESP32-S3 应用镜像，请勿选择合并包或引导程序');
    const field=i=>String.fromCharCode(...a.slice(i,i+32)).split('\0')[0];
    if(field(80)!=='moedesk')throw Error('项目名称不匹配');
    return 'ESP32-S3 · moedesk · '+field(48).replace(/[^ -~]/g,'?')+' · '+file.size+' B';
  }
  async function otaUpload(){
    if(MOCK||diagBusy||!diagState?.ota_ready||diagState.ota_pending)return;
    const f=$('ota-file').files[0];if(!f||f.size<1024||f.size>diagState.ota_max){$('diag-msg').textContent='请选择有效的应用 BIN 文件';return;}
    diagBusy=true;
    try{
      const id=await inspectImage(f,diagState.ota_max);
      if(!confirm(id+'。确认来源可信且供电稳定？将先导出配置。上传后仍需手动重启。'))return;
      await backupSnapshot();
      if(!confirm('请确认配置 JSON 已下载并妥善保存。现在开始写入备用分区？'))return;
    }catch(e){$('diag-msg').textContent='未上传 · '+e.message;return;}
    finally{diagBusy=false;}
    diagBusy=true;$('ota-upload').disabled=true;$('diag-msg').textContent='正在写入备用分区，请保持供电…';
    const abort=new AbortController(),timer=setTimeout(()=>abort.abort(),120000);
    try{const r=await fetch('/api/ota',{signal:abort.signal,method:'POST',headers:{'X-MoeDesk-Password':state.password,'Content-Type':'application/octet-stream'},body:f,cache:'no-store'});
      const d=await r.json();if(!r.ok||!d.ok)throw Error(d.error||'上传失败');
      $('diag-msg').textContent='固件已校验并设为下次启动；确认后手动重启。';
    }catch(e){$('diag-msg').textContent=e.message+'；请刷新诊断确认状态。';}
    finally{clearTimeout(timer);diagBusy=false;await diagLoad();}
  }
  async function backupSnapshot(){
      const fresh=await call("GET","/api/settings");
      const [d,m,o,h]=await Promise.all([call('GET','/api/daily'),mediaCall(),officeCall(),call('GET','/api/history')]);
      const s=fresh.display;const b={schema:'moedesk-p8',character:{name:fresh.character.name},display:{layout:s.layout||0,show_weather:!!s.show_weather,tiles:s.tiles,overlay:s.overlay||0,clock_hide:s.clock_hide||0,cycle:!!s.cycle},
        daily:{mode:d.config.mode||0,enabled:!!d.config.enabled,minute:d.config.minute,count:d.config.count,categories:d.config.categories,preference:d.config.preference,custom_topic:d.config.custom_topic},media:{order:m.order,boot:m.boot,seconds:m.seconds,portrait:m.portrait,wallpaper:m.wallpaper},office:{tasks:o.tasks,meeting:o.meeting},history:{enabled:!!h.enabled}};
      download(JSON.stringify(b,null,2),'MoeDesk-full-config.json','application/json');$('full-backup-msg').textContent='已导出配置，含工作待办，请妥善保管';
  }
  async function fullBackupExport(){
    try{await backupSnapshot();
    }catch(e){$('full-backup-msg').textContent=e.message;}
  }
  async function fullBackupImport(){
    const f=$('full-backup-import').files[0];if(!f)return;const done=[];
    try{
      if(f.size>32768)throw Error('配置文件过大');const b=JSON.parse(await f.text()),d=b.display,c=b.character,m=b.media,o=b.office,q=b.daily,h=b.history;
      if(b.schema!=='moedesk-p8'||!c||typeof c.name!=='string'||chars(c.name).length<1||chars(c.name).length>8||!d||!validTiles(d.tiles)||(d.overlay!==undefined&&(!Number.isInteger(d.overlay)||d.overlay<0||d.overlay>8))||(d.clock_hide!==undefined&&(!Number.isInteger(d.clock_hide)||d.clock_hide<0||d.clock_hide>7))||![0,1,2,3,4,5,6].includes(d.layout)||!['show_weather','cycle'].every(k=>typeof d[k]==='boolean')||
        !q||!Array.isArray(q.categories)||!q.categories.length||q.categories.some(k=>!DAILY_TYPES[k])||![0,1,2].includes(q.mode)||!DAILY_COUNTS.includes(q.count)||!Number.isInteger(q.minute)||q.minute<0||q.minute>1439||typeof q.enabled!=='boolean'||typeof q.preference!=='string'||typeof q.custom_topic!=='string'||
        !m||!Array.isArray(m.order)||!m.order.length||m.order.some(k=>!PAGE_NAMES[k])||new Set(m.order).size!==m.order.length||!m.order.includes(m.boot)||!mediaValidInterval(m.seconds)||!Array.isArray(m.portrait)||m.portrait.length!==3||m.portrait.some(x=>typeof x!=='string')||typeof m.wallpaper!=='string'||
        !o||!Array.isArray(o.tasks)||o.tasks.length!==5||o.tasks.some(x=>typeof x?.text!=='string'||typeof x.done!=='boolean')||typeof o.meeting!=='string'||!h||typeof h.enabled!=='boolean')throw Error('完整配置格式无效');
      const assets=await checkAssets(m);
      if(!confirm('恢复角色、显示、精选、页面、资源绑定、工作待办和历史开关？已应用模块不会自动回滚，SD 资源必须存在。'))return;
      await call('PUT','/api/settings',{character:{name:c.name},display:{layout:d.layout,show_weather:d.show_weather,tiles:d.tiles??state.settings.display.tiles,overlay:d.overlay??state.settings.display.overlay??0,clock_hide:d.clock_hide??state.settings.display.clock_hide??0,cycle:d.cycle}});done.push('显示');
      await call('PUT','/api/daily',{mode:q.mode,enabled:q.enabled,minute:q.minute,count:q.count,categories:q.categories,preference:q.preference,custom_topic:q.custom_topic});done.push('每日精选');
      await mediaCall(assets);done.push('资源绑定');
      await mediaCall({op:'pages',order:m.order,boot:m.boot,seconds:m.seconds});done.push('页面');
      await officeCall({op:'board',tasks:o.tasks.map(x=>({text:x.text,done:x.done})),meeting:o.meeting});done.push('工作看板');
      await call('PUT','/api/history',{enabled:h.enabled});done.push('历史开关');
      await loadSettings();await refresh();$('full-backup-msg').textContent='已恢复：'+done.join('、');
    }catch(e){$('full-backup-msg').textContent='已完成：'+(done.join('、')||'无')+'；停止于 '+e.message;}
    finally{$('full-backup-import').value='';}
  }
  function backupExport(){
    if(!state.settings)return;
    const d=state.settings.display;
    download(JSON.stringify({schema:'moedesk-p6',character:{name:state.settings.character.name},display:{layout:d.layout||0,show_weather:!!d.show_weather,tiles:d.tiles,overlay:d.overlay||0,clock_hide:d.clock_hide||0,cycle:!!d.cycle}},null,2),'MoeDesk-config.json','application/json');
    $('backup-status').textContent='已生成配置文件';
  }
  async function backupImport(){
    const f=$('backup-import').files[0];if(!f)return;
    try{
      if(f.size>16384)throw Error('配置文件过大');
      const b=JSON.parse(await f.text()),d=b.display,c=b.character;
      if(b.schema!=='moedesk-p6'||!c||typeof c.name!=='string'||chars(c.name).length<1||chars(c.name).length>8||!d||!validTiles(d.tiles)||(d.overlay!==undefined&&(!Number.isInteger(d.overlay)||d.overlay<0||d.overlay>8))||(d.clock_hide!==undefined&&(!Number.isInteger(d.clock_hide)||d.clock_hide<0||d.clock_hide>7))||![0,1,2,3,4,5,6].includes(d.layout)||!['show_weather','cycle'].every(k=>typeof d[k]==='boolean'))throw Error('配置格式或字段无效');
      if(!confirm('覆盖当前角色名称及显示设置？'))return;
      await call('PUT','/api/settings',{character:{name:c.name},display:{layout:d.layout,show_weather:d.show_weather,tiles:d.tiles??state.settings.display.tiles,overlay:d.overlay??state.settings.display.overlay??0,clock_hide:d.clock_hide??state.settings.display.clock_hide??0,cycle:d.cycle}});
      await loadSettings();await refresh();$('backup-status').textContent='已导入设置';
    }catch(e){$('backup-status').textContent=e.message;}
    finally{$('backup-import').value='';}
  }
  function bind() {
    const theme=$('ui-theme'),compact=$('ui-compact');
    function applyLook(){
      if(!document.documentElement)return;
      document.documentElement.dataset.palette=theme.value;
      document.documentElement.dataset.spacing=compact.checked?'compact':'regular';
      try{localStorage.setItem('moedesk-look',JSON.stringify([theme.value,compact.checked]));}catch(_){}
    }
    try{
      const [color,tight]=JSON.parse(localStorage.getItem('moedesk-look')||'[]');
      theme.value=['tea','iris'].includes(color)?color:'snow';compact.checked=tight===true;
    }catch(_){}
    applyLook();theme.addEventListener('change',applyLook);compact.addEventListener('change',applyLook);

    $('refresh-now').addEventListener('click',refresh);
    $('page-apply').addEventListener('click',applyPage);
    $('page-cancel').addEventListener('click',()=>setPageCandidate(null));
    $('layout-apply').addEventListener('click',applyLayout);
    $('layout-cancel').addEventListener('click',()=>{pendingLayout=null;themePreview=null;syncLayout();});
    for(const mode of ['check','merge','recover'])$('pack-'+mode).addEventListener('click',()=>libraryAction(mode));
    $('pack-built').addEventListener('click',()=>showCatalogue(offlineRows(offlinePack),'内置'));
    for(const id of ['pack-search','pack-type'])$(id).addEventListener('input',()=>showCatalogue(catalogue,catalogueSource));
    showCatalogue(offlineRows(offlinePack),'内置');
    $('offline-download').setAttribute('href','data:text/tab-separated-values;charset=utf-8,'+encodeURIComponent(offlinePack));
    $('offline-install').addEventListener('click',()=>offlineInstall(new Blob([offlinePack],{type:'text/tab-separated-values'})));
    $('offline-custom').addEventListener('click',()=>$('offline-file').click());
    $('offline-file').addEventListener('change',()=>{const f=$('offline-file').files[0];if(f)offlineInstall(f);$('offline-file').value='';});
    $('daily-save').addEventListener('click',saveDaily);
    $('daily-refresh').addEventListener('click',refreshDaily);
    $('daily-page').addEventListener('click',()=>MusicPage('daily'));
    for(const id of ['daily-enabled','daily-mode','daily-time','daily-preference','daily-custom-topic',...Object.keys(DAILY_TYPES).map(x=>'daily-cat-'+x),...DAILY_COUNTS.map(x=>'daily-count-'+x)])$(id).addEventListener('input',()=>{dailyEditing=true;syncDailyForm();});
    for(const id of ['music-windows-download','music-android-download','music-guide-download','music-demo-download']){
      $(id).addEventListener('click',e=>{
        const a=$(id),uri=a.getAttribute('href');
        if(!uri||!uri.startsWith('data:'))return;
        try{
          const pos=uri.indexOf(','),head=uri.slice(5,pos),body=uri.slice(pos+1);
          const data=head.includes(';base64')?Uint8Array.from(atob(body),c=>c.charCodeAt(0)):decodeURIComponent(body);
          e.preventDefault();download(data,a.getAttribute('download'),head.split(';')[0]);
        }catch(err){toast('下载失败，请从工程 music_resources 文件夹获取',true);}
      });
    }

    document.querySelectorAll('[data-page]').forEach(b=>b.addEventListener('click',()=>{if(!pageBusy)return setPageCandidate(b.dataset.page);}));
    document.querySelectorAll('[data-layout]').forEach(b=>b.addEventListener('click',()=>quickLayout(Number(b.dataset.layout))));
    document.querySelectorAll('[data-go]').forEach(b=>b.addEventListener('click',()=>showTab(b.dataset.go)));
    $('screen-save').addEventListener('click',()=>{const a=document.createElement('a');a.href=$('screen').toDataURL('image/png');a.download=pendingPage?'MoeDesk-candidate-'+pendingPage+'.png':'MoeDesk-screen.png';a.click();});
    $('history-save').addEventListener('click',()=>historyLoad(true));$('history-refresh').addEventListener('click',()=>historyLoad());$('history-download').addEventListener('click',historyDownload);
    $('diag-export').addEventListener('click',()=>{
      if(diagReport)download(JSON.stringify(diagReport,null,2),'MoeDesk-diagnostics.json','application/json');
    });
    $('diag-refresh').addEventListener('click',diagLoad);$('ota-upload').addEventListener('click',otaUpload);
    $('full-backup-export').addEventListener('click',fullBackupExport);$('full-backup-import').addEventListener('change',fullBackupImport);
    $('backup-export').addEventListener('click',backupExport);
    $('backup-import').addEventListener('change',backupImport);
    $('art-download').addEventListener('click',()=>{if(packed)download(packed,'ART'+$('art-slot').value+'.BIN','application/octet-stream')});
    $('ai-preset').addEventListener('change',()=>{
      const items={deepseek:['https://api.deepseek.com','deepseek-chat'],openai:['https://api.openai.com/v1','gpt-4o-mini'],qwen:['https://dashscope.aliyuncs.com/compatible-mode/v1','qwen-plus']};
      const a=items[$('ai-preset').value];if(a){$('a-url').value=a[0];$('a-model').value=a[1];$('a-key').value='';$('a-status').textContent='请填写该服务自己的 API Key 后保存。';}
    });

    $('music-file').addEventListener('change',chooseMusic);
    $('music-demo-load').addEventListener('click',loadMusicDemo);
    $('music-policy').addEventListener('change',()=>{policyPending=true;});
    $('music-seek').addEventListener('input',()=>{seekDirty=true;});
    $('music-policy-save').addEventListener('click',applyMusicPolicy);
    $('music-page').addEventListener('click',()=>MusicPage('lyrics'));
    $('music-home').addEventListener('click',()=>MusicPage('home'));
    $('music-start').addEventListener('click',musicStart);
    $('music-pause').addEventListener('click',musicPause);
    $('music-jump').addEventListener('click',musicSeek);
    $('music-stop').addEventListener('click',MusicStop);
    setInterval(musicTick,250);
    $('gate-form').addEventListener('submit', gateSubmit);
    $('tabs').addEventListener('click', function (ev) {
      var b = ev.target.closest('button');
      if (b) { showTab(b.getAttribute('data-tab')); }
    });
    $('c-name').addEventListener('input', checkName);
    $('c-save').addEventListener('click', saveCharacter);
    $('art-source').addEventListener('change',chooseArt);
    for(const id of ['art-slot','art-x','art-y','art-z','art-t'])$(id).addEventListener('input',previewArt);
    $('art-send').addEventListener('click',()=>upload(false));
    $('art-clear').addEventListener('click',()=>upload(true));
    $('ask').addEventListener('click',()=>ask(false));
    $('balance').addEventListener('click',()=>ask(true));
    $('a-save').addEventListener('click', saveAi);
    bindPresets();
    $('ota-file').onchange=async()=>{
      try{$('ota-check').textContent=await inspectImage($('ota-file').files[0],diagState?.ota_max);}
      catch(e){$('ota-check').textContent=e.message;}
    };
    bindTiles();$('p-save').addEventListener('click', saveDisplay);
    $('v-wifi-form').addEventListener('submit', saveWifi);
    $('v-pass-form').addEventListener('submit', changePassword);
    $('v-reboot').addEventListener('click', reboot);

  }

  /* Card actions use authenticated JSON for metadata and raw binary for
     transfers; no file contents held by the ESP HTTP handler as a whole. */
  const sd={path:'/',offset:0,more:false,busy:false,mounted:false,max:16*1024*1024};
  const sdDemo=new Map([
    ['/',null],['/characters',null],['/wallpapers',null],['/photos',null],
    ['/office',null],['/backup',null],
    ['/README.txt',new Blob(['MoeDesk SD card demo\n'],{type:'text/plain'})]
  ]);
  const sdJoin=(dir,name)=>(dir==='/'?'':dir)+'/'+name;
  const sdParent=p=>p.slice(0,p.lastIndexOf('/'))||'/';
  function sdBytes(n){
    if(n<1024)return n+' B';
    for(const [u,f] of [['GiB',1073741824],['MiB',1048576],['KiB',1024]])if(n>=f)return (n/f).toFixed(n>=f*10?1:2)+' '+u;
  }
  function sdDemoMeta(body){
    const p=body.path;
    if(body.op==='info'){
      let used=0;for(const f of sdDemo.values())if(f)used+=f.size;
      return {mounted:true,space_ok:true,total:32000000000,free:32000000000-used,transfer_max:sd.max};
    }
    if(body.op==='list'){
      if(!sdDemo.has(p)||sdDemo.get(p)!==null)throw Error('目录不存在');
      const all=[...sdDemo].filter(([k])=>k!=='/'&&sdParent(k)===p).map(([k,f])=>({name:k.split('/').pop(),dir:f===null,size:f?f.size:0,known:true}));
      return {entries:all.slice(body.offset,body.offset+32),more:all.length>body.offset+32,next:body.offset+32};
    }
    if(body.op==='mkdir'){
      if(sdDemo.has(p))throw Error('同名文件已存在');sdDemo.set(p,null);
    }else if(body.op==='delete'){
      if([...sdDemo.keys()].some(k=>k.startsWith(p+'/')))throw Error('目录必须为空');sdDemo.delete(p);
    }else if(body.op==='rename'){
      if(sdDemo.has(body.dest))throw Error('目标已存在');
      const moving=[...sdDemo].filter(([k])=>k===p||k.startsWith(p+'/'));
      for(const [k,f] of moving){sdDemo.delete(k);sdDemo.set(body.dest+k.slice(p.length),f);}
    }
    return {ok:true};
  }
  async function sdMeta(op,path=sd.path,other={}){
    const body={op,path,...other};
    return MOCK?sdDemoMeta(body):call('POST','/api/storage',body);
  }
  async function sdTransfer(path,file){
    if(MOCK){
      if(file){if(sdDemo.has(path))throw Error('同名文件已存在');sdDemo.set(path,file);return;}
      const f=sdDemo.get(path);if(!f)throw Error('文件不存在');return f;
    }
    const headers={'X-MoeDesk-Password':state.password,'X-MoeDesk-Path':encodeURIComponent(path)};
    const res=await fetch('/api/storage/file',{method:file?'PUT':'GET',headers,body:file||undefined,cache:'no-store'});
    if(!res.ok){let d;try{d=await res.json()}catch(e){}const err=Error(d?.error||'文件传输失败 '+res.status);err.status=res.status;throw err;}
    if(file){const d=await res.json();if(!d.ok)throw Error('上传未确认');return;}
    const blob=await res.blob();
    const expected=res.headers.get('X-MoeDesk-Size');
    if(expected===null||Number(expected)!==blob.size)throw Error('下载不完整');
    return blob;
  }
  function sdValidName(n){
    if(!n||/[\/\\:*?"<>|\x00-\x1f\x7f]/.test(n)||/^ |[. ]$/.test(n))throw Error('文件名无效');
    if(new TextEncoder().encode(sdJoin(sd.path,n)).length>240)throw Error('路径太长');
    return n;
  }
  function sdControls(){
    for(const id of ['sd-refresh','sd-up','sd-mkdir','sd-upload','sd-prev','sd-next'])$(id).disabled=sd.busy||(!sd.mounted&&id!=='sd-refresh')||(id==='sd-up'&&sd.path==='/')||(id==='sd-prev'&&!sd.offset)||(id==='sd-next'&&!sd.more);
    $('sd-list').querySelectorAll('button').forEach(b=>b.disabled=sd.busy||b.dataset.unavailable==='1');
  }
  function sdButton(label,fn,enabled=true){
    const b=document.createElement('button');b.type='button';b.textContent=label;
    if(!enabled)b.dataset.unavailable='1';
    b.addEventListener('click',fn);return b;
  }
  function sdRender(data){
    const list=$('sd-list');list.textContent='';
    if(!data.entries.length){list.textContent='此目录为空';}
    for(const entry of data.entries){
      const path=sdJoin(sd.path,entry.name);
      const row=document.createElement('div');row.className='sd-entry';
      const name=document.createElement(entry.dir?'button':'span');name.className='sd-name';name.textContent=(entry.dir?'▸ ':'')+entry.name;
      if(entry.dir)name.addEventListener('click',()=>sdRun(async()=>{sd.path=path;sd.offset=0;await sdLoadList();}));
      const size=document.createElement('span');size.className='sd-size';size.textContent=!entry.known?'未知':entry.dir?'文件夹':sdBytes(entry.size);
      const actions=document.createElement('div');actions.className='sd-actions';
      if(!entry.dir)actions.append(sdButton('下载',()=>sdRun(async()=>{
        const blob=await sdTransfer(path);const url=URL.createObjectURL(blob);const a=document.createElement('a');a.href=url;a.download=entry.name;a.click();setTimeout(()=>URL.revokeObjectURL(url),30000);$('sd-message').textContent='下载已交给浏览器';
      }),entry.known&&entry.size<=sd.max));
      actions.append(sdButton('重命名',()=>sdRun(async()=>{
        const n=prompt('新名称',entry.name);if(n===null||n===entry.name)return;
        await sdMeta('rename',path,{dest:sdJoin(sd.path,sdValidName(n))});await sdRefresh();$('sd-message').textContent='已重命名';
      }),entry.known));
      actions.append(sdButton('删除',()=>sdRun(async()=>{
        if(!confirm('确定删除 '+entry.name+'？目录必须为空，删除不可撤销。'))return;
        await sdMeta('delete',path);await sdRefresh();$('sd-message').textContent='已删除';
      }),entry.known));
      row.append(name,size,actions);list.append(row);
    }
    sd.more=data.more;$('sd-path').textContent='/sdcard'+sd.path;
    $('sd-page').textContent='第 '+(Math.floor(sd.offset/32)+1)+' 页';sdControls();
  }
  async function sdLoadList(){
    if(!sd.mounted)return;
    $('sd-list').textContent='正在读取目录…'; $('sd-path').textContent='/sdcard'+sd.path; sd.more=false;
    const data=await sdMeta('list',sd.path,{offset:sd.offset});
    if(!data.entries.length&&sd.offset){sd.offset=Math.max(0,sd.offset-32);return sdLoadList();}
    sdRender(data);
  }
  async function sdRefresh(){
    sd.mounted=false; $('sd-list').textContent='正在检查 SD 卡…';
    const info=await sdMeta('info');sd.mounted=info.mounted;sd.max=info.transfer_max;
    $('sd-state').textContent=(MOCK?'模拟 · ':'')+(info.mounted?(info.space_ok?'已挂载':'容量读取失败'):'未挂载');
    for(const [id,n] of [['sd-total',info.total],['sd-free',info.free],['sd-used',info.total-info.free]])$(id).textContent=info.space_ok?sdBytes(n):'—';
    $('sd-progress').value=info.space_ok&&info.total?100*(info.total-info.free)/info.total:0;
    if(!sd.mounted){$('sd-list').textContent='没有可用的 SD 卡，请关机检查后重启。';sd.path='/';sd.offset=0;sd.more=false;return;}
    await sdLoadList();
  }
  async function sdRun(fn){
    if(sd.busy)return;
    sd.busy=true;sdControls();$('sd-message').textContent='处理中…';
    try{await fn();if($('sd-message').textContent==='处理中…')$('sd-message').textContent='';}
    catch(e){$('sd-message').textContent=e.message||'存储操作失败';if(e.status===401)fail(e);}
    finally{sd.busy=false;sdControls();}
  }
  function sdBind(){
    $('sd-refresh').addEventListener('click',()=>sdRun(sdRefresh));
    $('sd-up').addEventListener('click',()=>sdRun(async()=>{sd.path=sdParent(sd.path);sd.offset=0;await sdLoadList();}));
    $('sd-prev').addEventListener('click',()=>sdRun(async()=>{sd.offset=Math.max(0,sd.offset-32);await sdLoadList();}));
    $('sd-next').addEventListener('click',()=>sdRun(async()=>{sd.offset+=32;await sdLoadList();}));
    $('sd-mkdir').addEventListener('click',()=>sdRun(async()=>{
      const n=prompt('文件夹名称');if(n===null)return;
      await sdMeta('mkdir',sdJoin(sd.path,sdValidName(n)));await sdRefresh();$('sd-message').textContent='已创建文件夹';
    }));
    $('sd-upload').addEventListener('click',()=>$('sd-file').click());
    $('sd-file').addEventListener('change',()=>sdRun(async()=>{
      const files=[...$('sd-file').files];$('sd-file').value='';
      if(!files.length)return;
      let done=0;const errors=[];
      for(const f of files){
        try{if(f.size>sd.max)throw Error('超过 16 MiB');$('sd-message').textContent='上传 '+(done+errors.length+1)+'/'+files.length+' · '+f.name;await sdTransfer(sdJoin(sd.path,sdValidName(f.name)),f);done++;}
        catch(e){errors.push(f.name+'：'+e.message);if(e.status===401){fail(e);break;}}
      }
      await sdRefresh();$('sd-message').textContent='上传成功 '+done+'/'+files.length+(errors.length?'；'+errors.join('；'):'');
    }));
  }

  /* Media resources: images decoded in the browser, never on the ESP32. */
  const mediaDefault=()=>({order:['home','clock','lyrics','daily','work','network','pc'],boot:'home',seconds:0,portrait:['','',''],wallpaper:''});
  const mediaDemo=mediaDefault();
  let mediaDemoPageSince=Date.now();
  function mediaDemoPage(page){mock.page=page;mediaDemoPageSince=Date.now();}
  function mediaDemoTick(){
    const now=Date.now(),d=mediaDemo;
    if(d.seconds&&d.order.length>1&&now-mediaDemoPageSince>=d.seconds*1000){
      mediaDemoPage(d.order[(d.order.indexOf(mock.page)+1)%d.order.length]);
    }

  }
  function mediaValidInterval(n){return Number.isInteger(n)&&(n===0||(n>=10&&n<=600));}
  function mediaDimensions(slot){return slot<2?[168,260]:slot===2?[192,188]:[400,300];}
  function mediaPack(rgba,w,h,threshold,dither,edge=0){
    const gray=i=>(299*rgba[i]+587*rgba[i+1]+114*rgba[i+2])/1000;
    const out=new Uint8Array(w*h/8),matrix=[0,8,2,10,12,4,14,6,3,11,1,9,15,7,13,5];
    for(let y=0;y<h;y++)for(let x=0;x<w;x++){
      const j=y*w+x,i=j*4;
      let lum=gray(i);
      if(edge&&x>0&&x<w-1&&y>0&&y<h-1){
        const mean=(gray(i-4)+gray(i+4)+gray(i-w*4)+gray(i+w*4))/4;
        lum-=Math.max(0,mean-lum)*edge/100;
      }
      const t=Math.max(1,Math.min(254,threshold+(dither?(matrix[(y%4)*4+x%4]-7.5)*8:0)));
      if(lum<t)out[j>>3]|=128>>(j%8);
    }
    return out;
  }
  function mediaBitmap(canvas,bits,w,h){
    canvas.width=w;canvas.height=h;
    const ctx=canvas.getContext('2d'),im=ctx.createImageData(w,h);
    for(let j=0;j<w*h;j++){const c=bits[j>>3]&(128>>(j%8))?0:255;im.data[j*4]=im.data[j*4+1]=im.data[j*4+2]=c;im.data[j*4+3]=255;}
    ctx.putImageData(im,0,0);canvas.hidden=false;
  }
  function mediaPanelBitmap(canvas,raw){
    const ctx=canvas.getContext('2d'),im=ctx.createImageData(400,300);
    for(let y=0;y<300;y++)for(let x=0;x<400;x++){
      const inv=299-y,c=raw[(x>>1)*75+(inv>>2)]&(1<<(7-((inv%4)*2+x%2)))?255:0,i=(y*400+x)*4;
      im.data[i]=im.data[i+1]=im.data[i+2]=c;im.data[i+3]=255;
    }
    ctx.putImageData(im,0,0);canvas.hidden=false;
  }
  async function mediaCall(body){
    if(!MOCK)return body?call('POST','/api/media',body):call('GET','/api/media');
    if(!body)return JSON.parse(JSON.stringify(mediaDemo));
    const d=mediaDemo,op=body.op;
    if(op==='theme'){
      const a=await checkAssets(body);d.wallpaper=a.wallpaper;d.portrait=a.portrait;
    }else if(op==='portrait'){
      if(body.path&&sdDemo.get(body.path)?.size!==mediaDimensions(body.slot).reduce((a,b)=>a*b,1)/8)throw Error('立绘尺寸不符');
      d.portrait[body.slot]=body.path;
    }else if(op==='wallpaper'){
      if(body.path&&sdDemo.get(body.path)?.size!==15000)throw Error('壁纸尺寸无效');
      d.wallpaper=body.path;
      if(body.path){if(!d.order.includes('wallpaper'))d.order.push('wallpaper');mediaDemoPage('wallpaper');}
    }else if(op==='pages'){
      if(!body.order.length||new Set(body.order).size!==body.order.length||!body.order.includes(body.boot)||!mediaValidInterval(body.seconds)||body.order.some(p=>!PAGE_NAMES[p]))throw Error('页面设置无效');
      d.order=body.order.slice();d.boot=body.boot;d.seconds=body.seconds;
      if(!d.order.includes(mock.page))mediaDemoPage(d.boot);else mediaDemoPage(mock.page);

    }
    return {ok:true};
  }
  let mediaConfig=null,pageDraft=[],mediaBusy=false,mediaSource=null,mediaBits=null,mediaStored='',mediaReady=false;
  const mediaSlot=()=>Number($('media-slot').value);
  const mediaDir=()=>mediaSlot()<3?'/characters':'/wallpapers';
  function mediaMessage(text){$('media-msg').textContent=text;}
  function mediaControls(){
    const saved=!!mediaStored&&mediaReady,slot=mediaSlot();
    for(const id of ['media-save','media-export'])$(id).disabled=mediaBusy||!mediaBits;
    $('media-apply').disabled=mediaBusy||!saved||slot===3;
    $('media-clear').disabled=mediaBusy||slot===3||!mediaConfig?.portrait[slot];
    $('media-wallpaper').disabled=mediaBusy||!saved||slot!==3;
    for(const id of ['media-reload','media-slot','media-file','media-folder','media-existing','media-list','media-load','media-path','media-load-path','crop-line','crop-reset','crop-photo','crop-x','crop-y','crop-edge','crop-zoom','media-fit','media-threshold','media-dither','media-name','pages-reload','pages-boot','pages-seconds','pages-save','pages-reset'])$(id).disabled=mediaBusy;
    for(const id of ['pages-items'])$(id).querySelectorAll('button').forEach(b=>b.disabled=mediaBusy||b.dataset.unavailable==='1');
    $('media-selection').textContent=mediaStored?(mediaReady?'候选已就绪 · ':'候选未就绪 · ')+mediaStored:'尚未选择已保存的 BIN';
    $('media-current').textContent=slot<3?'当前 SD 绑定：'+(mediaConfig?.portrait[slot]||'无（旧上传或内置资源）'):'静态壁纸 · '+(mediaConfig?.wallpaper||'未设置')+'';
  }
  async function mediaRun(fn,msg='media-msg'){
    if(mediaBusy)return;
    mediaBusy=true;mediaControls();$(msg).textContent='处理中…';
    try{await fn();if($(msg).textContent==='处理中…')$(msg).textContent='';}
    catch(e){$(msg).textContent=e.message||'操作失败';if(e.status===401)fail(e);}
    finally{mediaBusy=false;mediaControls();}
  }
  function mediaInvalidate(){
    mediaStored='';mediaReady=false;$('media-screen').hidden=true;$('media-screen-empty').hidden=false;
  }
  function cropBox(iw,ih,w,h,fit,z,x,y){
    const r=(fit==='contain'?Math.min:Math.max)(w/iw,h/ih)*z/100;
    return [(w-iw*r)*x/100,(h-ih*r)*y/100,iw*r,ih*r];
  }
  function mediaRender(){
    const [z,x,y,e]=['zoom','x','y','edge'].map((id,i)=>Number($('crop-'+id).value||[100,50,50,0][i]));
    $('crop-note').textContent=mediaSource instanceof Uint8Array?'BIN 已是单色位图，使用原始像素。':'缩放 '+z+'% · 取景 '+x+' / '+y+' · 增强 '+e+'% · 阈值 '+$('media-threshold').value;
    const slot=mediaSlot(),[w,h]=mediaDimensions(slot),c=$('media-canvas');
    mediaBits=null;mediaInvalidate();c.hidden=true;$('media-empty').hidden=false;
    if(!mediaSource){mediaControls();return;}
    if(mediaSource instanceof Uint8Array){
      if(mediaSource.length!==w*h/8){mediaMessage('BIN 大小与所选位置不匹配');mediaControls();return;}
      mediaBits=mediaSource;
    }else{
      c.width=w;c.height=h;const ctx=c.getContext('2d');
      ctx.fillStyle='white';ctx.fillRect(0,0,w,h);
      ctx.drawImage(mediaSource,...cropBox(mediaSource.width,mediaSource.height,w,h,$('media-fit').value,z,x,y));
      mediaBits=mediaPack(ctx.getImageData(0,0,w,h).data,w,h,Number($('media-threshold').value),$('media-dither').checked,e);
    }
    mediaBitmap(c,mediaBits,w,h);$('media-empty').hidden=true;
    mediaMessage(w+' × '+h+' · '+mediaBits.length+' 字节（未应用）');mediaControls();
  }
  async function mediaCandidate(path){
    mediaStored=path;mediaReady=false;mediaControls();const slot=mediaSlot(),c=$('media-screen');
    if(MOCK){
      if(slot===3)mediaBitmap(c,mediaBits,400,300);
      else{
        const s=MoedeskPreview.defaultState();s.layout=slot;s.art=mediaBits;
        const fb=MoedeskPreview.render('home',s).fb,ctx=c.getContext('2d'),im=ctx.createImageData(400,300);
        for(let j=0;j<120000;j++){const k=fb[j]?0:255;im.data[j*4]=im.data[j*4+1]=im.data[j*4+2]=k;im.data[j*4+3]=255;}
        ctx.putImageData(im,0,0);c.hidden=false;
      }
    }else{
      const r=await fetch('/api/media/preview',{method:'POST',headers:{'X-MoeDesk-Password':state.password,'Content-Type':'application/json'},body:JSON.stringify({slot,path}),cache:'no-store'});
      if(!r.ok){const e=Error('候选预览失败，请确认文件和屏幕已就绪');e.status=r.status;throw e;}
      const raw=new Uint8Array(await r.arrayBuffer());if(raw.length!==15000)throw Error('候选帧长度不符');mediaPanelBitmap(c,raw);
    }
    $('media-screen-empty').hidden=true;mediaReady=true;mediaControls();
  }
  async function mediaRead(blob,name,path=''){
    if(blob.size>16*1024*1024)throw Error('图片超过 16 MiB');
    if(mediaSource?.close)mediaSource.close();mediaSource=null;mediaRender();
    const isBin=/\.bin$/i.test(name);
    mediaSource=isBin?new Uint8Array(await blob.arrayBuffer()):await createImageBitmap(blob);
    $('media-name').value=name.replace(/\.[^.]+$/,'')+'-'+(mediaSlot()<3?'ABC'[mediaSlot()]:'400x300')+'.bin';
    mediaRender();
    if(isBin&&path&&mediaBits){$('media-name').value=name;await mediaCandidate(path);}
  }
  async function mediaList(){
    const dir=$('media-folder').value,select=$('media-existing');select.textContent='';
    let offset=0;const placeholder=document.createElement('option');placeholder.value='';placeholder.textContent='选择图片或 BIN';select.appendChild(placeholder);
    for(let k=0;k<32;k++){
      let d;try{d=await sdMeta('list',dir,{offset});}catch(e){if(!k){mediaMessage('无法读取目录，可先保存资源自动创建目录或在存储管理检查。');return;}throw e;}
      for(const f of d.entries)if(f.known&&!f.dir&&/\.(bin|png|jpe?g|webp)$/i.test(f.name)){const o=document.createElement('option');o.value=sdJoin(dir,f.name);o.textContent=f.name;select.appendChild(o);}
      if(!d.more)break;offset=d.next;
    }
  }
  async function mediaLoadPath(path){
    if(!path||path[0]!=='/')throw Error('请选择 SD 文件或填写绝对路径');
    const blob=await sdTransfer(path);await mediaRead(blob,path.split('/').pop(),path);
  }
  async function mediaSaveFile(){
    if(!mediaBits)throw Error('先选择图片');
    const name=$('media-name').value.trim();
    if(!name||! /\.bin$/i.test(name)||/[\/\\:*?"<>|\x00-\x1f\x7f]/.test(name)||/^ |[. ]$/.test(name))throw Error('请输入合法 .bin 文件名');
    const dir=mediaDir(),path=sdJoin(dir,name);
    if(new TextEncoder().encode(path).length>240)throw Error('路径过长');
    try{await sdMeta('mkdir',dir)}catch(e){await sdMeta('list',dir,{offset:0});}
    await sdTransfer(path,new Blob([mediaBits],{type:'application/octet-stream'}));
    await mediaCandidate(path);mediaMessage('已保存 SD 卡，候选预览未应用');
  }
  function mediaRow(label){
    const row=document.createElement('div');row.className='media-row';
    const name=document.createElement('span');name.className='media-label';name.textContent=label;row.appendChild(name);return row;
  }
  function mediaItemButton(label,fn,on=true){
    const b=document.createElement('button');b.type='button';b.textContent=label;
    if(!on)b.dataset.unavailable='1';b.disabled=!on||mediaBusy;
    b.addEventListener('click',fn);return b;
  }
  function pageRender(boot){
    const list=$('pages-items'),select=$('pages-boot'),selected=boot||select.value;
    list.textContent='';select.textContent='';
    pageDraft.forEach((p,i)=>{
      const row=mediaRow(PAGE_NAMES[p.id]);
      row.appendChild(mediaItemButton(p.enabled?'已启用 · 隐藏':'已隐藏 · 启用',()=>{if(p.enabled&&pageDraft.filter(x=>x.enabled).length===1)return;p.enabled=!p.enabled;pageRender();}));
      row.appendChild(mediaItemButton('上移',()=>{[pageDraft[i-1],pageDraft[i]]=[pageDraft[i],pageDraft[i-1]];pageRender();},i>0));
      row.appendChild(mediaItemButton('下移',()=>{[pageDraft[i+1],pageDraft[i]]=[pageDraft[i],pageDraft[i+1]];pageRender();},i<pageDraft.length-1));
      list.appendChild(row);
      if(p.enabled){const o=document.createElement('option');o.textContent=PAGE_NAMES[p.id];o.value=p.id;select.appendChild(o);}
    });
    select.value=pageDraft.some(p=>p.enabled&&p.id===selected)?selected:pageDraft.find(p=>p.enabled).id;
  }
  async function mediaReload(which){
    mediaConfig=await mediaCall();
    if(which==='pages'){const order=mediaConfig.order;pageDraft=[...order,...Object.keys(PAGE_NAMES).filter(p=>!order.includes(p))].map(id=>({id,enabled:order.includes(id)}));$('pages-seconds').value=mediaConfig.seconds;pageRender(mediaConfig.boot);}
  }
  function mediaBind(){
    $('media-reload').addEventListener('click',()=>mediaRun(()=>mediaReload('resources')));
    for(const mode of ['line','photo','reset'])$('crop-'+mode).onclick=()=>mediaRun(async()=>{
      if(mode==='reset'){
        $('crop-x').value=$('crop-y').value='50';$('crop-zoom').value='100';$('media-fit').value='cover';
      }
      $('crop-edge').value=mode==='line'?'145':'0';
      $('media-dither').checked=mode==='photo';
      $('media-threshold').value=mode==='line'?'172':mode==='photo'?'128':'160';
      mediaRender();
    });
    $('media-slot').addEventListener('change',()=>{if(mediaSource?.close)mediaSource.close();mediaSource=null;mediaRender();$('media-folder').value=mediaSlot()<3?'/characters':'/wallpapers';mediaRun(mediaList);});
    for(const id of ['crop-x','crop-y','crop-edge','crop-zoom','media-fit','media-threshold','media-dither'])$(id).addEventListener('input',()=>{
      if(!mediaBusy)mediaRender();
    });
    $('media-file').addEventListener('change',()=>mediaRun(async()=>{const f=$('media-file').files[0];$('media-file').value='';if(f)await mediaRead(f,f.name);}));
    $('media-list').addEventListener('click',()=>mediaRun(mediaList));
    $('media-folder').addEventListener('change',()=>mediaRun(mediaList));
    $('media-load').addEventListener('click',()=>mediaRun(()=>mediaLoadPath($('media-existing').value)));
    $('media-load-path').addEventListener('click',()=>mediaRun(()=>mediaLoadPath($('media-path').value.trim())));
    $('media-save').addEventListener('click',()=>mediaRun(mediaSaveFile));
    $('media-export').addEventListener('click',()=>{if(mediaBits)download(mediaBits,'moedesk-resource.bin','application/octet-stream');});
    $('media-apply').addEventListener('click',()=>mediaRun(async()=>{
      if(!mediaReady||mediaSlot()===3)return;
      const slot=mediaSlot();
      await mediaCall({op:'portrait',slot,path:mediaStored});
      await call('PUT','/api/layout',{layout:slot});
      mediaConfig=await mediaCall();await refresh();mediaMessage('已绑定 SD 立绘并应用对应首页样式；隐藏首页时不会强行切页。');
    }));
    $('media-clear').addEventListener('click',()=>mediaRun(async()=>{
      if(mediaSlot()===3||!confirm('解除当前 SD 立绘绑定？不删除文件。'))return;
      await mediaCall({op:'portrait',slot:mediaSlot(),path:''});mediaConfig=await mediaCall();await refresh();mediaMessage('已解除绑定，使用备用资源');
    }));
    $('media-wallpaper').addEventListener('click',()=>mediaRun(async()=>{
      if(!mediaReady||mediaSlot()!==3)return;
      await mediaCall({op:'wallpaper',path:mediaStored});mediaConfig=await mediaCall();await refresh();mediaMessage('已应用静态壁纸');
    }));
    $('pages-reload').addEventListener('click',()=>mediaRun(()=>mediaReload('pages'),'pages-msg'));
    $('pages-reset').addEventListener('click',()=>{const d=mediaDefault();pageDraft=Object.keys(PAGE_NAMES).map(id=>({id,enabled:d.order.includes(id)}));$('pages-seconds').value=0;pageRender('home');$('pages-msg').textContent='默认顺序待应用';});
    $('pages-save').addEventListener('click',()=>mediaRun(async()=>{
      const order=pageDraft.filter(p=>p.enabled).map(p=>p.id),boot=$('pages-boot').value,seconds=Number($('pages-seconds').value);
      if(!order.length||!order.includes(boot)||!mediaValidInterval(seconds))throw Error('至少启用一页，默认页有效，间隔为 0 或 10–600 秒');
      await mediaCall({op:'pages',order,boot,seconds});await mediaReload('pages');await refresh();$('pages-msg').textContent='已应用并保存至设备';
    },'pages-msg'));
  }

  const officeDemo={tasks:Array.from({length:5},()=>({text:'',done:false})),meeting:'',topic:0,offset:0,fresh:true,metrics:{cpu:23,ram:62,disk:47,rx:2457,tx:128,gateway_ms:2,gateway_loss:0,server_ms:12,server_loss:0,dns:1}};
  const work={base:null,remote:null,undo:null,dirty:false,loading:false,saving:false};
  let officeBusy=false,monitorLoading=false,monitorEpoch=0,monitorExpiry=0;
  function boardData(data){
    return {tasks:data.tasks.map(r=>({text:r.text,done:!!r.done})),meeting:data.meeting};
  }
  function equalBoard(a,b){return JSON.stringify(a)===JSON.stringify(b);}
  async function officeCall(body){
    if(!MOCK)return body?call('POST','/api/office',body):call('GET','/api/office');
    if(body?.op==='board'){
      const latest=boardData(officeDemo);
      if(body.base&&!equalBoard(body.base,latest)&&!equalBoard(boardData(body),latest)){
        throw Object.assign(Error('看板已在别处更新，草稿已保留。'),{status:409});
      }
      Object.assign(officeDemo,boardData(body));
    }
    return JSON.parse(JSON.stringify(officeDemo));
  }
  function workForm(trim=false){
    const value=id=>trim?$(id).value.trim():$(id).value;
    return {tasks:Array.from({length:5},(_,i)=>{
      const text=value('work-text-'+i);return {text,done:!!text.trim()&&!!$('work-done-'+i).checked};
    }),meeting:value('work-meeting')};
  }
  function fillWork(b){
    b.tasks.forEach((t,i)=>{$('work-text-'+i).value=t.text;$('work-done-'+i).checked=t.done;});
    $('work-meeting').value=b.meeting;workUpdate();
  }
  function workUpdate(){
    const d=workForm(),items=d.tasks.filter(r=>r.text.trim()),n=items.length,done=items.filter(r=>r.done).length;
    const locked=work.loading||work.saving||!work.base;
    work.dirty=!!work.base&&!equalBoard(d,work.base);
    let invalid=false;
    for(let i=0;i<=5;i++){
      const field=$(i===5?'work-meeting':'work-text-'+i),count=$('work-size-'+(i===5?'meeting':i));
      const value=field.value.trim();
      const bytes=value?new TextEncoder().encode(value).length:0;
      const bad=bytes>72||/[\x00-\x1f\x7f]/.test(value);
      if(bad)invalid=true;
      count.textContent=bytes+' / 72';count.className='bytes'+(bad?' over-limit':'');
      field.disabled=locked;field.setAttribute('aria-invalid',String(bad));
      if(i<5){
        const check=$('work-done-'+i);
        if(!value)check.checked=false;
        check.disabled=locked||!value;
        $('work-up-'+i).disabled=locked||i===0;
        $('work-down-'+i).disabled=locked||i===4;
      }
    }
    $('work-progress').textContent=done+' / '+n+' 已完成';
    $('work-fill').style.width=(n?Math.round(100*done/n):0)+'%';
    $('work-state').textContent=work.loading?'读取中…':work.saving?'保存中…':!work.base?'请重新读取':
      invalid?'请检查超长内容或控制字符':work.remote?'发现其他修改':work.dirty?'草稿未保存':'与设备一致';
    $('office-save').disabled=locked||invalid||!!work.remote;
    $('office-reload').disabled=work.loading||work.saving;
    $('work-undo').disabled=locked||!work.undo;
    $('work-carry').disabled=locked||!done;
    $('work-conflict').className=work.remote?'':'hidden';
    return !locked&&!invalid&&!work.remote;
  }
  function editWork(change){
    if(work.loading||work.saving||!work.base)return;
    work.undo=workForm();
    const d=workForm();change(d);fillWork(d);
  }
  async function readWork(force=false){
    if(work.loading||work.saving)return;
    if(work.dirty&&(!force||!confirm('使用设备上的内容替换未保存的草稿？')))return;
    work.loading=true;workUpdate();
    try{
      const data=boardData(await officeCall());
      work.base=data;work.undo=work.remote=null;
      fillWork(data);$('office-msg').textContent='';
    }catch(e){$('office-msg').textContent='读取失败，保留当前内容。'+e.message;fail(e);}
    finally{work.loading=false;workUpdate();}
  }
  async function saveWork(){
    if(!workUpdate())return;
    const d=workForm(true);work.saving=true;workUpdate();
    try{
      const updated=boardData(await officeCall({op:'board',...d,base:work.base}));
      work.base=updated;work.remote=work.undo=null;fillWork(updated);
      $('office-msg').textContent='已保存工作看板';await refresh();
    }catch(e){
      $('office-msg').textContent=e.message;
      if(e.status===409){
        try{
          work.remote=boardData(await officeCall());
          $('work-remote').textContent=work.remote.tasks.map((r,i)=>(i+1)+'. '+(r.done?'✓ ':'')+(r.text||'—')).join('\n')+
            '\n会议 / 提醒　'+(work.remote.meeting||'—');
        }catch(err){$('office-msg').textContent='核对设备内容失败，草稿已保留。请重试。';if(err.status===401)fail(err);}
      }else if(e.status===401)fail(e);
    }finally{work.saving=false;workUpdate();}
  }
  function officeProbe(m,k){
    const loss=m[k+'_loss'],ms=m[k+'_ms'];
    return loss<0?'未配置 / 无数据':loss===100?'无响应 · 100% 丢包':ms+' ms · '+loss+'% 丢包';
  }
  function monitorRender(data,started=Date.now()){
    const elapsed=Number.isInteger(data?.age_s)?Math.max(0,data.age_s)*1000:0;
    monitorExpiry=data?.fresh?started+45000-elapsed:0;
    const live=monitorExpiry>Date.now(),m=data?.metrics;
    if(!live)monitorExpiry=0;
    $('monitor-state').textContent=(MOCK?'模拟 · ':'')+(!data?'连接中断':live?'实时采集'+(elapsed?' · '+Math.floor(elapsed/1000)+' 秒前':''):'离线 / 等待连接');
    for(const k of ['gateway','server'])$('m-'+k).textContent=live?officeProbe(m,k):'—';
    $('m-dns').textContent=!live?'—':m.dns<0?'未检测':m.dns?'正常':'失败';
    for(const k of ['cpu','ram','disk','rx','tx'])$('m-'+k).textContent=live&&m[k]>=0?
      m[k]+(['rx','tx'].includes(k)?' KiB/s':'%'):'—';
  }
  function monitorDown(){monitorEpoch++;monitorRender(null);}
  async function officeLoad(tab){
    if(tab==='office')return readWork();
    if(monitorLoading)return;
    monitorLoading=true;
    const ticket=++monitorEpoch,started=Date.now();
    try{
      const d=await officeCall();
      if(ticket!==monitorEpoch)return;
      monitorRender(d,started);
      if($('monitor-msg').dataset.failure){$('monitor-msg').textContent='';$('monitor-msg').dataset.failure='';}
    }catch(e){
      if(ticket!==monitorEpoch)return;
      monitorDown();$('monitor-msg').textContent=e.message;$('monitor-msg').dataset.failure='1';
      if(e.status===401)fail(e);
    }finally{monitorLoading=false;}
  }
  async function officeOpen(tab,page){
    if(officeBusy)return;officeBusy=true;
    const msg=$(tab+'-msg');
    try{
      await call('PUT','/api/page',{page});await refresh();
      msg.textContent=tab==='office'&&work.dirty?'已打开设备上的已保存版本，草稿尚未保存。':'已请求切换页面。';
    }catch(e){msg.textContent=e.message;if(e.status===401)fail(e);}
    finally{officeBusy=false;}
  }
  function officeBind(){
    bindTrends();
    setInterval(()=>{
      if(monitorExpiry&&Date.now()>=monitorExpiry)monitorDown();
    },1000);
    for(let i=0;i<5;i++){
      for(const [direction,delta] of [['up',-1],['down',1]]){
        $('work-'+direction+'-'+i).addEventListener('click',()=>editWork(d=>{
          const j=i+delta;if(j>=0&&j<5)[d.tasks[i],d.tasks[j]]=[d.tasks[j],d.tasks[i]];
        }));
      }
      $('work-text-'+i).addEventListener('input',typed);
      $('work-done-'+i).addEventListener('change',typed);
    }
    function typed(){work.undo=null;$('office-msg').textContent='';workUpdate();}
    $('work-meeting').addEventListener('input',typed);
    $('work-carry').addEventListener('click',()=>editWork(d=>{
      d.tasks=d.tasks.filter(r=>r.text.trim()&&!r.done);
      while(d.tasks.length<5)d.tasks.push({text:'',done:false});
    }));
    $('work-undo').addEventListener('click',()=>{
      if(!work.undo)return;const prev=work.undo;work.undo=null;fillWork(prev);
    });
    $('work-rebase').addEventListener('click',()=>{
      if(!work.remote)return;
      work.base=work.remote;work.remote=null;workUpdate();
      $('office-msg').textContent='草稿已保留。下次保存会替换刚核对的设备内容。';
    });
    $('office-reload').addEventListener('click',()=>readWork(true));
    $('office-save').addEventListener('click',saveWork);
    $('office-show').addEventListener('click',()=>officeOpen('office','work'));
    $('monitor-refresh').addEventListener('click',()=>officeLoad('monitor'));
    $('monitor-net-show').addEventListener('click',()=>officeOpen('monitor','network'));
    $('monitor-pc-show').addEventListener('click',()=>officeOpen('monitor','pc'));
    if(typeof window!=='undefined'&&window.addEventListener)window.addEventListener('beforeunload',e=>{
      if(work.dirty){e.preventDefault();e.returnValue='';}
    });
    workUpdate();
  }
  function officeMockInk(page,d){
    const c=document.createElement('canvas');c.width=400;c.height=300;
    if(!c.getContext)return (x,y)=>y===36||y===268;
    const g=c.getContext('2d');g.fillStyle='white';g.fillRect(0,0,400,300);g.fillStyle='black';
    const text=(t,x,y,size=16)=>{g.font=size+'px sans-serif';g.fillText(t,x,y,368);};
    text(PAGE_NAMES[page],16,27,19);g.fillRect(14,36,372,1);
    const m=d.metrics;
    if(page==='work'){
      const tasks=d.tasks.filter(x=>x.text);text(tasks.filter(x=>x.done).length+' / '+tasks.length+' 已完成',16,66);
      tasks.forEach((t,i)=>text((t.done?'☑ ':'□ ')+t.text,18,112+i*29));
      if(!tasks.length)text('请在控制台添加待办',18,112);text('会议：'+(d.meeting||'暂无安排'),16,277);
    }else if(page==='network'){
      text('网关',16,70);text(officeProbe(m,'gateway'),16,100,23);text('服务器',16,150);text(officeProbe(m,'server'),16,180,23);text('DNS：'+(m.dns===1?'正常':'未配置'),16,238);
    }else if(page==='pc'){
      text('CPU '+m.cpu+'%',16,91,28);text('内存 '+m.ram+'%',208,91,28);text('系统盘 '+m.disk+'%',16,160,25);text('下载 '+m.rx+' KiB/s',16,218);text('上传 '+m.tx+' KiB/s',16,250);
    }
    const rgba=g.getImageData(0,0,400,300).data;return (x,y)=>rgba[(y*400+x)*4]<150;
  }

  mockInit();
  bind();
  sdBind();
  mediaBind();
  officeBind();
  if (MOCK) {
    $('mockbar').className = 'mockbar';
    if(OFFLINE){mock.password=state.password='offline-demo';enterWorkspace();}else if (state.password) { enterWorkspace(); } else { showGate('setup'); }
  } else {
    call('GET', '/api/auth')
      .then(function (auth) {
        if (state.password) {
          call('GET', '/api/status').then(enterWorkspace)
            .catch(function () { showGate(auth.password_set ? 'login' : 'setup'); });
        } else {
          showGate(auth.password_set ? 'login' : 'setup');
        }
      })
      .catch(function () {
        setConn(false);
        showGate('login');
        $('gate-text').textContent = '暂时联系不上设备。请确认它已开机，并且这台电脑或手机与它在同一个网络。';
      });
  }

  /* ---------------------------------------------------------------- */
  /* simulation for "?mock=1"                                          */
  /* ---------------------------------------------------------------- */

  var mock;
  function mockInit() {
    var today = new Date();
    mock = {
      password: '',started:Date.now(),art:[null,null,null],lyricsBits:null,
      daily:{config:{mode:0,enabled:true,minute:480,preference:'日系、治愈、奇幻、ACG音乐',categories:['anime','music'],count:3,custom_topic:''},date:0,busy:false,message:'等待生成（离线模拟）',items:[]},
      settings: {
        character: {
          name: '四糸乃',
          quotes: ['千里之行|始于足下|— 老子', '世上无难事|只要肯登攀|— 毛泽东', '天行健|君子以自强不息|— 周易',
            '己所不欲|勿施于人|— 孔子', '路漫漫其修远兮|吾将上下而求索|— 屈原', '海内存知己|天涯若比邻|— 王勃',
            '长风破浪会有时|直挂云帆济沧海|— 李白']
        },
        display: { show_weather: true,layout:0,cycle:false },
        ai: { base_url: 'https://api.deepseek.com', model: 'deepseek-chat', api_key_set: false, key: '' },
        wifi: { ssid: '演示网络' },
        quote_count: 7
      },
      status: {
        device: { name: 'MoeDesk', version: '0.23.0-p11.6 (演示)', uptime_s: 3720, free_heap: 180000 },
        wifi: { started: true, connected: true, ap_active: false, has_network: true, ssid: '演示网络',
          rssi: -52, ip: '192.168.1.24', ap_ssid: '', ap_ip: '0.0.0.0' },
        battery: { valid: true, percent: 78 },
        time: { valid: true, year: today.getFullYear(), month: today.getMonth() + 1, day: today.getDate(),
          hour: today.getHours(), minute: today.getMinutes() },
        weather: { valid: true, temp_c: 12, humidity: 55 },
        sd: { available: false }, page: 'home',lyrics:'waiting',lyrics_policy:'auto',lyrics_source:'none'
      }
    };
    mock.status.wifi.ssid = mock.settings.wifi.ssid;
  }

  function mockCheckQuote(q) {
    var f = q.split('|');
    if (f.length > 3) { return '第 N 条语录最多三段：内容|内容|作者'; }
    var body = f.length > 1 ? f.length - 1 : 1;
    for (var i = 0; i < body; i++) {
      if (!f[i]) { return '语录正文不能为空'; }
      if (chars(f[i]).length > 9) { return '第 N 条语录第 ' + (i + 1) + ' 行最多 9 个字'; }
    }
    if (f.length > 1 && (!f[f.length - 1] || chars(f[f.length - 1]).length > 15)) {
      return '第 N 条语录的作者最多 15 个字，且不能为空';
    }
    return null;
  }

  async function mockCall(method, path, body, password) {
    let fallback=false;
    if(path==='/api/daily'&&method==='POST'&&mock.daily.config.mode&&password===mock.password){
      try{offlineMockRows=await readPack(await sdTransfer(libraryPath));}
      catch(_){fallback=true;try{offlineMockRows=await readPack(await sdTransfer(libraryPath+'.bak'));}catch(_){offlineMockRows=[];}}
    }
    return new Promise(function (resolve, reject) {
      function answer(status, data) {
        if (status !== 200) {
          var err = new Error(data.error); err.status = status; throw err;
        }
        resolve(JSON.parse(JSON.stringify(data)));
      }
      try {
        if (path === '/api/auth') { return answer(200, { password_set: !!mock.password }); }
        /* same rule as the firmware: setting the first password needs no
         * password; everything else (including changing it) does.            */
        var firstTime = path === '/api/auth/password' && !mock.password;
        if (!firstTime && (!mock.password || password !== mock.password)) {
          return answer(401, { error: mock.password ? 'unauthorized' : 'password_not_set' });
        }
        if (path === '/api/auth/password') { mock.password = body.password; return answer(200, { ok: true }); }
        if(path==='/api/ai')return answer(200,body.balance?{balances:[{amount:'8.80',currency:'CNY'}]}:{reply:'今天也请多关照。',tokens:24});
        if (path === '/api/font/chars') { return resolve(null); }
        if(path==='/api/daily'){
          if(method==='PUT'){mock.daily.config={...body};mock.daily.message='设置已保存（模拟）';}
          if(method==='POST'){
            if(!mock.daily.config.enabled)return answer(409,{error:'每日推荐未启用'});
            const n=new Date();const genDate=n.getFullYear()*10000+(n.getMonth()+1)*100+n.getDate();
            const c=mock.daily.config,selected=Object.keys(DAILY_TYPES).filter(x=>c.categories.includes(x));
            const examples={
              anime:['葬送的芙莉莲','夏目友人帐','摇曳露营','水星领航员','虫师'],
              music:['日系轻音乐','钢琴配乐','原声音乐','民谣旋律','吉他小品'],
              movie:['小森林','海街日记','步履不停','完美的日子','菊次郎的夏天'],
              trivia:['极光的颜色','猫的胡须','树木的年轮','海洋潮汐','彩虹的形成'],
              tech:['反射屏原理','闪存存储','无线网络','墨水屏原理','边缘计算'],
              custom:[1,2,3,4,5].map(i=>c.custom_topic+' · '+i)
            };
            let y=n.getFullYear(),m=n.getMonth()+1;if(m<=2){y--;m+=12;}
            const day=365*y+Math.floor(y/4)-Math.floor(y/100)+Math.floor(y/400)+Math.floor((153*(m-3)+2)/5)+n.getDate();
            const offset=c.count%selected.length?day%selected.length:0,quota={};
            for(let i=0;i<c.count;i++){const id=selected[(offset+i)%selected.length];quota[id]=(quota[id]||0)+1;}
            if(c.mode===1||c.mode===2){
              if(!offlineMockRows.length){mock.daily.message='SD 内容库缺失，请先导入';return answer(200,mock.daily);}
              const items=[];for(const type of Object.keys(DAILY_TYPES)){
                const candidates=offlineMockRows.filter(r=>r.type===type),q=quota[type]||0;
                if(candidates.length<q){mock.daily.message='SD 分类数量不足';return answer(200,mock.daily);}
                for(let j=0;j<q;j++)items.push(candidates[(day+j)%candidates.length]);
              }
              mock.daily.date=genDate;mock.daily.items=items;mock.daily.message=fallback?'已使用 SD 备用库（模拟）':'离线内容已更新（模拟）';mock.daily.tokens=0;return answer(200,mock.daily);
            }
            mock.daily.date=genDate;mock.daily.items=Object.keys(DAILY_TYPES).flatMap(type=>Array.from({length:quota[type]||0},(_,i)=>({type,title:examples[type][i],reason:'离线示例 · '+DAILY_TYPES[type]+'（未调用 AI）'})));
            mock.daily.message='模拟推荐已更新';mock.daily.tokens=0;
          }
          mock.daily.offline_bytes=sdDemo.get('/moedesk-offline.tsv')?.size||0;return answer(200,mock.daily);
        }
        if(path==='/api/history'){
          mock.history=mock.history||{enabled:false,failures:0,rows:demoSamples(62)};
          if(method==='PUT')mock.history.enabled=!!body.enabled;
          return answer(200,mock.history);
        }
        if(path==='/api/diagnostics')return answer(200,{version:"0.23.0-p11.6",uptime_s:3720,frame_ready:true,sd_mounted:true,health:{boot:42,up:3720,free:93784,low:59312,largest:32768,sd:1,io:0,miss:2,wr:0},heap_min:120000,reset_reason:1,running:'factory',boot:'factory',ota_ready:false,ota_max:0});
        if(path==='/api/layout'){mock.settings.display.layout=body.layout;mock.settings.display.cycle=false;if(mediaDemo.order.includes('home'))mediaDemoPage('home');return answer(200,{ok:true});}
        if(path==='/api/page'){if(!mediaDemo.order.includes(body.page))return answer(409,{error:'该页面已隐藏'});mediaDemoPage(body.page);return answer(200,{ok:true});}
        if(path==='/api/lyrics/source'){mock.status.lyrics_policy=body.source;mock.status.lyrics_source='none';mock.status.lyrics='waiting';return answer(200,{ok:true});}
        if(path==='/api/lyrics'){
          if(mock.status.lyrics_source&&mock.status.lyrics_source!=='none'&&mock.status.lyrics_source!=='web')return answer(409,{error:'其他来源正在同步'});
          mock.status.lyrics='waiting';mock.status.lyrics_source='none';return answer(200,{ok:true});
        }
        if (path === '/api/status') { mediaDemoTick();mock.status.enabled_pages=mediaDemo.order.slice();const now=new Date();mock.status.time={valid:true,year:now.getFullYear(),month:now.getMonth()+1,day:now.getDate(),hour:now.getHours(),minute:now.getMinutes()}; mock.status.ai={configured:!!mock.settings.ai.key};mock.status.layout=(mock.settings.display.layout+(mock.settings.display.cycle?Math.floor((Date.now()-mock.started)/1800000):0))%7;mock.status.page = mock.page || 'home'; return answer(200, mock.status); }
        if (path === '/api/settings' && method === 'GET') {
          var s = mock.settings;
          return answer(200, { character: s.character, display: s.display,
            ai: { base_url: s.ai.base_url, model: s.ai.model, api_key_set: !!s.ai.key },
            wifi: s.wifi, quote_count: s.quote_count });
        }
        if (path === '/api/settings' && method === 'PUT') {
          if (body.character && body.character.name !== undefined) {
            if (chars(body.character.name).length > NAME_MAX) { return answer(400, { error: '角色名最多 8 个字' }); }
          }
          if (body.character && body.character.quotes) {
            for (var i = 0; i < body.character.quotes.length; i++) {
              var problem = mockCheckQuote(body.character.quotes[i]);
              if (problem) { return answer(400, { error: problem.replace('第 N 条', '第 ' + (i + 1) + ' 条') }); }
            }
          }
          if (body.character && body.character.name !== undefined) { mock.settings.character.name = body.character.name; }
          if (body.character && body.character.quotes) { mock.settings.character.quotes = body.character.quotes; }
          if (body.display) { Object.assign(mock.settings.display,body.display); }
          if (body.ai) {
            if (body.ai.base_url !== undefined) { if(mock.settings.ai.base_url!==body.ai.base_url)mock.settings.ai.key='';mock.settings.ai.base_url = body.ai.base_url; }
            if (body.ai.model !== undefined) { mock.settings.ai.model = body.ai.model; }
            if (body.ai.clear_api_key) { mock.settings.ai.key = ''; }
            if (body.ai.api_key) { mock.settings.ai.key = body.ai.api_key; }
          }
          var st = mock.settings;
          return answer(200, { character: st.character, display: st.display,
            ai: { base_url: st.ai.base_url, model: st.ai.model, api_key_set: !!st.ai.key },
            wifi: st.wifi, quote_count: st.quote_count });
        }
        if (path === '/api/wifi') {
          mock.settings.wifi.ssid = body.ssid; mock.status.wifi.ssid = body.ssid;
          return answer(200, { ok: true, ip: '192.168.1.25' });
        }
        if (path === '/api/reboot') { return answer(200, { ok: true }); }
        answer(404, { error: 'not found' });
      } catch (e) {
        reject(e);
      }
    });
  }

})();
