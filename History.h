/*
 * History.h
 * The last 24 hours of temperature (and humidity), kept in RAM and saved to LittleFS,
 * for the small chart on the main page.
 *
 * - One value per 5 minute slot: the average of all readings in that slot (a reading comes every 20 s).
 * - 288 slots = 24 hours, stored as tenths of a degree / percent in int16: 1.2 KB of RAM.
 * - Saved to /hist.bin every 30 minutes and before a planned restart or update (HistSave), and read back
 *   at boot, so the chart survives restarts. Slots the sensor was off for stay empty (a gap in the line).
 * - Without a LittleFS partition (or if it cannot be mounted) the history works from RAM only.
 * - /hist returns the data as JSON, /hist.js is the chart script (cached by the browser).
 *
 * Needs UiTheme.h (server, UiNoDelay, UiSendStatic) and TimeLib (now, timeStatus).
 */
#ifndef HISTORY_H
#define HISTORY_H

#include <LittleFS.h>

#define HIST_STEP		300					// seconds per slot
#define HIST_N			288					// slots kept (24 h)
#define HIST_NONE		INT16_MIN			// empty slot
#define HIST_FILE		"/hist.bin"
#define HIST_MAGIC		0x48495354UL		// "HIST"
#define HIST_SAVE_EVERY	6					// save every 6 slots (30 minutes)

static int16_t	histT[HIST_N];
static int16_t	histH[HIST_N];
static uint32_t	histLast = 0;				// number of the newest stored slot (local time / HIST_STEP), 0 = none
static uint32_t	histCur = 0;				// slot being averaged now
static float	histSumT = 0, histSumH = 0;
static uint16_t	histCnt = 0;
static uint8_t	histUnsaved = 0;
static bool		histFs = false;				// LittleFS mounted
static char		histRev[12] = "0";

struct HistHeader {
	uint32_t magic;
	uint16_t step;
	uint16_t n;
	uint32_t last;
};

static void HistClear(void)
{
	for (int i = 0; i < HIST_N; i++) {
		histT[i] = HIST_NONE;
		histH[i] = HIST_NONE;
	}
	histLast = 0;
}

/* The history log lines: they are printed to telnet, serial and the /log page while debug is on. */

/* Local time of the start of a slot, as dd/mm hh:mm. */
static const char* HistSlotTime(uint32_t slot)
{
	static char b[24];
	if (slot == 0) return "none";
	time_t t = (time_t)slot * HIST_STEP;
	snprintf(b, sizeof(b), "%02d/%02d %02d:%02d", day(t), month(t), hour(t), minute(t));
	return b;
}

/* Number of slots that hold a value. */
static int HistFilled(void)
{
	int c = 0;
	for (int i = 0; i < HIST_N; i++) if (histT[i] != HIST_NONE) c++;
	return c;
}

/* How full LittleFS is and which files it holds. */
static void HistLogFs(const char* when)
{
	if (!debug) return;
	if (!histFs) {
		if (Debug(D_HISTORY)) TELNET.printf("%s: no LittleFS, history in RAM only\r\n", when);
		return;
	}
	if (Debug(D_HISTORY)) TELNET.printf("%s: LittleFS %u of %u bytes used, %u free\r\n", when,
		(unsigned)LittleFS.usedBytes(), (unsigned)LittleFS.totalBytes(), (unsigned)(LittleFS.totalBytes() - LittleFS.usedBytes()));
	File root = LittleFS.open("/");
	int n = 0;
	if (root && root.isDirectory()) {
		for (File f = root.openNextFile(); f; f = root.openNextFile()) {
			if (Debug(D_HISTORY)) TELNET.printf("  %-20s %7u bytes\r\n", f.name(), (unsigned)f.size());
			f.close();
			n++;
		}
		root.close();
	}
	if (n == 0 && Debug(D_HISTORY)) TELNET.println(F("  (no files)"));
}

/* What is in memory now: the newest slot, how many slots hold a value and how many are not saved yet. */
static void HistLogState(const char* when)
{
	if (!debug) return;
	if (Debug(D_HISTORY)) TELNET.printf("%s: newest slot %s, %d/%d slots filled, %d not saved yet\r\n",
		when, HistSlotTime(histLast), HistFilled(), HIST_N, histUnsaved);
}

static void HistSave(void)
{
	if (!histFs) {
		if (Debug(D_HISTORY)) TELNET.println(F("save skipped, no LittleFS"));
		return;
	}
	if (histLast == 0) {
		if (Debug(D_HISTORY)) TELNET.println(F("save skipped, nothing stored yet"));
		return;
	}
	uint32_t ms = millis();
	File f = LittleFS.open(HIST_FILE, "w");
	if (!f) {
		if (Debug(D_HISTORY)) TELNET.println(F("save FAILED, the file could not be opened"));
		return;
	}
	HistHeader hd = { HIST_MAGIC, HIST_STEP, HIST_N, histLast };
	size_t w = f.write((const uint8_t*)&hd, sizeof(hd));
	w += f.write((const uint8_t*)histT, sizeof(histT));
	w += f.write((const uint8_t*)histH, sizeof(histH));
	f.close();
	size_t want = sizeof(hd) + sizeof(histT) + sizeof(histH);
	if (debug) {
		if (w == want) {
			if (Debug(D_HISTORY)) TELNET.printf("saved %u bytes to %s in %lu ms (newest slot %s, %d slots were not saved)\r\n",
				(unsigned)w, HIST_FILE, (unsigned long)(millis() - ms), HistSlotTime(histLast), histUnsaved);
		}
		else {
			if (Debug(D_HISTORY)) TELNET.printf("save FAILED, %u of %u bytes written to %s (LittleFS full?)\r\n", (unsigned)w, (unsigned)want, HIST_FILE);
		}
	}
	if (w == want) histUnsaved = 0;
}

static void HistLoad(void)
{
	if (!histFs) return;
	File f = LittleFS.open(HIST_FILE, "r");
	if (!f) {
		if (Debug(D_HISTORY)) TELNET.printf("no %s yet, starting empty\r\n", HIST_FILE);
		return;
	}
	HistHeader hd;
	bool ok = (f.read((uint8_t*)&hd, sizeof(hd)) == sizeof(hd)) && hd.magic == HIST_MAGIC && hd.step == HIST_STEP && hd.n == HIST_N
		&& f.read((uint8_t*)histT, sizeof(histT)) == sizeof(histT)
		&& f.read((uint8_t*)histH, sizeof(histH)) == sizeof(histH);
	f.close();
	if (ok) histLast = hd.last;
	else HistClear();
	if (debug) {
		if (ok) { if (Debug(D_HISTORY)) TELNET.printf("loaded %s, newest slot %s\r\n", HIST_FILE, HistSlotTime(histLast)); }
		else { if (Debug(D_HISTORY)) TELNET.printf("%s is not valid, starting empty\r\n", HIST_FILE); }
	}
}

/* Stores one finished slot, leaving the slots in between empty. */
static void HistStore(uint32_t slot, int16_t t, int16_t h)
{
	if (histLast == 0 || slot >= histLast + HIST_N || slot + HIST_N <= histLast) {
		/* first value, or more than 24 h since (or before) the last one: start over */
		HistClear();
	}
	else if (slot > histLast) {
		for (uint32_t s = histLast + 1; s < slot; s++) {
			histT[s % HIST_N] = HIST_NONE;
			histH[s % HIST_N] = HIST_NONE;
		}
	}
	histT[slot % HIST_N] = t;
	histH[slot % HIST_N] = h;
	if (slot > histLast || histLast == 0) histLast = slot;
	if (++histUnsaved >= HIST_SAVE_EVERY) HistSave();
}

/* Call with every good reading. h < 0 = no humidity. */
static void HistAdd(float t, float h)
{
	if (timeStatus() != timeSet) return;
	uint32_t slot = (uint32_t)(now() / HIST_STEP);
	if (slot != histCur) {
		if (histCnt > 0 && histCur != 0) {
			float at = histSumT / histCnt;
			float ah = histSumH / histCnt;
			HistStore(histCur, (int16_t)lroundf(at * 10), (h < 0 || ah < 0) ? HIST_NONE : (int16_t)lroundf(ah * 10));
		}
		histCur = slot;
		histSumT = 0;
		histSumH = 0;
		histCnt = 0;
	}
	histSumT += t;
	histSumH += (h < 0) ? -1000 : h;		// any slot with a missing humidity ends up negative = no humidity
	histCnt++;
}

/* /hist: {"s":300,"e":<local time of the newest slot>,"t":[...],"h":[...]}, oldest first, tenths, null = no value.
   The slot being averaged now is added at the end, so the line reaches the present. */
static void HistSendJson(bool withHum)
{
	String o;
	o.reserve(HIST_N * 10 + 64);
	uint32_t last = histLast;
	bool cur = (histCnt > 0 && histCur > last);
	uint32_t end = cur ? histCur : last;
	o = F("{\"s\":");
	o += HIST_STEP;
	o += F(",\"e\":");
	o += String((unsigned long)end * HIST_STEP);
	for (int k = 0; k < (withHum ? 2 : 1); k++) {
		o += k ? F(",\"h\":[") : F(",\"t\":[");
		int16_t* a = k ? histH : histT;
		for (int i = HIST_N - 1; i >= 0; i--) {
			uint32_t s = end - i;
			int16_t v = HIST_NONE;
			if (cur && s == histCur) {
				float av = (k ? histSumH : histSumT) / histCnt;
				if (!(k && av < 0)) v = (int16_t)lroundf(av * 10);
			}
			else if (last != 0 && s <= last && s + HIST_N > last) v = a[s % HIST_N];
			if (v == HIST_NONE) o += F("null");
			else o += (int)v;
			if (i) o += ',';
		}
		o += ']';
	}
	o += '}';
	UiNoDelay();
	server.sendHeader(F("Cache-Control"), F("no-store"));
	server.send(200, "application/json", o);
}

/* The chart: SVG drawn in the browser from /hist, refreshed every 5 minutes. */
static const char HIST_JS[] PROGMEM = R"HISTJS(
(function(){
var box=document.getElementById('chart');if(!box||!window.fetch)return;
var W=640,H=190,L=38,R=box.dataset.h==='1'?38:12,T=10,B=22,svgNS='http://www.w3.org/2000/svg',data=null;
function el(n,a,p){var e=document.createElementNS(svgNS,n);for(var k in a)e.setAttribute(k,a[k]);if(p)p.appendChild(e);return e}
function hm(sec){var d=new Date(sec*1000);return('0'+d.getUTCHours()).slice(-2)+':'+('0'+d.getUTCMinutes()).slice(-2)}
function range(a,minSpan){var lo=Infinity,hi=-Infinity;a.forEach(function(v){if(v!=null){if(v<lo)lo=v;if(v>hi)hi=v}});
if(lo===Infinity)return null;lo/=10;hi/=10;var st=hi-lo>12?5:hi-lo>5?2:1;lo=Math.floor(lo/st)*st;hi=Math.ceil(hi/st)*st;
if(hi-lo<minSpan){var m=(hi+lo)/2;lo=Math.floor(m-minSpan/2);hi=lo+minSpan}return{lo:lo,hi:hi,st:st}}
/* smooth: weighted average over one hour (6 slots before and after, nearer slots count more), so the steps of the
   sensor resolution become gentle slopes; gaps (null) are kept */
function smooth(a){var R=6,o=[],i,k,sm,c,w;for(i=0;i<a.length;i++){if(a[i]==null){o.push(null);continue}sm=0;c=0;
for(k=-R;k<=R;k++){var v=a[i+k];if(i+k>=0&&i+k<a.length&&v!=null){w=R+1-Math.abs(k);sm+=v*w;c+=w}}o.push(sm/c)}return o}
/* curve through the points (monotone cubic: it never overshoots above or below the data) */
function curve(p){if(p.length<2)return p.length?'M'+p[0][0].toFixed(1)+' '+p[0][1].toFixed(1):'';
var n=p.length,d=[],m=[],i;for(i=0;i<n-1;i++)d.push((p[i+1][1]-p[i][1])/(p[i+1][0]-p[i][0]));
m[0]=d[0];m[n-1]=d[n-2];for(i=1;i<n-1;i++)m[i]=(d[i-1]*d[i]<=0)?0:(d[i-1]+d[i])/2;
for(i=0;i<n-1;i++){if(d[i]===0){m[i]=0;m[i+1]=0;continue}var a=m[i]/d[i],b=m[i+1]/d[i],h=a*a+b*b;
if(h>9){var t=3/Math.sqrt(h);m[i]=t*a*d[i];m[i+1]=t*b*d[i]}}
var s='M'+p[0][0].toFixed(1)+' '+p[0][1].toFixed(1);
for(i=0;i<n-1;i++){var dx=(p[i+1][0]-p[i][0])/3;s+='C'+(p[i][0]+dx).toFixed(1)+' '+(p[i][1]+m[i]*dx).toFixed(1)+' '+
(p[i+1][0]-dx).toFixed(1)+' '+(p[i+1][1]-m[i+1]*dx).toFixed(1)+' '+p[i+1][0].toFixed(1)+' '+p[i+1][1].toFixed(1)}return s}
function path(a,y){var d='',seg=[];a.forEach(function(v,i){if(v==null){d+=curve(seg);seg=[];return}seg.push([x(i),y(v/10)])});return d+curve(seg)}
var n,x;
function draw(){
var t=data.t,h=data.h,s=data.s,e=data.e;n=t.length;box.innerHTML='';
/* drawn at the real width, so the labels keep their size on a phone */
W=Math.max(300,Math.round(box.clientWidth||640));H=W<500?170:190;var every=W<480?21600:10800;
var pts=t.filter(function(v){return v!=null}).length;
if(pts<2){box.innerHTML='<p class="chnone">The chart fills in over the next hours.</p>';return}
var r=range(t,2),rh=h?range(h,10):null;
x=function(i){return L+(W-L-R)*i/(n-1)};
var y=function(v){return T+(H-T-B)*(1-(v-r.lo)/(r.hi-r.lo))};
var yh=rh?function(v){return T+(H-T-B)*(1-(v-rh.lo)/(rh.hi-rh.lo))}:null;
var g=el('svg',{viewBox:'0 0 '+W+' '+H,role:'img','aria-label':'Temperature over the last 24 hours'},box);
for(var v=r.lo;v<=r.hi+1e-9;v+=r.st){el('line',{x1:L,x2:W-R,y1:y(v),y2:y(v),class:'cg'},g);
el('text',{x:L-6,y:y(v)+4,'text-anchor':'end',class:'ct'},g).textContent=v+'°'}
if(rh){var hs=(rh.hi-rh.lo)/((r.hi-r.lo)/r.st);for(var k=0;k<=(r.hi-r.lo)/r.st;k++){var hv=rh.lo+k*hs;
el('text',{x:W-R+6,y:yh(hv)+4,class:'ct'},g).textContent=Math.round(hv)+'%'}}
var t0=e-(n-1)*s;
for(var i=0;i<n;i++){var sec=t0+i*s;if(sec%every===0){el('line',{x1:x(i),x2:x(i),y1:T,y2:H-B,class:'cg'},g);
el('text',{x:x(i),y:H-6,'text-anchor':'middle',class:'ct'},g).textContent=hm(sec).slice(0,2)+'h'}}
var st=smooth(t),sh=h?smooth(h):null;
var lt=path(st,y);
el('path',{d:lt+'',class:'cl'},g);
if(sh&&yh)el('path',{d:path(sh,yh),class:'ch'},g);
var li=-1;for(i=n-1;i>=0;i--)if(t[i]!=null){li=i;break}
if(li>=0)el('circle',{cx:x(li),cy:y(st[li]/10),r:3.5,class:'cd'},g);
var cur=el('line',{y1:T,y2:H-B,class:'cc',visibility:'hidden'},g),dot=el('circle',{r:3.5,class:'cd',visibility:'hidden'},g);
var tip=document.getElementById('chtip');
function at(ev){var b=g.getBoundingClientRect(),px=(ev.clientX-b.left)*W/b.width,i=Math.round((px-L)/(W-L-R)*(n-1));
if(i<0)i=0;if(i>n-1)i=n-1;while(i>0&&t[i]==null)i--;if(t[i]==null)return;
cur.setAttribute('x1',x(i));cur.setAttribute('x2',x(i));cur.setAttribute('visibility','visible');
dot.setAttribute('cx',x(i));dot.setAttribute('cy',y(st[i]/10));dot.setAttribute('visibility','visible');
tip.textContent=hm(t0+i*s)+'  '+(t[i]/10).toFixed(1)+'°C'+(h&&h[i]!=null?'  '+(h[i]/10).toFixed(0)+'%':'')}
function off(){cur.setAttribute('visibility','hidden');dot.setAttribute('visibility','hidden');tip.textContent=tip.dataset.d}
g.addEventListener('pointermove',at);g.addEventListener('pointerdown',at);g.addEventListener('pointerleave',off);off()}
function load(){if(document.hidden)return;fetch('/hist',{cache:'no-store'}).then(function(r){return r.json()}).then(function(d){data=d;draw()}).catch(function(){})}
var rt;window.addEventListener('resize',function(){clearTimeout(rt);rt=setTimeout(function(){if(data)draw()},150)});
load();setInterval(load,300000);document.addEventListener('visibilitychange',load);
})();
)HISTJS";

/* Call once in setup(), after the web server is created and before the first reading. */
static void HistBegin(void)
{
	HistClear();
	histFs = LittleFS.begin(true);			// formats the partition the first time
	HistLoad();
	HistLogState("after load");
	HistLogFs("at boot");
	uint32_t crc = esp_crc32_le(0, (const uint8_t*)HIST_JS, strlen(HIST_JS));
	snprintf(histRev, sizeof(histRev), "%08lx", (unsigned long)crc);
	server.on("/hist.js", HTTP_GET, []() { UiSendStatic("application/javascript", HIST_JS); });
}

#endif
