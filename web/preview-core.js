/*
 * MoeDesk screen preview core.
 *
 * A JavaScript copy of the firmware's drawing code, fed with the very same
 * bytes the firmware uses (web/assets.js, see tools/export_web_assets.py):
 *
 *   drawing primitives   components/rlcd/rlcd.c
 *   home page            main/pet_ui.c
 *
 * tools/check_web_parity.py renders the C code and this file with the same
 * inputs and fails on any pixel that differs. If you change the layout in C,
 * change it here too and run that check.
 *
 * The module has no DOM dependency so it runs in a browser and in Node.
 * Framebuffer: 400 x 300, one byte per pixel, 1 = black ink, 0 = white.
 */
(function (root, factory) {
    if (typeof module === 'object' && module.exports) {
        module.exports = factory(require('./assets.js'));
    } else {
        root.MoedeskPreview = factory(root.MoedeskAssets);
    }
})(typeof globalThis !== 'undefined' ? globalThis : this, function (A) {
    'use strict';

    var W = 400, H = 300;
    var BLACK = 1, WHITE = 0;
    var SM = 0, MD = 1, LG = 2;            /* rlcd_font_size_t */
    var L = A.layout, T = A.text, R = A.rules;

    function decode(s) {
        if (typeof Buffer !== 'undefined') {
            return new Uint8Array(Buffer.from(s, 'base64'));
        }
        var bin = atob(s), out = new Uint8Array(bin.length);
        for (var i = 0; i < bin.length; i++) out[i] = bin.charCodeAt(i);
        return out;
    }

    var FONTS = A.fonts.map(function (f) {
        var index = new Map();
        f.cps.forEach(function (cp, i) { index.set(cp, i); });
        var alignedIndex = new Map(f.aligned.cps.map((cp,i)=>[cp,i]));
        return { w: f.w, h: f.h, rb: f.rb, blob: decode(f.blob), index: index,
                 alignedIndex: alignedIndex, alignedBlob: decode(f.aligned.blob),
                 alignedAdvance: decode(f.aligned.advance) };
    });
    var FONT5 = A.font5x7;
    var ART = A.art.map(data=>decode(data));

    /* The tiny subset of printf the firmware uses: %d %u %ld %s %02d %04d %%
     * (length modifiers such as the "l" in %ld carry no meaning here). */
    function fmt(str, args) {
        var i = 0;
        return str.replace(/%(\d*)(?:ll|l)?([dus%])/g, function (_, width, kind) {
            if (kind === '%') return '%';
            var v = args[i++];
            if (kind === 's') return String(v);
            v = Math.trunc(+v);
            if (!width) return String(v);
            var digits = String(Math.abs(v)).padStart(+width, '0');
            return v < 0 ? '-' + digits : digits;
        });
    }

    /* ---------- drawing primitives (rlcd.c) ---------- */

    function createRenderer() {
        var fb = new Uint8Array(W * H);
        var api = { fb: fb, record: null };

        function px(x, y, c) {                 /* rlcd_set_pixel */
            x &= 0xffff; y &= 0xffff;
            if (x >= W || y >= H) return;
            fb[y * W + x] = c;
        }
        function fillRect(x, y, w, h, c) {
            for (var yy = y; yy < y + h; yy++)
                for (var xx = x; xx < x + w; xx++) px(xx, yy, c);
        }
        function rect(x, y, w, h, c) {
            fillRect(x, y, w, 1, c);
            fillRect(x, y + h - 1, w, 1, c);
            fillRect(x, y, 1, h, c);
            fillRect(x + w - 1, y, 1, h, c);
        }
        function line(x, y, x1, y1, c) {       /* Bresenham, as in rlcd.c */
            var xd = x1 - x, yd = y1 - y;
            var dx = Math.abs(xd), dy = -Math.abs(yd);
            var sx = x < x1 ? 1 : -1, sy = y < y1 ? 1 : -1, err = dx + dy;
            for (;;) {
                px(x, y, c);
                if (x === x1 && y === y1) break;
                var e2 = 2 * err;
                if (e2 >= dy) { err += dy; x += sx; }
                if (e2 <= dx) { err += dx; y += sy; }
            }
        }
        function disc(cx, cy, r, c) {
            var rr = r * r;
            for (var yy = -r; yy <= r; yy++)
                for (var xx = -r; xx <= r; xx++)
                    if (xx * xx + yy * yy <= rr) px(cx + xx, cy + yy, c);
        }
        function drawChar(x, y, ch, scale, c) {   /* rlcd_draw_char, 5x7 */
            var code = ch.charCodeAt(0);
            if (code >= 128) return;
            var g = FONT5[ch] || [0, 0, 0, 0, 0];
            if (scale === 0) scale = 1;
            for (var col = 0; col < 5; col++) {
                var bits = g[col];
                for (var row = 0; row < 7; row++) {
                    if (bits & (1 << row)) fillRect(x + col * scale, y + row * scale, scale, scale, c);
                }
            }
        }
        function drawText(x, y, text, scale, c) {
            var cursor = x, step = 6 * (scale === 0 ? 1 : scale);
            for (var i = 0; i < text.length; i++) {
                drawChar(cursor, y, text[i], scale, c);
                cursor += step;
            }
        }
        function textGlyph(f, cp) {
            var at = f.alignedIndex.get(cp);
            if (at !== undefined) return {blob:f.alignedBlob, at:at, advance:f.alignedAdvance[at]};
            return {blob:f.blob, at:f.index.get(cp), advance:f.w};
        }
        function drawTextSz(x, y, text, sz, c) {
            var f = FONTS[sz], cursor = x;
            for (const ch of text) {
                if (cursor >= W) break;
                var g = textGlyph(f,ch.codePointAt(0));
                if (g.at === undefined) rect(cursor+2,y+2,f.w-4,f.h-4,c);
                else {
                    var glyph = g.at * f.h * f.rb;
                    for (var yy = 0; yy < f.h; yy++) {
                        var row = glyph + yy * f.rb;
                        for (var xx = 0; xx < g.advance; xx++) {
                            if (!(g.blob[row + (xx >> 3)] & (0x80 >> (xx & 7)))) px(cursor + xx, y + yy, c);
                        }
                    }
                }
                cursor += g.advance;
            }
        }
        function textWidthSz(text, sz) {
            var f = FONTS[sz], w = 0;
            for (const ch of text) w = Math.min(65535,w+textGlyph(f,ch.codePointAt(0)).advance);
            return w;
        }
        function bitmap(x, y, w, h, data, c) {     /* rlcd_draw_bitmap_1bpp */
            var rowBytes = ((w + 7) / 8) | 0;
            for (var yy = 0; yy < h; yy++)
                for (var xx = 0; xx < w; xx++)
                    if ((data[yy * rowBytes + (xx >> 3)] >> (7 - (xx & 7))) & 1) px(x + xx, y + yy, c);
        }

        /* Logging wrapper used by the overflow check in the web page. */
        function logText(fn, text, x, y, w, h) {
            if (api.record) api.record.push({ text: text, x: x, y: y, w: w, h: h });
            return fn();
        }

        api.clear = function (c) { fb.fill(c); };
        api.px = px;
        api.fillRect = fillRect;
        api.rect = rect;
        api.line = line;
        api.disc = disc;
        api.text = function (x, y, t, scale, c) {
            return logText(function () { drawText(x, y, t, scale, c); },
                           t, x, y, 6 * scale * t.length, 7 * scale);
        };
        api.textSz = function (x, y, t, sz, c) {
            return logText(function () { drawTextSz(x, y, t, sz, c); },
                           t, x, y, textWidthSz(t, sz), FONTS[sz].h);
        };
        api.textWidthSz = textWidthSz;
        api.bitmap = bitmap;
        /* One hex string, 1 bit per pixel, MSB first, 1 = ink. For the parity check. */
        api.toInkHex = function () {
            var out = [];
            for (var i = 0; i < fb.length; i += 8) {
                var b = 0;
                for (var k = 0; k < 8; k++) b = (b << 1) | fb[i + k];
                out.push((b + 0x100).toString(16).slice(1));
            }
            return out.join('');
        };
        return api;
    }

    /* ---------- home page (pet_ui.c) ---------- */

    function sun(r, cx, cy, discR, rIn, rOut, thick) {
        r.disc(cx, cy, discR, BLACK);
        for (var d = 0; d < 8; d++) {
            var a = d * 0.7853982, ca = Math.cos(a), sa = Math.sin(a);
            var x0 = Math.trunc(cx + rIn * ca + 0.5), y0 = Math.trunc(cy + rIn * sa + 0.5);
            var x1 = Math.trunc(cx + rOut * ca + 0.5), y1 = Math.trunc(cy + rOut * sa + 0.5);
            for (var t = 0; t < thick; t++) r.line(x0 + t, y0, x1 + t, y1, BLACK);
        }
    }

    function cloud(r, x, y) {
        r.disc(x + 6, y + 8, 4, BLACK);
        r.disc(x + 13, y + 6, 6, BLACK);
        r.disc(x + 20, y + 9, 4, BLACK);
        r.fillRect(x + 4, y + 8, 18, 5, BLACK);
    }

    function weatherIcon(r, s, x, y) {
        if (!s.weather_valid) {
            r.rect(x + 6, y + 5, 14, 10, BLACK);
            r.line(x + 7, y + 13, x + 18, y + 6, BLACK);
            return;
        }
        var w = s.wmo;
        var i;
        if (w === 0) {
            sun(r, x + 13, y + 9, 5, 7, 9, 2);
        } else if (w >= 1 && w <= 3) {
            sun(r, x + 7, y + 5, 3, 5, 7, 1);
            cloud(r, x + 4, y + 5);
        } else if (w === 45 || w === 48) {
            cloud(r, x, y);
            r.line(x + 3, y + 16, x + 11, y + 16, BLACK);
            r.line(x + 15, y + 16, x + 23, y + 16, BLACK);
        } else if (w >= 51 && w <= 67) {
            cloud(r, x, y);
            for (i = 0; i < 3; i++) r.line(x + 7 + i * 6, y + 16, x + 5 + i * 6, y + 19, BLACK);
        } else if (w >= 71 && w <= 77) {
            cloud(r, x, y);
            for (i = 0; i < 3; i++) r.fillRect(x + 7 + i * 6, y + 16, 2, 2, BLACK);
        } else if (w >= 80 && w <= 82) {
            cloud(r, x, y);
            r.line(x + 9, y + 16, x + 7, y + 19, BLACK);
            r.line(x + 17, y + 16, x + 15, y + 19, BLACK);
        } else if (w >= 95) {
            cloud(r, x, y);
            r.line(x + 14, y + 15, x + 10, y + 18, BLACK);
            r.line(x + 10, y + 18, x + 15, y + 18, BLACK);
            r.line(x + 15, y + 18, x + 11, y + 19, BLACK);
        } else {
            r.text(x + 8, y + 7, 'WX', 1, BLACK);
        }
    }

    var DROPLET = [0x08, 0x08, 0x1C, 0x1C, 0x3E, 0x3E, 0x7F, 0x7F, 0x3E, 0x1C, 0x1C];

    function droplet(r, x, y, c) {
        for (var i = 0; i < 11; i++)
            for (var b = 0; b < 8; b++)
                if (DROPLET[i] & (0x80 >> b)) r.px(x + b, y + i, c);
    }

    function wifiGlyph(r, x, y, c) {
        var cx = x + 12, cy = y + 16, radii = [5, 10, 15];
        for (var i = 0; i < 3; i++) {
            var rad = radii[i], span = Math.trunc(rad * 0.75 + 0.5);
            for (var dx = -span; dx <= span; dx++) {
                var dy = Math.trunc(Math.sqrt(rad * rad - dx * dx) + 0.5);
                for (var t = 0; t < 2; t++) r.px(cx + dx, cy - dy + t, c);
            }
        }
        r.fillRect(cx - 1, cy - 1, 3, 3, c);
    }

    function wifiStatus(r, x, y, connected) {
        wifiGlyph(r, x, y, BLACK);
        if (connected) return;
        for (var off = -1; off <= 1; off++) r.line(x + 1 + off, y + 17, x + 23 + off, y + 1, WHITE);
        for (var k = 0; k < 2; k++) r.line(x + 1 + k, y + 17, x + 23 + k, y + 1, BLACK);
    }

    function batteryGlyph(r, x, y, pct, valid) {
        r.rect(x, y, 20, 11, BLACK);
        r.fillRect(x + 20, y + 3, 2, 5, BLACK);
        if (!valid) {
            r.line(x + 4, y + 8, x + 10, y + 2, BLACK);
            return;
        }
        if (pct > 100) pct = 100;
        var fill = ((16 * pct / 100) | 0);
        if (fill > 0) r.fillRect(x + 2, y + 2, fill, 7, BLACK);
    }

    function statusBar(r, s) {
        var buf;
        if (s.show_weather !== false) {
            weatherIcon(r, s, 14, L.STATUS_Y);

            buf = s.weather_valid ? fmt('%d°C', [s.temp_c]) : '--';
            r.textSz(14 + 30, L.STATUS_Y + 2, buf, MD, BLACK);

            droplet(r, 14 + 78, L.STATUS_Y + 4, BLACK);
            buf = s.weather_valid ? fmt('%d%%', [s.humidity_pct]) : '--';
            r.textSz(14 + 89, L.STATUS_Y + 4, buf, SM, BLACK);
        }

        wifiStatus(r, 298, L.STATUS_Y, s.wifi_connected);

        buf = s.battery.valid ? fmt('%d%%', [s.battery.percent]) : '--';
        var w = r.textWidthSz(buf, SM);
        r.textSz(361 - w, L.STATUS_Y + 4, buf, SM, BLACK);
        batteryGlyph(r, 366, L.STATUS_Y + 5, s.battery.percent, s.battery.valid);
    }

    function dayOfYear(year2, mon, day) {          /* as in pet_ui.c */
        var days = [31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31];
        var y = 2000 + year2, leap = (y % 4 === 0 && y % 100 !== 0) || y % 400 === 0;
        var total = day;
        for (var m = 1; m < mon && m <= 12; m++) {
            total += days[m - 1];
            if (m === 2 && leap) total++;
        }
        return total;
    }

    function weekdayFrom(year2, mon, day) {        /* Zeller, 0 = Sunday */
        var y = 2000 + year2, m = mon;
        if (m < 3) { m += 12; y--; }
        var k = y % 100, j = Math.trunc(y / 100);
        var h = (day + Math.trunc(13 * (m + 1) / 5) + k + Math.trunc(k / 4) + Math.trunc(j / 4) + 5 * j) % 7;
        return h === 0 ? 6 : h - 1;
    }

    /* pet_ui_quote_index(): one quote per calendar day. */
    function quoteIndex(s) {
        if (!s.time_valid || s.time.mon < 1 || s.time.mon > 12) return 0;
        return dayOfYear(s.time.year, s.time.mon, s.time.day) % T.quotes.length;
    }

    /* split_quote() in pet_ui.c: at most three fields of 47 bytes each. */
    function splitQuote(quote) {
        var out = quote.split('|').slice(0, 3);
        return out.map(function (f) { return f.slice(0, 47); });
    }

    function typeset(r,s,big,x,y){
        const w=big?80:40,h=big?112:60,d=w/8,t=s.time;
        [Math.floor(t.hour/10),t.hour%10,Math.floor(t.min/10),t.min%10].forEach((k,i)=>{
            r.bitmap(x+i*w+(i>=2?w/2:0),y,w,h,Digits['d'+w][s.time_valid&&k<10?k:10],BLACK);
        });
        for(let j=1;j<=2;j++)r.disc(x+2*w+w/4,y+Math.floor(h*j/3),d>>1,BLACK);
        if(big&&s.layout===6&&(s.clock_hide&2))return;
        const date=s.time_valid?fmt('%04d年%d月%d日',[2000+t.year,t.mon,t.day]):T.dateUnknown;
        r.textSz(big?Math.floor((400-r.textWidthSz(date,LG))/2):x+4,y+h+6,date,big?LG:MD,BLACK);
        if(!big&&s.time_valid)r.textSz(x+4,y+h+29,T.weekdayPrefix+T.weekdayCn[weekdayFrom(t.year,t.mon,t.day)],MD,BLACK);
    }
    function calendar(r,s,x,y){
        const t=s.time,m=t.mon,year=2000+t.year;
        if(!s.time_valid||m<1||m>12||t.day<1||t.day>31)return;
        const count=[31,28,31,30,31,30,31,31,30,31,30,31][m-1]+(m===2&&year%4===0&&(year%100!==0||year%400===0)?1:0);
        const offset=(weekdayFrom(t.year,m,1)+6)%7;
        r.line(x,y-5,x+181,y-5,BLACK);
        ['M','T','W','T','F','S','S'].forEach((ch,i)=>r.textSz(x+i*26+13-Math.floor(r.textWidthSz(ch,SM)/2),y,ch,SM,BLACK));
        for(let d=1;d<=count;d++){
            const i=offset+d-1,cx=x+i%7*26+13,cy=y+16+Math.floor(i/7)*17,today=d===t.day;
            if(today)r.fillRect(cx-11,cy-1,22,16,BLACK);
            r.textSz(cx-Math.floor(r.textWidthSz(String(d),SM)/2),cy,String(d),SM,today?WHITE:BLACK);
        }
    }
    function sparkle(r,x,y,n){
        r.line(x-n,y,x+n,y,BLACK);r.line(x,y-n,x,y+n,BLACK);
        r.line(x-2,y-2,x+2,y+2,BLACK);r.line(x-2,y+2,x+2,y-2,BLACK);
    }
    function themedHome(r,s){
        const id=s.layout,art=s.art||ART[id%3];
        r.clear(WHITE);statusBar(r,s);r.line(14,35,386,35,BLACK);
        if(id===3){
            r.bitmap(218,38,168,260,art,BLACK);r.rect(216,38,176,260,BLACK);
            r.rect(8,40,202,134,BLACK);r.fillRect(9,41,200,17,BLACK);
            r.textSz(17,43,'MoeDesk / TIME',SM,WHITE);
            typeset(r,s,false,15,62);r.rect(8,176,202,120,BLACK);calendar(r,s,18,181);
        }else if(id===4){
            r.bitmap(8,39,168,260,art,BLACK);r.rect(188,47,204,173,BLACK);
            r.rect(192,51,196,165,BLACK);r.textSz(202,59,'MoeDesk',SM,BLACK);sparkle(r,372,66,7);
            typeset(r,s,false,199,80);
            r.fillRect(0,228,400,72,WHITE);r.rect(12,228,376,62,BLACK);r.rect(16,232,368,54,BLACK);
            r.fillRect(24,222,93,17,BLACK);r.textSz(30,224,'MoeDesk',SM,WHITE);
            r.textSz(28,252,'今天也请多关照',LG,BLACK);sparkle(r,370,260,6);
        }else{
            r.rect(198,48,194,209,BLACK);r.bitmap(199,49,192,188,art,BLACK);
            r.line(199,238,390,238,BLACK);r.textSz(206,242,'MoeDesk',SM,BLACK);sparkle(r,374,246,5);
            sparkle(r,34,57,8);sparkle(r,176,56,5);typeset(r,s,false,9,72);
            r.rect(10,191,180,65,BLACK);r.textSz(19,199,'WEEK',SM,BLACK);
            const today=s.time_valid?(weekdayFrom(s.time.year,s.time.mon,s.time.day)+6)%7:-1;
            ['M','T','W','T','F','S','S'].forEach((ch,i)=>{const x=17+i*24;r.rect(x,218,22,24,BLACK);if(i===today)r.fillRect(x,218,22,24,BLACK);r.textSz(x+Math.floor((22-r.textWidthSz(ch,SM))/2),224,ch,SM,i===today?WHITE:BLACK);});
            r.line(12,273,388,273,BLACK);r.textSz(12,280,'MoeDesk',SM,BLACK);sparkle(r,381,284,5);
        }
    }
    function coverHome(r,s){
        if(s.overlay&&s.wallpaperBits){
            const pos=(s.overlay-1)%4,large=s.overlay>4,w=large?40:24,h=large?60:38;
            const width=4*w+w/2+16,height=h+10;let x=(pos&1)?390-width:10,y=(pos&2)?290-height:10;
            r.clear(WHITE);r.bitmap(0,0,400,300,s.wallpaperBits,BLACK);
            if(s.tiles?.[0]){
                const point=(i,w,h)=>[Math.min(400-w,(s.tiles[i]-1)%512),Math.min(300-h,Math.floor((s.tiles[i]-1)/512))];
                [x,y]=point(0,width,height);
                for(let i=1;i<=2;i++)if(s.tiles[i]){
                    const w2=i===1?80:64,[u,v]=point(i,w2,32);
                    r.fillRect(u,v,w2,32,WHITE);
                    if(i===1)r.textSz(u+9,v+6,s.time_valid?[s.time.mon,s.time.day].map(a=>String(a).padStart(2,'0')).join('/'):'--/--',MD,BLACK);
                    else{wifiStatus(r,u+5,v+4,s.wifi_connected);batteryGlyph(r,u+36,v+9,s.battery.percent,s.battery.valid);}
                }
            }
            r.fillRect(x,y,width,height,WHITE);r.rect(x+2,y+2,width-4,height-4,BLACK);
            const a=s.time.hour,b=s.time.min;
            [Math.floor(a/10),a%10,Math.floor(b/10),b%10].forEach((d,i)=>{
                r.bitmap(x+8+i*w+(i>=2?w/2:0),y+5,w,h,Digits['d'+w][s.time_valid&&d<10?d:10],BLACK);
            });
            for(let j=1;j<=2;j++)r.disc(x+8+2*w+w/4,y+5+Math.floor(h*j/3),2,BLACK);
            return;
        }
        const mask=s.clock_hide||0;
        r.clear(WHITE);
        if(!(mask&1)){statusBar(r,s);r.line(14,37,385,37,BLACK);}
        const y=51+(mask&2?32:0)+(mask&4?26:0)-(mask&1?15:0);
        typeset(r,s,true,20,y);
        const t=s.time;
        if(s.time_valid&&!(mask&2))centerText(r,200,y+157,'星期'+T.weekdayCn[weekdayFrom(t.year,t.mon,t.day)],MD);
        if(mask&4)return;
        const name=s.character_name||T.characterName,x=200-Math.floor(r.textWidthSz(name,LG)/2);
        r.line(32,262,x-28,262,BLACK);r.line(428-x,262,367,262,BLACK);
        sparkle(r,x-16,262,6);sparkle(r,416-x,262,6);
        r.textSz(x,250,name,LG,BLACK);
    }
    function drawHome(r,s){
        if(s.layout===6){coverHome(r,s);return;}
        if(s.layout>=3&&s.layout<6){themedHome(r,s);return;}
        const cover=s.layout===2,left=s.layout===1;
        const x=left?197:18,w=cover?192:168,h=cover?188:260,ax=left?0:400-w;
        r.clear(WHITE);statusBar(r,s);r.line(14,35,386,35,BLACK);
        r.bitmap(ax,cover?70:40,w,h,s.art||ART[cover?2:left?1:0],BLACK);
        typeset(r,s,false,x,cover?76:47);
        if(!cover)calendar(r,s,x,166);
        else {r.line(18,263,382,263,BLACK);r.textSz(18,275,'MoeDesk',MD,BLACK);}
    }
    function rightText(r,x,y,t,font){r.textSz(x-r.textWidthSz(t,font),y,t,font,BLACK);}
    function centerText(r,x,y,t,font){r.textSz(x-Math.floor(r.textWidthSz(t,font)/2),y,t,font,BLACK);}
    function clockText(s){return s.time_valid?fmt('%02d:%02d',[s.time.hour%100,s.time.min%100]):'--:--';}
    function drawClock(r,s){
        r.clear(WHITE);statusBar(r,s);r.line(14,35,386,35,BLACK);typeset(r,{...s,clock_hide:0},true,20,57);
        const t=s.time,today=s.time_valid?(weekdayFrom(t.year,t.mon,t.day)+6)%7:-1;
        for(let i=0;i<7;i++){
            const cx=50+50*i;
            if(i===today)r.fillRect(cx-18,232,36,30,BLACK);
            r.textSz(cx-8,239,T.weekdayCn[(i+1)%7],MD,i===today?WHITE:BLACK);
            if(i<6)r.line(cx+25,243,cx+25,250,BLACK);
        }
    }
    function header(r,s,title,caption){
        r.clear(WHITE);statusBar(r,Object.assign({},s,{show_weather:false}));
        r.fillRect(14,13,4,16,BLACK);r.textSz(26,13,title,MD,BLACK);
        r.textSz(103,16,caption,SM,BLACK);r.line(14,37,385,37,BLACK);
    }
    function footer(r,s,label){
        r.line(14,268,385,268,BLACK);r.textSz(15,277,label,SM,BLACK);
        rightText(r,385,275,clockText(s),MD);
    }
    function emptyPage(r,title,first,second){
        r.bitmap(12,60,192,188,ART[2],BLACK);
        r.textSz(219,94,title,LG,BLACK);r.fillRect(220,131,32,2,BLACK);
        r.textSz(220,149,first,MD,BLACK);r.textSz(220,175,second,MD,BLACK);
    }
    function rowText(r,x,y,text,font,width,last=true){
        let row='',cut=0,total=0;
        const ellipsis=r.textWidthSz('…',font);
        for(const ch of text){
            const w=r.textWidthSz(ch,font);
            if(total+w>width)break;
            total+=w;row+=ch;
            if(total+ellipsis<=width)cut=row.length;
        }
        const rest=text.slice(row.length);
        if(last&&rest)row=row.slice(0,cut)+'…';
        r.textSz(x,y,row,font,BLACK);
        return rest;
    }
    function badge(r,x,y,label){
        r.fillRect(x,y,r.textWidthSz(label,SM)+12,18,BLACK);
        r.textSz(x+6,y+3,label,SM,WHITE);
    }
    function drawDaily(r,s){
        const d=s.daily||{config:{enabled:true},date:0,items:[]};
        header(r,s,'每日精选','DAILY');
        const count=d.items.length,active=d.config.enabled&&d.date&&count&&count<=5;
        if(active){
            const labels={anime:'动漫',music:'音乐',movie:'电影',trivia:'冷知识',tech:'科技资讯',custom:'自定义'};
            for(let i=0;i<count;i++){
                const item=d.items[i],label=labels[item.type]||'其他';
                if(count===1){
                    badge(r,16,61,label);
                    let more=rowText(r,16,94,item.title,LG,368,false);
                    if(more)rowText(r,16,125,more,LG,368);
                    r.fillRect(16,167,36,2,BLACK);
                    more=rowText(r,16,187,item.reason,MD,368,false);
                    if(more)rowText(r,16,213,more,MD,368);
                }else{
                    const dense=count>=4,y=dense?43+i*45:52+i*75,w=r.textWidthSz(label,SM)+12;
                    badge(r,384-w,y+(dense?0:3),label);
                    rowText(r,16,y,item.title,dense?MD:LG,356-w);
                    rowText(r,16,y+(dense?22:34),item.reason,dense?SM:MD,368);
                    if(i+1<count)r.line(16,y+(dense?39:62),383,y+(dense?39:62),BLACK);
                }
            }
        }else if(!d.config.enabled)emptyPage(r,'已关闭','可在控制台开启','每日精选');
        else if(d.busy)emptyPage(r,'生成中','正在更新内容','请稍候');
        else emptyPage(r,'暂无内容','请在控制台更新','或导入离线内容');
        const date=String(d.date).replace(/^(....)(..)(..)$/,'$1-$2-$3');
        footer(r,s,d.busy?'正在更新':active?date+'    /    '+count+' 条':d.config.enabled?'暂无缓存':'已关闭');
    }
    function drawLyrics(r,s){
        header(r,s,'桌面歌词','LYRICS');
        const mode=s.lyricsBits&&s.lyricsMode||'waiting';
        if(mode!=='waiting')r.bitmap(0,40,400,224,s.lyricsBits,BLACK);
        else emptyPage(r,'等待播放','启动 MoeDesk Agent','或在网页导入 LRC');
        footer(r,s,mode==='playing'?'播放中   /   PLAYING':mode==='paused'?'已暂停   /   PAUSED':'等待连接   /   WAITING');
    }
    function drawWallpaper(r,s){
        r.clear(WHITE);
        if(s.wallpaperBits)r.bitmap(0,0,400,300,s.wallpaperBits,BLACK);
        else{
            r.rect(14,14,372,272,BLACK);
            centerText(r,200,60,'MoeDesk   /   WALLPAPER',SM);sparkle(r,200,97,8);
            centerText(r,200,125,'壁纸尚未就绪',LG);
            centerText(r,200,173,'请在控制台选择 SD 卡壁纸',MD);
            r.line(170,225,230,225,BLACK);
        }
    }
    function drawWork(r,s,v){
        header(r,s,'今日工作','WORK');
        const tasks=(v.tasks||[]).slice(0,5).filter(t=>t.text),total=tasks.length,done=tasks.filter(t=>t.done).length;
        if(!total)emptyPage(r,'暂无待办','请在控制台添加','今日工作');
        else{
            r.textSz(16,50,done+' / '+total,LG,BLACK);
            r.textSz(85,56,'已完成',MD,BLACK);r.rect(152,57,232,10,BLACK);
            if(done)r.fillRect(154,59,Math.floor(228*done/total),6,BLACK);
            tasks.forEach((t,i)=>{
                const y=88+i*34;
                r.rect(16,y,16,16,BLACK);
                if(t.done){
                    r.fillRect(16,y,16,16,BLACK);
                    for(let j=0;j<2;j++){
                        r.line(19,y+7+j,22,y+10+j,WHITE);r.line(22,y+10+j,28,y+4+j,WHITE);
                    }
                }
                rowText(r,44,y,t.text,MD,340);
            });
        }
        r.line(14,268,385,268,BLACK);badge(r,15,274,'会议');
        rightText(r,385,275,clockText(s),MD);
        rowText(r,60,275,v.meeting||'暂无安排',MD,264);
    }
    function drawNetwork(r,m){
        function probe(y,name,ms,loss){
            r.textSz(16,y+4,name,MD,BLACK);
            if(loss<0){
                rightText(r,256,y+4,'未配置',MD);rightText(r,384,y+4,'--',MD);
            }else{
                if(loss===100)rightText(r,256,y+4,'无响应',MD);
                else rightText(r,256,y,ms+' ms',LG);
                const value=loss+'%',width=r.textWidthSz(value,LG);
                if(loss>0){
                    r.fillRect(378-width,y-3,width+8,30,BLACK);
                    r.textSz(382-width,y,value,LG,WHITE);
                }else rightText(r,384,y,value,LG);
            }
        }
        r.textSz(16,53,'目标',SM,BLACK);rightText(r,256,53,'延迟',SM);rightText(r,384,53,'丢包',SM);
        r.line(16,74,383,74,BLACK);
        probe(90,'网关',m.gateway_ms,m.gateway_loss);
        probe(147,'指定服务器',m.server_ms,m.server_loss);
        r.line(16,191,383,191,BLACK);r.textSz(16,219,'DNS 解析',MD,BLACK);
        if(m.dns===0){r.fillRect(330,212,56,30,BLACK);r.textSz(334,215,'失败',LG,WHITE);}
        else rightText(r,384,215,m.dns<0?'未配置':'正常',LG);
    }
    function drawSystem(r,m){
        function gauge(y,label,value){
            r.textSz(16,y+4,label,MD,BLACK);
            rightText(r,384,y,value<0?'--':value+'%',LG);
            if(value<0){for(let x=86;x<306;x+=8)r.line(x,y+12,x+3,y+12,BLACK);return;}
            r.rect(86,y+6,220,12,BLACK);
            if(value)r.fillRect(88,y+8,Math.floor(216*Math.min(value,100)/100),8,BLACK);
        }
        function rate(x,label,value,upload){
            const y=upload?204:216;
            r.line(x+6,204,x+6,216,BLACK);r.line(x+1,210,x+6,y,BLACK);r.line(x+11,210,x+6,y,BLACK);
            r.textSz(x+19,203,label,SM,BLACK);r.textSz(x,226,value<0?'--':String(value),LG,BLACK);
        }
        gauge(54,'CPU',m.cpu);gauge(101,'内存',m.ram);gauge(148,'系统盘',m.disk);
        r.line(16,188,383,188,BLACK);r.line(199,202,199,251,BLACK);
        rate(16,'下载   KiB/s',m.rx,false);rate(218,'上传   KiB/s',m.tx,true);
    }
    function drawOffice(r,s,page){
        const v=s.office||{fresh:false,tasks:[],meeting:'',metrics:{}};
        if(page==='work'){drawWork(r,s,v);return;}
        const net=page==='network';
        header(r,s,net?'网络监控':'电脑性能',net?'NETWORK':'SYSTEM');
        if(!v.fresh)emptyPage(r,'等待连接','请启动电脑端','MoeDesk Agent');
        else if(net)drawNetwork(r,v.metrics);
        else drawSystem(r,v.metrics);
        footer(r,s,v.fresh?'电脑端实时采集':'监控离线');
    }
    function render(page, state, view, record) {
        var r = createRenderer();
        r.record = record || null;
        if (page === 'clock') drawClock(r, state);
        else if(page==='daily')drawDaily(r,state);
        else if(page==="wallpaper")drawWallpaper(r,state);
        else if(page==='lyrics')drawLyrics(r,state);
        else if(['work','network','pc'].includes(page))drawOffice(r,state,page);
        else drawHome(r, state);
        return r;
    }

    /* Text that runs past the right column or onto the bottom frame line. */
    function overflow(r) {
        var right = L.COL_R, bottom = L.FRAME_Y + L.FRAME_H - 1, out = [];
        (r.record || []).forEach(function (t) {
            if (t.x + t.w > right) {
                out.push('“' + t.text + '” 右边缘到 ' + (t.x + t.w) + '，超过 ' + right);
            }
            if (t.y + t.h > bottom) {
                out.push('“' + t.text + '” 下边缘到 ' + (t.y + t.h) + '，压到边框线 ' + bottom);
            }
        });
        return out;
    }

    /* True when the bitmap font has a glyph for this character. */
    function fontHas(ch) {
        var cp = ch.codePointAt(0);
        if (cp === 32 || (cp >= 0x20 && cp < 0x80)) return true;
        return FONTS[LG].index.has(cp);
    }

    /* Fresh default state: today's date, weather data present, battery 80 %. */
    function defaultState() {
        var d = new Date();
        return {
            time: { year: d.getFullYear() % 100, mon: d.getMonth() + 1, day: d.getDate(),
                    hour: d.getHours(), min: d.getMinutes(), sec: d.getSeconds(), wday: d.getDay() },
            time_valid: true,
            temp_c: 12, humidity_pct: 62, wmo: 2, weather_valid: true,
            wifi_connected: true,
            battery: { valid: true, voltage_mv: 3900, percent: 80 },
        };
    }

    return {
        W: W, H: H, layout: L, text: T, rules: R, key: A.key,
        createRenderer: createRenderer, render: render,
        overflow: overflow,
        defaultState: defaultState, fmt: fmt, fontHas: fontHas,
    };
});
