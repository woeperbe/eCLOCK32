/*
 * UiTheme.h
 * Shared look and feel for the eClock32 web pages: setup, main, status and temperatures.
 * Pages are streamed in pieces with server.sendContent(), so no page needs a large String.
 *
 * Speed notes
 * - Output is collected in webString and only sent once about one TCP packet (UI_CHUNK bytes) is ready.
 *   Many tiny chunks were the main cause of slow pages: each one is three socket writes.
 * - Nagle is switched off on every web reply, so small writes never wait 200 ms for an ACK.
 * - Styles and scripts are served once as separate files (/ui.css, /setup.css, /setup.js, /ui.js) that
 *   the browser keeps in its cache. The ?v= token is a CRC of their content, so a firmware with
 *   changed styles is picked up straight away.
 * - The temperature page does not reload itself: the script fetches the page again every 10 seconds and
 *   swaps the content in place.
 */
#ifndef UITHEME_H
#define UITHEME_H

#ifndef UI_PRODUCT
#define UI_PRODUCT "eClock32"
#endif

static const char UI_BASE_CSS[] PROGMEM = R"UIBASE(
:root{--bg:#f0f3ee;--surf:#fff;--ink:#14211b;--mut:#5a6a61;--line:#d2dad3;--board:#0d3a2e;--pick:#0d3a2e;--on:#d9341f;--amb:#e59a00;--focus:#1a6fd6;--hh:calc(76px + env(safe-area-inset-top,0px));color-scheme:light dark}
@media(prefers-color-scheme:dark){:root{--bg:#09130f;--surf:#102019;--ink:#e6eee9;--mut:#95a79c;--line:#243a2f;--board:#0a2a21;--pick:#2b7b5e;--on:#ff5a45;--amb:#ffb62e;--focus:#6aa9ff}}
*{box-sizing:border-box}
html{scroll-behavior:smooth}
body{margin:0;background:var(--bg);color:var(--ink);font:16px/1.45 system-ui,-apple-system,"Segoe UI",Roboto,"Helvetica Neue",sans-serif}
a{color:inherit}
.top{position:sticky;top:0;z-index:30;height:var(--hh);background:var(--board);color:#eaf3ee;display:flex;align-items:center;gap:10px;padding:env(safe-area-inset-top,0px) 20px 0}
.top .brand{flex:1;min-width:0}
.top b{display:block;font-size:20px;letter-spacing:-.01em;overflow:hidden;text-overflow:ellipsis;white-space:nowrap}
.top span{font-size:13px;opacity:.75}
.ghost{background:none;border:1px solid rgba(255,255,255,.35);color:inherit;border-radius:6px;padding:7px 12px;font:inherit;font-size:14px;text-decoration:none;cursor:pointer}
.ghost:hover{background:rgba(255,255,255,.1)}
.sh{border-bottom:2px solid var(--ink);padding-bottom:8px}
.sh.g{margin-top:30px}
.sh h2{font-size:26px;line-height:1.15;letter-spacing:-.015em;margin:0 0 4px}
.sh h3{font-size:15px;margin:0}
.lead{color:var(--mut);margin:0;max-width:62ch}
.lead a{text-decoration-thickness:1px}
:focus-visible{outline:2px solid var(--focus);outline-offset:2px}
.btn{display:inline-block;font:inherit;font-size:14px;font-weight:600;padding:8px 14px;border-radius:6px;border:1px solid var(--line);background:var(--surf);color:var(--ink);cursor:pointer;text-decoration:none;white-space:nowrap}
.btn:hover{border-color:var(--ink)}
.pill{display:inline-flex;align-items:center;gap:8px;font-size:14px;font-weight:600}
.pill::before{content:"";width:10px;height:10px;border-radius:50%;background:var(--amb)}
.pill.ok::before{background:#1f9d62}
.foot{color:var(--mut);font-size:13.5px;margin:18px 0 0}
@media(prefers-reduced-motion:reduce){*{transition:none!important;scroll-behavior:auto!important}}
)UIBASE";

static const char UI_PAGE_CSS[] PROGMEM = R"UIPAGE(
.top.nar{padding-left:max(20px,calc((100vw - 640px)/2));padding-right:max(20px,calc((100vw - 640px)/2))}
.top .ghost+.ghost{margin-left:0}
.wrap{max-width:680px;margin:0 auto;padding:0 20px 48px}
.hero{padding:30px 0 24px;border-bottom:2px solid var(--ink)}
.big{font-size:clamp(60px,19vw,104px);font-weight:700;line-height:1;letter-spacing:-.03em;font-variant-numeric:tabular-nums}
.big small{font-size:.36em;font-weight:600;color:var(--mut);margin-left:6px;letter-spacing:0}
.big .tc,.big .tc small{color:var(--tc)}
.cap{color:var(--mut);margin-top:8px}
.range{display:flex;align-items:center;gap:12px;margin-top:22px;font-size:14px;color:var(--mut);font-variant-numeric:tabular-nums}
.range b{flex:none;min-width:58px;font-size:13px;font-weight:600;color:var(--ink)}
.range+.range{margin-top:14px}
.track{position:relative;flex:1;height:2px;background:var(--line)}
.hero.rg{padding-top:8px}
.range.tg{margin-top:38px}
.track em{position:absolute;bottom:12px;transform:translateX(-50%);font-style:normal;font-size:15px;font-weight:700;line-height:1;white-space:nowrap;color:var(--ink);font-variant-numeric:tabular-nums}
.track i{position:absolute;top:50%;width:14px;height:14px;margin:-7px 0 0 -7px;border-radius:50%;background:var(--c,var(--on));border:2px solid var(--ink)}
.rd{display:grid;grid-template-columns:minmax(0,1fr) auto;gap:2px 16px;align-items:baseline;padding:13px 0;border-bottom:1px solid var(--line)}
.rd .k{display:flex;align-items:center;gap:10px;font-weight:600}
.rd .k i{width:10px;height:10px;border-radius:50%;flex:none;background:var(--c);border:1px solid var(--ink)}
.rd .v{font-size:24px;font-weight:600;font-variant-numeric:tabular-nums;text-align:right}
.rd .v small{font-size:14px;color:var(--mut);font-weight:500;margin-left:3px}
.sunv{--nf:#0b1f4a;display:block;width:100%;max-width:440px;height:auto;margin:16px auto 4px}
@media(prefers-color-scheme:dark){.sunv{--nf:#3a5db0}}
.sunv .hz,.sunv .ar{fill:none;stroke:#6b9bea;stroke-width:1.5}
.sunv .nt{fill:none;stroke:var(--mut);stroke-width:1.5}
.sunv .nf{fill:var(--nf)}
.sunv .sd{fill:#f5c842}
.sunv .sg{fill:none;stroke:#f5c842;stroke-width:3;stroke-dasharray:4 2.1}
.ledwrap{background:#050505;border:1px solid var(--line);border-radius:10px;padding:10px;margin:18px 0 0}
.ledwrap canvas{display:block;width:100%;height:auto}
.rd .s{grid-column:1;color:var(--mut);font-size:13.5px;padding-left:20px}
.kv{display:flex;justify-content:space-between;gap:20px;padding:10px 0;border-bottom:1px solid var(--line)}
.kv span{color:var(--mut)}
.kv b{font-weight:600;text-align:right;min-width:0;overflow-wrap:anywhere;font-variant-numeric:tabular-nums}
.pills{display:flex;flex-wrap:wrap;gap:8px 22px;padding:22px 0 4px}
.pill.n::before{background:var(--mut)}
.act{display:flex;align-items:center;gap:16px;padding:14px 0;border-bottom:1px solid var(--line);text-decoration:none;color:inherit}
.act span{flex:1;min-width:0}
.act b{display:block;font-weight:600}
.act small{display:block;color:var(--mut);font-size:13.5px;line-height:1.35}
.act:hover b{text-decoration:underline}
.btn.pri{background:var(--on);border-color:var(--on);color:#fff}
.panel{margin-top:28px;padding:20px 0;border-top:2px solid var(--ink);border-bottom:1px solid var(--line)}
.panel p{margin:0 0 16px;max-width:60ch;color:var(--mut)}
.panel form{display:flex;flex-wrap:wrap;gap:12px;align-items:center}
input[type=file]{font:inherit;flex:1;min-width:200px;max-width:100%;padding:8px;border:1px dashed var(--mut);border-radius:6px;background:var(--surf);color:inherit}
input[type=file]::file-selector-button{font:inherit;font-weight:600;margin-right:12px;padding:6px 12px;border-radius:6px;border:1px solid var(--line);background:var(--bg);color:var(--ink);cursor:pointer}
.hex{margin:16px 0 0;padding:14px;overflow-x:auto;background:var(--surf);border:1px solid var(--line);border-radius:6px;font:13px/1.5 ui-monospace,SFMono-Regular,Menlo,Consolas,monospace;color:var(--ink)}
.res{padding:34px 0 8px}
.res h2{margin:14px 0 6px;font-size:26px;line-height:1.15;letter-spacing:-.015em}
.res p{margin:0;color:var(--mut);max-width:60ch}
.res .btn{margin-top:24px}
#wifi{display:inline-block;vertical-align:-4px;margin-left:8px;opacity:1;color:#fff}
#wifi svg{display:block;width:22px;height:18px}
#wifi .b{opacity:.22}
#wifi circle.b{fill:currentColor;stroke:none}
#wifi .b.on{opacity:1}
.chartbox{padding:18px 0 12px;border-bottom:1px solid var(--line)}
.chhead{display:flex;justify-content:space-between;align-items:baseline;gap:12px;font-size:13.5px;color:var(--mut);margin-bottom:6px}
.chhead b{color:var(--ink);font-weight:600;font-size:15px}
#chtip{font-variant-numeric:tabular-nums;white-space:pre}
#chart svg{display:block;width:100%;height:auto;touch-action:pan-y}
#chart .cg{stroke:var(--line);stroke-width:1}
#chart .ct{fill:var(--mut);font-size:11px;font-family:inherit}
#chart .cl{fill:none;stroke:var(--on);stroke-width:2;stroke-linejoin:round;stroke-linecap:round}
#chart .ch{fill:none;stroke:var(--focus);stroke-width:1.5;stroke-dasharray:4 3;opacity:.85}
#chart .cd{fill:var(--on);stroke:var(--surf);stroke-width:1.5}
#chart .cc{stroke:var(--mut);stroke-width:1}
.chnone{color:var(--mut);font-size:13.5px;margin:10px 0}
.chleg{display:flex;gap:18px;font-size:12.5px;color:var(--mut);margin-top:4px}
.chleg i{display:inline-block;width:16px;height:0;border-top:2px solid var(--on);vertical-align:middle;margin-right:6px}
.chleg i.h{border-top:2px dashed var(--focus)}
.go{width:9px;height:9px;border-right:2px solid var(--mut);border-top:2px solid var(--mut);transform:rotate(45deg);flex:none;margin-right:4px}
)UIPAGE";

static const char UI_JS[] PROGMEM = R"UIJS(
(function(){
Array.prototype.forEach.call(document.querySelectorAll('a[data-confirm]'),function(a){
a.addEventListener('click',function(e){if(!confirm(a.getAttribute('data-confirm')))e.preventDefault()})});
// Wi-Fi level 0..5 from RSSI (dBm): 5 >= -55, 4 >= -63, 3 >= -70, 2 >= -78, 1 above -100, 0 = unknown
var w=document.getElementById('wifi');
if(w){var r=w.getAttribute('data-rssi'),l=0;
if(r!==''&&+r<0)l=+r>=-55?5:+r>=-63?4:+r>=-70?3:+r>=-78?2:1;
Array.prototype.forEach.call(w.querySelectorAll('.b'),function(e){e.classList.toggle('on',+e.getAttribute('data-l')<=l)});
var t=l?'Wi-Fi '+r+' dBm ('+l+'/5)':'Wi-Fi unknown';
w.setAttribute('title',t);w.setAttribute('aria-label',t)}
// pages with data-live="n" refresh their content every n seconds without a full reload
var L=+document.body.getAttribute('data-live');
if(L>0&&window.fetch&&window.DOMParser)setInterval(function(){if(document.hidden)return;
fetch(location.pathname,{cache:'no-store'}).then(function(r){return r.text()}).then(function(t){
var n=new DOMParser().parseFromString(t,'text/html').querySelector('main'),c=document.querySelector('main');
if(n&&c){var oc=document.getElementById('chart');c.innerHTML=n.innerHTML;if(oc){var nc=document.getElementById('chart');if(nc)nc.parentNode.replaceChild(oc,nc)}}}).catch(function(){})},L*1000);
// LED display emulation on the main page: draws the pixels the clock is showing right now
var cv=document.getElementById('led');
if(cv&&window.fetch){var W=+cv.getAttribute('data-w'),H=8,x2=cv.getContext('2d'),cs=cv.width/W,bl=cv.getAttribute('data-b')==='1';
var draw=function(rows){x2.clearRect(0,0,cv.width,cv.height);
for(var y=0;y<H;y++){var s=rows[y]||'';
for(var x=0;x<W;x++){var on=(parseInt(s.charAt(x>>2)||'0',16)>>(3-(x&3)))&1;
if(on){x2.shadowColor=bl?'#1f3dff':'#ff3b00';x2.shadowBlur=cs*.5;x2.fillStyle=bl?'#a9c6ff':'#ff8a1c'}
else{x2.shadowBlur=0;x2.fillStyle=bl?'#0c1030':'#1c1c1c'}
if(bl){var g=cs*.09;x2.fillRect(x*cs+g,y*cs+g,cs-2*g,cs-2*g)}	// blue modules have square dots
else{x2.beginPath();x2.arc((x+.5)*cs,(y+.5)*cs,cs*.36,0,6.2832);x2.fill()}}}};
if(bl)cv.parentNode.style.background='#02030c';
var poll=function(){if(document.hidden){setTimeout(poll,1000);return}
fetch('/display',{cache:'no-store'}).then(function(r){return r.json()}).then(function(d){draw(d.r);setTimeout(poll,150)}).catch(function(){setTimeout(poll,2000)})};
draw([]);poll()}
})();
)UIJS";

static String SEsc(const char* s)
{
	String o;
	o.reserve(strlen(s) + 8);
	for (; *s; s++) {
		switch (*s) {
		case '&': o += F("&amp;"); break;
		case '<': o += F("&lt;"); break;
		case '>': o += F("&gt;"); break;
		case '"': o += F("&quot;"); break;
		default:  o += *s;
		}
	}
	return o;
}

#define UI_CHUNK 1400

static char uiRev[12] = "0";

/* Sends the collected text once it is about one packet long, or at once with force. */
static void SFlush(bool force = false)
{
	if (webString.length() == 0) return;
	if (!force && webString.length() < UI_CHUNK) return;
	server.sendContent(webString);
	webString.clear();
}

/* Turn off Nagle for the current client, so a reply goes out at once. */
static void UiNoDelay(void)
{
	server.client().setNoDelay(true);
}

/* Starts a streamed (chunked) HTML reply. */
static void UiBeginReply(void)
{
	UiNoDelay();
	server.setContentLength(CONTENT_LENGTH_UNKNOWN);
	server.send(200, "text/html", "");
	webString.clear();
	webString.reserve(UI_CHUNK + 600);
}

/* Sends one or two flash strings as a file that the browser may cache for a year. */
static void UiSendStatic(const char* type, const char* a, const char* b = nullptr)
{
	size_t la = strlen(a);
	size_t lb = b ? strlen(b) : 0;
	UiNoDelay();
	server.sendHeader(F("Cache-Control"), F("public, max-age=31536000, immutable"));
	server.setContentLength(la + lb);
	server.send(200, type, "");
	server.sendContent(a, la);
	if (b) server.sendContent(b, lb);
}

/* Only accept #rrggbb so a stored colour can never break out of a style attribute. */
static String UiColor(const char* c)
{
	if (strlen(c) == 7 && c[0] == '#') {
		bool ok = true;
		for (int i = 1; i < 7; i++) if (!isxdigit((unsigned char)c[i])) ok = false;
		if (ok) return String(c);
	}
	return String("#808080");
}

/* Starts a streamed info page: headers, styles and the opening <body>. refresh = seconds, 0 for none. */
static void UiPageStart(const char* title, int refresh)
{
	UiBeginReply();
	webString += F("<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
		"<meta name=\"viewport\" content=\"width=device-width,initial-scale=1,viewport-fit=cover\">"
		"<meta name=\"color-scheme\" content=\"light dark\">");
	if (refresh > 0) {			/* only without JavaScript: with it, UI_JS refreshes the content in place */
		webString += F("<noscript><meta http-equiv=\"refresh\" content=\"");
		webString += String(refresh);
		webString += F("\"></noscript>");
	}
	webString += F("<link rel=\"icon\" href=\"http://logo.woeper.be/oxo.png\">"
		"<link rel=\"apple-touch-icon\" href=\"http://logo.woeper.be/oxo.png\"><title>");
	webString += SEsc(title);
	webString += F("</title><link rel=\"stylesheet\" href=\"/ui.css?v=");
	webString += uiRev;
	webString += F("\"></head><body");
	if (refresh > 0) {
		webString += F(" data-live=\"");
		webString += String(refresh);
		webString += '"';
	}
	webString += '>';
}

/* The green header band. actions is raw HTML for extra buttons. close adds the Close / Menu button. */
static void UiTopBar(const char* name, const char* sub, const char* actions, bool close)
{
	webString += F("<header class=\"top nar\"><div class=\"brand\"><b>");
	webString += SEsc(name);
	webString += F("</b><span>");
	webString += sub;
	webString += F("</span></div>");
	if (actions) webString += actions;
	if (close) webString += F("<a class=\"ghost\" href=\"/\">Menu</a>");
	webString += F("</header><main class=\"wrap\">");
	SFlush();
}

static void UiPageEnd(void)
{
	webString += F("</main><script src=\"/ui.js?v=");
	webString += uiRev;
	webString += F("\"></script></body></html>");
	SFlush(true);
	server.sendContent("");
}

#endif
