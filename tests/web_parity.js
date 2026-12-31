/*
 * Node side of the web preview parity check. Reads the same 16-integer states
 * as tests/web_parity.c (see the comment there) from stdin, renders each with
 * web/preview-core.js and prints one hex line per state.
 *
 * Usage: node tests/web_parity.js < states.txt
 */
'use strict';
require('../web/digits.js');
const fs = require('fs');
const P = require('../web/preview-core.js');
const T = P.text;
const N = 16;

const QUOTES = [null, '路漫漫其修远兮|吾将上下而求索|— 屈原', '早安', '世界这么大|去看看|— 佚名'];

const pick = (value, count) => (value >= 0 && value < count ? value : 0);

const v = fs.readFileSync(0, 'utf8').trim().split(/\s+/).map(Number);
const out = [];
for (let i = 0; i + N <= v.length; i += N) {
    const s = v.slice(i, i + N);

    const state = {
        time: { year: s[2], mon: s[3], day: s[4], hour: s[5], min: s[6] },
        time_valid: !!s[1],
        weather_valid: !!s[7], wmo: s[8], temp_c: s[9], humidity_pct: s[10],
        wifi_connected: !!s[11],
        battery: { valid: !!s[12], percent: s[13] },
    };
    state.show_weather = !!s[14];
    state.quote = QUOTES[pick(s[15], 4)];
    state.layout=s[0]>=11?3+(s[0]-11)%3:s[0]%3; if((s[0]>=3 && s[0]<6)||(s[0]>=14&&s[0]<17))state.art=Uint8Array.from({length:5460},(_,i)=>i*37);
    state.lyricsMode=['waiting','playing','paused'][s[0]-7];
    state.lyricsBits=Uint8Array.from({length:11200},(_,i)=>i*17+s[15]);
    state.daily={config:{enabled:s[15]!==0},date:s[15]>=2?20261223:0,busy:s[15]===1,items:[{type:'anime',title:'葬送的芙莉莲',reason:'温柔奇幻的旅途'},{type:'music',title:'花譜',reason:'日系音楽 ヨルシカ'},{type:'trivia',title:'薄荷与夏日',reason:'日常细腻。😀'},{type:'movie',title:'小森林',reason:'自然日常'},{type:'anime',title:'冬日来信',reason:'静かな午後'}].slice(0,s[15]<2?0:s[15]===2?1:s[15]===3?3:5)};
    state.office={fresh:s[15]!==0,metrics:{cpu:28,ram:64,disk:s[15]===1?-1:71,rx:128,tx:32,gateway_ms:2,gateway_loss:0,server_ms:-1,server_loss:s[15]===2?100:-1,dns:s[15]%3-1},tasks:[{text:"检查网络",done:true},{text:"更新记录",done:false}],meeting:"今日会议"};
    if(s[15]===4)state.daily.items[2].reason='日常的季节变化';
    if(s[0]===20){state.layout=6;state.clock_hide=s[15]&7;}
    if(s[0]===22)state.wallpaperBits=Uint8Array.from({length:15000},(_,i)=>i*31);
    if(s[15]===5){
        state.daily.date=20261230;
        state.daily.items=[{type:'anime',title:'夏目友人帐',reason:'温柔的妖怪故事，适合午休时看一集。'},{type:'music',title:'钢琴与冬日',reason:'给下午的工作留一点安静的时间。'},{type:'trivia',title:'雪花为什么有六个角',reason:'冰晶的结构决定了雪花的基本形状。'}];
        state.office.metrics={cpu:28,ram:64,disk:71,rx:1480,tx:86,gateway_ms:2,gateway_loss:0,server_ms:18,server_loss:0,dns:1};
        state.office.tasks=['检查核心交换机日志','备份网关配置','','更新工位网络记录','整理本周变更清单'].map((text,i)=>({text,done:i<2}));
        state.office.meeting='14:30  项目进度同步';
    }else if(s[15]===3){
        state.office.metrics={cpu:100,ram:0,disk:-1,rx:10000000,tx:-1,gateway_ms:60000,gateway_loss:99,server_ms:-1,server_loss:100,dns:0};
        state.office.meeting='下午的网络变更前需要检查所有办公设备的接入情况';
        state.office.tasks=['检查网络',state.office.meeting,'备份','更新','整理'].map((text,i)=>({text,done:i%2===0}));
    }else if(s[15]===4){state.office.tasks=[];state.office.meeting='';}
    if(s[0]===24){
        state.layout=6;state.overlay=1+s[15]%8;
        if(s[15]>=16)state.tiles=[153488,1,337];
        if(s[15]<8||s[15]>=16)state.wallpaperBits=Uint8Array.from({length:15000},(_,i)=>i*31);
    }
    const hex = P.render(s[0]===24||s[0]===20?'home':s[0]===21||s[0]===22?'wallpaper':s[0]>=17?['work','network','pc'][s[0]-17]:s[0]===10?'daily':s[0]>=7&&s[0]<=9?'lyrics':s[0]===6?'clock':'home', state).toInkHex();
    out.push(hex);
}
process.stdout.write(out.join('\n') + '\n');
