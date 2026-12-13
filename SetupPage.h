/*
 * SetupPage.h
 * One page setup screen for eClock32.
 *
 * Served on /config. Saves through the existing /setup handler, so every
 * field name below is one that handler already understands.
 * The page is streamed section by section, so it never needs more than a
 * few KB of heap at a time.
 */
#ifndef SETUPPAGE_H
#define SETUPPAGE_H

#include "UiTheme.h"

/******************************************************************************************************
** STATIC PARTS (flash only) **************************************************************************
*******************************************************************************************************
*/
static const char SETUP_CSS[] PROGMEM = R"SETUPCSS(
body{padding-bottom:90px}
.shell{max-width:1000px;margin:0 auto;padding:0 20px;display:grid;grid-template-columns:200px minmax(0,1fr);gap:40px}
nav{position:sticky;top:var(--hh);align-self:start;padding:28px 0;display:flex;flex-direction:column}
nav a{padding:6px 12px;border-left:3px solid var(--line);text-decoration:none;color:var(--mut);font-size:15px}
nav a:hover{color:var(--ink)}
nav a.on{border-color:var(--on);color:var(--ink);font-weight:600}
#f{min-width:0;padding-bottom:40px}
section{padding-top:32px}
.one section{display:none}
.one section.on{display:block}
nav a.ch::after{content:" \2022";color:var(--on)}
.row{display:grid;grid-template-columns:minmax(0,1fr) minmax(150px,280px);gap:6px 24px;align-items:center;padding:12px 0;border-bottom:1px solid var(--line);transition:opacity .15s}
.row.inl{grid-template-columns:minmax(0,1fr) auto}
.row.dim{opacity:.5}
.lab{display:block}
.lab b{display:block;font-weight:600}
.lab small{display:block;color:var(--mut);font-size:13.5px;line-height:1.35;margin-top:1px}
.row.sub .lab{padding-left:16px;margin-left:4px;border-left:2px solid var(--line)}
.ctl{display:flex;align-items:center;gap:8px;justify-content:flex-end;min-width:0}
.ctl>*{min-width:0}
.u{color:var(--mut);font-size:14px;white-space:nowrap;display:inline-block;min-width:24px}
input[type=text],input[type=number],input[type=password],select,textarea{font:inherit;width:100%;padding:9px 10px;border:1px solid var(--line);border-radius:6px;background:var(--surf);color:inherit}
input[type=number]{max-width:130px}
input.mono{font-family:ui-monospace,SFMono-Regular,Menlo,Consolas,monospace;font-size:14px}
textarea{min-height:84px;resize:vertical}
.sw{position:relative;display:inline-block;width:46px;height:26px;flex:none}
.sw input{position:absolute;inset:0;width:100%;height:100%;margin:0;opacity:0;cursor:pointer;z-index:1}
.sw i{position:absolute;inset:0;border-radius:13px;background:var(--line);transition:background .15s}
.sw i::after{content:"";position:absolute;top:3px;left:3px;width:20px;height:20px;border-radius:50%;background:#fff;box-shadow:0 1px 2px rgba(0,0,0,.35);transition:transform .15s}
.sw input:checked+i{background:var(--on)}
.sw input:checked+i::after{transform:translateX(20px)}
.sw input:focus-visible+i{outline:2px solid var(--focus);outline-offset:2px}
.seg{display:inline-flex;border:1px solid var(--line);border-radius:6px;overflow:hidden;background:var(--surf)}
.seg label{position:relative;display:block}
.seg input{position:absolute;inset:0;width:100%;height:100%;margin:0;opacity:0;cursor:pointer}
.seg span{display:block;padding:7px 14px;font-size:14px;font-weight:600;color:var(--mut)}
.seg input:checked+span{background:var(--pick);color:#fff}
.seg input:focus-visible+span{outline:2px solid var(--focus);outline-offset:-2px}
.btn.eye{padding:8px 10px;font-weight:500}
.blk{padding:14px 0;border-bottom:1px solid var(--line)}
.blk b{font-weight:600}
.blk small{display:block;color:var(--mut);font-size:13.5px;margin-top:1px}
.chips{display:flex;flex-wrap:wrap;gap:6px;margin:10px 0}
.chip{font:inherit;font-size:13px;padding:4px 10px;border:1px solid var(--line);border-radius:999px;background:var(--surf);color:var(--ink);cursor:pointer}
.chip:hover{border-color:var(--ink)}
.chip b{font-family:ui-monospace,SFMono-Regular,Menlo,Consolas,monospace;margin-right:6px;color:var(--on)}
.cc{text-align:right;color:var(--mut);font-size:13px;margin-top:4px}
.legend{display:flex;flex-wrap:wrap;gap:6px 18px;align-items:center;font-size:13.5px;color:var(--mut);padding:14px 0 6px}
.legend .btn{padding:5px 10px;font-size:13px}
.legend .gap{flex:1}
.day{display:grid;grid-template-columns:repeat(12,1fr);gap:10px 2px;padding:6px 0 18px;border-bottom:1px solid var(--line)}
@media(min-width:700px){.day{grid-template-columns:repeat(24,1fr)}}
.hr{display:flex;flex-direction:column;align-items:stretch;gap:2px}
.hr label{position:relative;display:grid;place-items:center;height:26px;cursor:pointer}
.hr input{position:absolute;inset:0;width:100%;height:100%;margin:0;opacity:0;cursor:pointer}
.hr em{font-style:normal;font-size:11px;color:var(--mut);text-align:center;font-variant-numeric:tabular-nums;margin-top:2px}
.dot{display:block;width:12px;height:12px;border-radius:50%;border:2px solid var(--line);transition:background .1s}
.hr input:focus-visible+.dot{outline:2px solid var(--focus);outline-offset:2px}
.hr input:checked+.h2,i.h2{background:var(--on);border-color:var(--on);box-shadow:0 0 0 3px color-mix(in srgb,var(--on) 25%,transparent)}
.hr input:checked+.h1,i.h1{background:var(--amb);border-color:var(--amb)}
.hr input:checked+.h0,i.h0{background:var(--mut);border-color:var(--mut)}
i.dot{display:inline-block;vertical-align:-2px;margin-right:6px}
.pal{display:grid;grid-template-columns:repeat(auto-fill,minmax(130px,1fr));gap:18px 14px;padding:16px 0;align-items:start}
.pal label{display:flex;flex-direction:column;gap:6px;font-size:13.5px;color:var(--mut)}
input[type=color]{width:100%;height:42px;padding:2px;border:1px solid var(--line);border-radius:6px;background:var(--surf);cursor:pointer}
#bar{position:fixed;left:0;right:0;bottom:0;z-index:20;background:var(--board);color:#eaf3ee;display:flex;flex-wrap:wrap;align-items:center;justify-content:center;gap:12px 14px;padding:12px 20px calc(12px + env(safe-area-inset-bottom));transform:translateY(120%);transition:transform .2s}
#bar.show{transform:none}
#bar .msg{display:flex;align-items:center;gap:8px;font-weight:600}
#bar .msg::before{content:"";width:10px;height:10px;border-radius:50%;background:var(--amb)}
#bar .btn{background:none;color:inherit;border-color:rgba(255,255,255,.4)}
#bar .btn.pri{background:var(--on);border-color:var(--on);color:#fff}
#toast{position:fixed;top:calc(var(--hh) + 10px);left:50%;transform:translate(-50%,-160%);background:var(--ink);color:var(--bg);padding:10px 16px;border-radius:8px;z-index:30;opacity:0;visibility:hidden;transition:transform .2s,opacity .2s,visibility .2s;font-weight:600;max-width:90vw}
#toast.show{transform:translate(-50%,0);opacity:1;visibility:visible}
#toast.err{background:var(--on);color:#fff}
#wait{position:fixed;inset:0;background:var(--bg);display:none;place-items:center;text-align:center;z-index:40;padding:24px}
#wait.show{display:grid}
#mapbox{padding:12px 0 16px;border-bottom:1px solid var(--line)}
.mapq{display:flex;gap:8px;margin-bottom:10px}
#map{height:min(60vh,420px);border:1px solid var(--line);border-radius:6px;background:var(--surf)}
.mapc{color:var(--mut);font-size:13.5px;margin-top:6px;min-height:1.3em}
@media(max-width:860px){
.shell{display:block;padding:0}
nav{flex-direction:row;overflow-x:auto;padding:0 10px;background:var(--bg);border-bottom:1px solid var(--line);z-index:10;scrollbar-width:none}
nav a{border-left:0;border-bottom:3px solid transparent;white-space:nowrap;padding:13px 10px}
nav a.on{border-bottom-color:var(--on)}
#f{padding:0 16px 40px}
}
@media(max-width:560px){
.row{grid-template-columns:1fr}
.row.inl{grid-template-columns:minmax(0,1fr) auto}
.ctl{justify-content:flex-start}
input[type=number]{max-width:none}
}
)SETUPCSS";

static const char SETUP_NAV[] PROGMEM = R"SETUPNAV(
<nav id="nav" aria-label="Setup sections">
<a href="#clock">Clock</a>
<a href="#place">Time &amp; place</a>
<a href="#show">On the display</a>
<a href="#look">Display animation</a>
<a href="#sched">Brightness</a>
<a href="#slogan">Slogans</a>
<a href="#sensors">Other sensors</a>
<a href="#prices">Prices</a>
<a href="#p1">P1 meter</a>
<a href="#sql">SQL logging</a>
<a href="#push">Notifications</a>
<a href="#backup">Cloud backup</a>
<a href="#infopage">Info page</a>
<a href="#system">Updates &amp; restart</a>
</nav>
)SETUPNAV";

static const char SETUP_TAIL[] PROGMEM = R"SETUPTAIL(
<div id="bar" role="region" aria-label="Unsaved changes">
<span class="msg" id="cnt" aria-live="polite">0 changes not saved</span>
<button type="button" class="btn" id="discard">Discard</button>
<button type="submit" form="f" class="btn pri">Save changes</button>
</div>
<div id="toast" role="status"></div>
<div id="wait"><div><h2>Restarting the clock</h2><p class="lead">This page reloads when the clock is back.</p></div></div>
<noscript><style>#bar{transform:none}</style></noscript>
)SETUPTAIL";

/* Served as /setup.js and kept in the browser cache. */
static const char SETUP_JS[] PROGMEM = R"SETUPJS(
(function(){
var $=function(s,r){return(r||document).querySelector(s)},$$=function(s,r){return Array.prototype.slice.call((r||document).querySelectorAll(s))};
var f=$('#f'),bar=$('#bar'),cnt=$('#cnt'),tl=$('#toast'),base={},busy=false,tt;
var H={'Content-Type':'application/x-www-form-urlencoded'};
function snap(){var m={};new FormData(f).forEach(function(v,k){m[k]=v});return m}
function changed(){var n=0,c=snap(),k;for(k in c)if(c[k]!==base[k])n++;return n}
function deps(){
$$('[data-if]').forEach(function(r){var c=$('input[type=checkbox][name="'+r.getAttribute('data-if')+'"]',f);r.classList.toggle('dim',!!c&&!c.checked)});
$$('[data-ifnot]').forEach(function(r){var c=$('input[type=checkbox][name="'+r.getAttribute('data-ifnot')+'"]',f);r.classList.toggle('dim',!!c&&c.checked)})}
function marks(){var c=snap();$$('#nav a').forEach(function(a){var s=$(a.getAttribute('href'),f),d=false;
if(s)$$('[name]',s).forEach(function(e){if(c[e.name]!==base[e.name])d=true});a.classList.toggle('ch',d)})}
function update(){var n=changed();bar.classList.toggle('show',n>0);cnt.textContent=n+(n==1?' change':' changes')+' not saved';deps();marks()}
function toast(t,err){tl.textContent=t;tl.className='show'+(err?' err':'');clearTimeout(tt);tt=setTimeout(function(){tl.className=''},err?5000:2200)}
function save(){
if(busy)return Promise.resolve(false);busy=true;
return fetch('/setup',{method:'POST',headers:H,body:new URLSearchParams(new FormData(f)).toString()})
.then(function(r){if(!r.ok)throw 0;base=snap();update();toast('Saved');busy=false;return true})
.catch(function(){busy=false;toast('Could not save. Check that the clock is reachable.',1);return false})}
f.addEventListener('input',update);f.addEventListener('change',update);
f.addEventListener('submit',function(e){e.preventDefault();save()});
$('#discard').addEventListener('click',function(){f.reset();update()});
document.addEventListener('keydown',function(e){if((e.ctrlKey||e.metaKey)&&e.key=='s'){e.preventDefault();if(changed())save()}});
window.addEventListener('beforeunload',function(e){if(changed()){e.preventDefault();e.returnValue=''}});
$$('.eye').forEach(function(b){b.addEventListener('click',function(){var i=b.previousElementSibling,h=i.type=='password';i.type=h?'text':'password';b.textContent=h?'Hide':'Show'})});
var cur,sl=[['mainslogan','mscnt'],['guestslogan','gscnt']].map(function(q){var t=$('#'+q[0]),c=$('#'+q[1]);
function u(){c.textContent=t.value.length+' of 255'}
t.addEventListener('input',u);t.addEventListener('focus',function(){cur=t});u();return t});
cur=sl[0];
$$('.chip').forEach(function(b){b.addEventListener('click',function(){
var ms=cur,t=b.getAttribute('data-t');if(ms.value.length+t.length>255)return;
var s=ms.selectionStart==null?ms.value.length:ms.selectionStart,e=ms.selectionEnd==null?s:ms.selectionEnd;
ms.value=ms.value.slice(0,s)+t+ms.value.slice(e);ms.focus();ms.selectionStart=ms.selectionEnd=s+t.length;
ms.dispatchEvent(new Event('input',{bubbles:true}))})});
var P={bright:function(){return 2},dim:function(h){return(h>=22||h<6)?1:2},off:function(h){return h<6?0:2}};
$$('[data-p]').forEach(function(b){b.addEventListener('click',function(){
var fn=P[b.getAttribute('data-p')],h,r;
for(h=0;h<24;h++){r=$('input[name=H'+h+'][value="'+fn(h)+'"]',f);if(r)r.checked=true}
update()})});
function poll(){fetch('/',{cache:'no-store'}).then(function(r){if(r.ok)location.reload();else setTimeout(poll,2000)}).catch(function(){setTimeout(poll,2000)})}
$('#restart').addEventListener('click',function(){
if(!confirm('Restart the clock now? The display goes dark for about 15 seconds.'))return;
function go(){$('#wait').classList.add('show');fetch('/setup',{method:'POST',headers:H,body:'reboot=1'}).catch(function(){});setTimeout(poll,9000)}
if(changed())save().then(function(ok){if(ok)go()});else go()});
$$('.pf').forEach(function(b){b.addEventListener('click',function(){var w=b.getAttribute('data-w'),o=$('#pr_'+w);
function go(){b.disabled=true;o.textContent='Reading, this can take a few seconds...';
fetch('/fetchprices',{method:'POST',headers:H,body:'w='+w}).then(function(r){return r.text()}).then(function(x){o.textContent=x;b.disabled=false}).catch(function(){o.textContent='No answer from the clock.';b.disabled=false})}
if(changed())save().then(function(ok){if(ok)go()});else go()})});
var tkb=$('#p1tk');
if(tkb){var tks=$('#p1tkstop'),tkm=$('#p1tkmsg'),tku=$('#p1user'),tkrun=false,tkn=0,tkt;
var tkstop=function(t){tkrun=false;clearTimeout(tkt);tkb.disabled=false;tks.style.display='none';if(t)tkm.textContent=t};
var tktry=function(){if(!tkrun)return;tkn++;
fetch('/p1token',{method:'POST',headers:H,body:'name='+encodeURIComponent(tku.value)}).then(function(r){return r.text()}).then(function(x){
if(!tkrun)return;var i=x.indexOf('|'),s=x.slice(0,i),t=x.slice(i+1);
if(s=='wait'){tkm.textContent='Waiting for the button on the P1 meter. Press it briefly, less than 2 seconds. (try '+tkn+')';tkt=setTimeout(tktry,2500)}
else if(s=='ok'){tkstop('Got the token. Saving it...');$('#p1token').value=t;$('#p1v2').checked=true;update();
save().then(function(ok){tkm.textContent=ok?'Token received and saved. API v2 is on.':'Token received. Press Save to keep it.'})}
else tkstop(t)}).catch(function(){tkstop('No answer from the clock.')})};
var tkgo=function(){tkrun=true;tkn=0;tkb.disabled=true;tks.style.display='';tkm.textContent='Asking the P1 meter...';tktry()};
tkb.addEventListener('click',function(){if(!tku.value.replace(/\s/g,'')){tkm.textContent='Give a user name first.';return}
if(changed())save().then(function(ok){if(ok)tkgo()});else tkgo()});
tks.addEventListener('click',function(){tkstop('Stopped.')})}
var links=$$('#nav a'),secs=$$('section',f);
function show(id,push){var s=secs.filter(function(x){return x.id==id})[0]||secs[0];
secs.forEach(function(x){x.classList.toggle('on',x===s)});
links.forEach(function(a){var on=a.getAttribute('href')=='#'+s.id;a.classList.toggle('on',on);
if(on&&a.scrollIntoView&&getComputedStyle(a.parentNode).flexDirection=='row')a.scrollIntoView({inline:'center',block:'nearest'})});
if(push&&history.replaceState)history.replaceState(null,'','#'+s.id);window.scrollTo(0,0)}
f.classList.add('one');
links.forEach(function(a){a.addEventListener('click',function(e){e.preventDefault();show(a.getAttribute('href').slice(1),1)})});
window.addEventListener('hashchange',function(){show(location.hash.slice(1))});
show(location.hash.slice(1));
/* map picker. #longitude is the field shown as Latitude (north-south) and #latitude the one shown as Longitude, see the setup page. Leaflet and OpenStreetMap: Leaflet and OpenStreetMap, loaded only when the map is opened */
var mb=$('#mapbtn');
if(mb){var box=$('#mapbox'),lat=$('#longitude'),lon=$('#latitude'),mc=$('#mapc'),mq=$('#mapq'),map=null,pin=null;
function num(e){var v=parseFloat(String(e.value).replace(',','.'));return isFinite(v)?v:null}
function say(t){mc.textContent=t}
function setLL(ll){lat.value=ll.lat.toFixed(6);lon.value=ll.lng.toFixed(6);update();say('Latitude '+lat.value+', longitude '+lon.value)}
function place(ll){if(pin)pin.setLatLng(ll);else{pin=L.marker(ll,{draggable:true,keyboard:false}).addTo(map);pin.on('dragend',function(){setLL(pin.getLatLng())})}}
/* centre on the coordinates in the two fields; false when they are empty or 0, 0 */
function centre(){var a=num(lat),o=num(lon);if(a===null||o===null||(a===0&&o===0))return false;
place([a,o]);map.setView([a,o],Math.max(map.getZoom()||0,16));return true}
function init(){map=L.map('map').setView([50.5,4.47],8);
var has=centre();
L.tileLayer('https://tile.openstreetmap.org/{z}/{x}/{y}.png',{maxZoom:19,attribution:'&copy; OpenStreetMap contributors'}).addTo(map);
map.on('click',function(e){place(e.latlng);setLL(e.latlng)});
say(has?'The pin shows the saved place. Click the map to move it.':'Click the map where the sensor is.')}
function load(cb){if(window.L)return cb();
var c=document.createElement('link');c.rel='stylesheet';c.href='https://unpkg.com/leaflet@1.9.4/dist/leaflet.css';document.head.appendChild(c);
var s=document.createElement('script');s.src='https://unpkg.com/leaflet@1.9.4/dist/leaflet.js';s.onload=cb;
s.onerror=function(){say('Could not load the map. This computer needs internet access for it.')};document.head.appendChild(s)}
mb.addEventListener('click',function(){var open=box.hidden;box.hidden=!open;mb.textContent=open?'Hide map':'Show map';mb.setAttribute('aria-expanded',open);
if(open)load(function(){if(!map)init();else{map.invalidateSize();centre()}})});
function edited(){var a=num(lat),o=num(lon);if(map&&a!==null&&o!==null){place([a,o]);map.panTo([a,o])}}
lat.addEventListener('change',edited);lon.addEventListener('change',edited);
function find(){var t=mq.value.trim();if(!t||!map)return;say('Searching…');
fetch('https://nominatim.openstreetmap.org/search?format=json&limit=1&q='+encodeURIComponent(t)).then(function(r){return r.json()})
.then(function(d){if(!d.length){say('Nothing found for “'+t+'”.');return}
map.setView([+d[0].lat,+d[0].lon],15);say(d[0].display_name+'. Now click the exact spot.')})
.catch(function(){say('Search did not work. Zoom in on the map instead.')})}
$('#mapgo').addEventListener('click',find);
mq.addEventListener('keydown',function(e){if(e.key==='Enter'){e.preventDefault();find()}})}
base=snap();update();
})();
)SETUPJS";

/******************************************************************************************************
** HTML BUILDING BLOCKS *******************************************************************************
*******************************************************************************************************
*/
static void SOpen(const char* id, const char* title, const char* lead)
{
	webString += F("<section id=\"");
	webString += id;
	webString += F("\"><div class=\"sh\"><h2>");
	webString += title;
	webString += F("</h2>");
	if (lead && *lead) {
		webString += F("<p class=\"lead\">");
		webString += lead;
		webString += F("</p>");
	}
	webString += F("</div>");
}

static void SClose(void)
{
	webString += F("</section>");
	SFlush();
}

static void SGroup(const char* title)
{
	webString += F("<div class=\"sh g\"><h3>");
	webString += title;
	webString += F("</h3></div>");
}

/* dep: name of a switch this row depends on. Prefix with ! to dim the row when that switch is ON. */
static void SRow(const char* label, const char* hint, const char* forid, const char* dep, bool inl)
{
	webString += F("<div class=\"row");
	if (inl) webString += F(" inl");
	if (dep) webString += F(" sub");
	webString += '"';
	if (dep) {
		bool neg = (dep[0] == '!');
		webString += neg ? F(" data-ifnot=\"") : F(" data-if=\"");
		webString += (neg ? dep + 1 : dep);
		webString += '"';
	}
	webString += F("><label class=\"lab\"");
	if (forid) {
		webString += F(" for=\"");
		webString += forid;
		webString += '"';
	}
	webString += F("><b>");
	webString += label;
	webString += F("</b>");
	if (hint && *hint) {
		webString += F("<small>");
		webString += hint;
		webString += F("</small>");
	}
	webString += F("</label><div class=\"ctl\">");
}

static void SEnd(void)
{
	webString += F("</div></div>");
}

/* A button that reads one price now (route /fetchprices), with its answer under it. */
static void PriceButton(const char* what, const char* label)
{
	SRow(label, "Reads it again now, whatever the schedule says. Unsaved changes are saved first.", nullptr, nullptr, true);
	webString += F("<button type=\"button\" class=\"btn pf\" data-w=\"");
	webString += what;
	webString += F("\">Get it now</button>");
	SEnd();
	webString += F("<div class=\"blk\"><small id=\"pr_");
	webString += what;
	webString += F("\" style=\"margin:0\"></small></div>");
}

static void RSwitch(const char* label, const char* hint, const char* name, int v, const char* dep = nullptr)
{
	SRow(label, hint, name, dep, true);
	webString += F("<input type=\"hidden\" name=\"");
	webString += name;
	webString += F("\" value=\"0\"><span class=\"sw\"><input type=\"checkbox\" id=\"");
	webString += name;
	webString += F("\" name=\"");
	webString += name;
	webString += F("\" value=\"1\"");
	if (v) webString += F(" checked");
	webString += F("><i></i></span>");
	SEnd();
}

static void RSeg(const char* label, const char* hint, const char* name, int v, const char* on, const char* off, const char* dep = nullptr)
{
	SRow(label, hint, nullptr, dep, true);
	webString += F("<span class=\"seg\" role=\"radiogroup\" aria-label=\"");
	webString += label;
	webString += F("\"><label><input type=\"radio\" name=\"");
	webString += name;
	webString += F("\" value=\"1\"");
	if (v) webString += F(" checked");
	webString += F("><span>");
	webString += on;
	webString += F("</span></label><label><input type=\"radio\" name=\"");
	webString += name;
	webString += F("\" value=\"0\"");
	if (!v) webString += F(" checked");
	webString += F("><span>");
	webString += off;
	webString += F("</span></label></span>");
	SEnd();
}

/* kind: 0 text, 1 monospace (URLs, keys), 2 password, 3 decimal */
static void RText(const char* label, const char* hint, const char* name, const char* val, int maxlen, int kind = 0, const char* dep = nullptr)
{
	SRow(label, hint, name, dep, false);
	webString += F("<input type=\"");
	webString += (kind == 2) ? F("password") : F("text");
	webString += F("\" id=\"");
	webString += name;
	webString += F("\" name=\"");
	webString += name;
	webString += F("\" maxlength=\"");
	webString += String(maxlen);
	webString += F("\" value=\"");
	webString += SEsc(val);
	webString += F("\" autocomplete=\"off\" spellcheck=\"false\"");
	if (kind == 1 || kind == 2) webString += F(" class=\"mono\"");
	if (kind == 3) webString += F(" inputmode=\"decimal\"");
	webString += '>';
	if (kind == 2) webString += F("<button type=\"button\" class=\"btn eye\">Show</button>");
	SEnd();
}

static void RNum(const char* label, const char* hint, const char* name, const String& val, const char* mn, const char* mx, const char* step, const char* unit, const char* dep = nullptr)
{
	SRow(label, hint, name, dep, false);
	webString += F("<input type=\"number\" id=\"");
	webString += name;
	webString += F("\" name=\"");
	webString += name;
	webString += F("\" value=\"");
	webString += val;
	webString += F("\" min=\"");
	webString += mn;
	webString += F("\" max=\"");
	webString += mx;
	webString += F("\" step=\"");
	webString += step;
	webString += F("\">");
	webString += F("<span class=\"u\">");
	if (unit) webString += unit;
	webString += F("</span>");
	SEnd();
}

static void RSelOpen(const char* label, const char* hint, const char* name, const char* dep = nullptr)
{
	SRow(label, hint, name, dep, false);
	webString += F("<select id=\"");
	webString += name;
	webString += F("\" name=\"");
	webString += name;
	webString += F("\">");
}

static void SOpt(int value, const char* text, bool selected)
{
	webString += F("<option value=\"");
	webString += String(value);
	webString += '"';
	if (selected) webString += F(" selected");
	webString += '>';
	webString += text;
	webString += F("</option>");
}

static void RSelClose(void)
{
	webString += F("</select>");
	SEnd();
}

static void RSelNum(const char* label, const char* hint, const char* name, int v, int a, int b, const char* dep = nullptr)
{
	RSelOpen(label, hint, name, dep);
	for (int j = a; j <= b; j++) SOpt(j, String(j).c_str(), j == v);
	RSelClose();
}

/******************************************************************************************************
** SETUP PAGE *****************************************************************************************
*******************************************************************************************************
*/
struct SetupToken { const char* tok; const char* desc; };
static const SetupToken SETUP_TOKENS[] = {
	{ "$0", "Time" }, { "$1", "Inside temperature" }, { "$2", "Outside temperature" }, { "$3", "Optional temperature" },
	{ "$4", "Humidity" }, { "$5", "Sunrise" }, { "$6", "Sunset" }, { "$7", "Pressure" },
	{ "$8", "Day length" }, { "$9", "Day length change" }, { "$A", "Change without sign" }, { "$B", "Shorter or longer" },
	{ "$C", "Minute or minutes" }, { "$D", "Time left today" }, { "$E", "Time until sunrise" }, { "$K", "Air quality 1 to 5" },
	{ "$L", "Air quality in words" }, { "$M", "eCO2" }, { "$N", "TVOC" },
	{ "$W", "Day of month" }, { "$X", "Month" }, { "$Y", "Year" }, { "$Z", "Weekday" },
	{ "$F", "Brent Oil Price" }, { "$G", "Gold Price" } , { "$H", "Electricity Price" },
	{ "$P", "P1 power in kW" }, { "$Q", "P1 monthly peak in kW" }, { "$T", "P1 day or night tariff" }
};

static void SendSetupPage(void)
{
	licensedP1 = LicenseP1Valid();				// the key may have been restored or changed since the start
	if (licensedP1) enableP1 = true;
	char buf[16];

	UiBeginReply();

	/* ---- head, header, navigation ---- */
	webString += F("<!doctype html><html lang=\"en\"><head><meta charset=\"utf-8\">"
		"<meta name=\"viewport\" content=\"width=device-width,initial-scale=1,viewport-fit=cover\">"
		"<meta name=\"color-scheme\" content=\"light dark\">"
		"<link rel=\"icon\" href=\"http://logo.woeper.be/oxo.png\"><title>");
	webString += SEsc(EEP.description);
	webString += F(" setup</title><link rel=\"stylesheet\" href=\"/setup.css?v=");
	webString += uiRev;
	webString += F("\"></head><body><header class=\"top\"><div class=\"brand\"><b>");
	webString += SEsc(EEP.description);
	webString += F("</b><span>Setup for ");
	webString += UI_PRODUCT;
	webString += ' ';
	webString += String(MAJOR_VERSION) + "." + String(MINOR_VERSION) + "." + String(PATCH_VERSION);
	webString += F("</span></div><a class=\"ghost\" href=\"/status\">Status</a>"
		"<a class=\"ghost\" href=\"/\">Menu</a></header><div class=\"shell\">");
	webString += SETUP_NAV;
	if (!enableP1) {								// no P1 meter on this clock: no P1 entry in the navigation
		int a = webString.lastIndexOf("<a href=\"#p1\">");
		int b = (a >= 0) ? webString.indexOf('\n', a) : -1;
		if (b > a) webString.remove(a, b - a + 1);
	}
	webString += F("<form id=\"f\" method=\"post\" action=\"/setup\" autocomplete=\"off\">");

	/* ---- Clock ---- */
	SOpen("clock", "Clock", "The name, language and startup behaviour of this clock.");
	RText("Clock name", "Shown at the top of every page.", "title", EEP.description, 40);
	RSelOpen("Language", "Day and month names on the display.", "language");
	SOpt(1, "English", EEP.language == 1);
	SOpt(3, "French", EEP.language == 3);
	SOpt(2, "Dutch", EEP.language == 2);
	RSelClose();
	RSwitch("Member of the master list", nullptr, "master", EEP.master);
	RSwitch("Dynamic mDNS records", "Applies after a restart.", "usedynamicmdns", EEP.usedynamicmdns);
	RSwitch("Test the display at startup", nullptr, "displaytest", EEP.displaytest);
	RSwitch("Forget Wi-Fi on next restart", "The clock then opens its own setup network so you can choose a new one.", "resetwifi", EEP.resetwifi);
	{
		String lh = String(licensedP1 ? "Licensed, the P1 meter is active. " : enableP1 ? "The P1 meter is active on this clock. " : EEP.license[0] ? "This key is not valid for this clock. " : "Without a key the P1 meter is off. ");
		lh += String("Clock ID: ") + Hostname + ".";
		RText("P1 meter license key", lh.c_str(), "license", EEP.license, 23);
	}
	SClose();

	/* ---- Time & place ---- */
	SOpen("place", "Time & place", "Used to keep the time and to calculate sunrise and sunset.");
	RText("Time server", "NTP server name.", "ntp", EEP.ntpserver, 40, 1);
	RText("Time zone", "Standard time zone string, for example CET-1CEST,M3.5.0,M10.5.0/3.", "tz", EEP.timezone, 40, 1);
	/* In the sketch EEP.longitude holds the north-south value (the true latitude) and EEP.latitude the east-west one,
	   and the sunrise calculation relies on that. The saved settings and backups keep those names, so only the
	   labels are corrected here: the field called "longitude" is shown as Latitude and the other as Longitude. */
	RText("Latitude", "Decimal degrees, north is positive. For example 51.128 in Belgium.", "longitude", String(EEP.longitude, 6).c_str(), 20, 3);
	RText("Longitude", "Decimal degrees, east is positive. For example 2.696 in Belgium.", "latitude", String(EEP.latitude, 6).c_str(), 20, 3);
	SRow("Pick on a map", "Click the map or drag the pin to fill in latitude and longitude. The map needs internet access.", nullptr, nullptr, true);
	webString += F("<button type=\"button\" class=\"btn\" id=\"mapbtn\" aria-expanded=\"false\" aria-controls=\"mapbox\">Show map</button>");
	SEnd();
	/* The search field has no name, so it is never sent to /setup. */
	webString += F("<div id=\"mapbox\" hidden><div class=\"mapq\"><input type=\"text\" id=\"mapq\" placeholder=\"Search a town or address\" "
		"aria-label=\"Search a place\" autocomplete=\"off\"><button type=\"button\" class=\"btn\" id=\"mapgo\">Find</button></div>"
		"<div id=\"map\"></div><div class=\"mapc\" id=\"mapc\" aria-live=\"polite\"></div></div>");
	RSelNum("GMT offset", "Hours.", "gmt", EEP.gmt, 0, 12);
	SClose();

	/* ---- On the display ---- */
	SOpen("show", "On the display", "Choose what the clock cycles through. Where you can set a number of rounds, the item appears once every that many rounds.");
	SGroup("Time and date");
	RSwitch("Time", nullptr, "showtime", EEP.showtime);
	RSwitch("Date before the time", nullptr, "showdate", EEP.showdate);
	RSeg("Date style", nullptr, "datemode", EEP.datemode, "Long", "Short", "showdate");
	RSelNum("Show date every", "rounds", "dateloops", EEP.dateloops, 1, 10, "showdate");
	SGroup("Temperature, humidity and pressure");
	RSwitch("Inside temperature", nullptr, "showtemp", EEP.showtemp);
	RSwitch("Outside temperature", "Also shown on the temperatures page.", "showext", EEP.showext);
	RSwitch("Optional temperature", "Also shown on the temperatures page.", "showopt", EEP.showopt);
	RSwitch("Humidity", nullptr, "showhum", EEP.showhumidity);
	RSelNum("Show humidity every", "rounds", "humcycles", EEP.humidityloops, 1, 10, "showhum");
	RSwitch("Pressure", nullptr, "pressureshow", EEP.pressureshow);
	RSelNum("Show pressure every", "rounds", "pressureloops", EEP.pressureloops, 1, 10, "pressureshow");
	SGroup("Air quality");
	RSwitch("Air quality", nullptr, "showaqi", EEP.showaqi);
	RSeg("Show as", nullptr, "showaqilong", EEP.showaqilong, "Text", "Graph", "showaqi");
	RSeg("Graph font", nullptr, "aqifont", EEP.aqifont, "Standard", "Alternate", "showaqi");
	RSwitch("Fill the graph", nullptr, "showaqifill", EEP.showaqifill, "showaqi");
	RSelNum("Only show from level", "1 is best, 5 is worst.", "aqionlyfrom", EEP.aqionlyfrom, 1, 5, "showaqi");
	RSwitch("eCO2 value", nullptr, "showeco2", EEP.showeco2);
	RSwitch("TVOC value", nullptr, "showtvoc", EEP.showtvoc);
	SGroup("Messages");
	RSwitch("Main slogan", nullptr, "showmainslogan", EEP.showmainslogan);
	RSelNum("Show main slogan every", "rounds", "mainsloganloops", EEP.mainsloganloops, 1, 10, "showmainslogan");
	RSwitch("Secondary slogan", nullptr, "showguestslogan", EEP.showguestslogan);
	RSelNum("Show secondary slogan every", "rounds", "guestsloganloops", EEP.guestsloganloops, 1, 10, "showguestslogan");
	SGroup("Other");
	RSwitch("Boot logo and IP address", "Shown while the clock starts.", "showlogo", EEP.showlogo);
	RSwitch("Solar power", "From your SolarEdge monitor.", "showsunpower", EEP.showsunpower);
	if (enableP1) RSwitch("Power usage", "Current power from the HomeWizard P1 meter.", "showp1", EEP.showp1);
	if (enableP1) RSwitch("Monthly power peak", "Peak of this month from the HomeWizard P1 meter.", "showp1peak", EEP.showp1peak);
	RSwitch("Brent oil price", nullptr, "showstock", EEP.showstock);
	RSwitch("Gold price", nullptr, "showgold", EEP.showgold);
	RSwitch("Electricity price", nullptr, "showelectricity", EEP.showelectricity);
	RSwitch("Wi-Fi signal", nullptr, "showifi", wifisignal);
	SClose();

	/* ---- Display animation ---- */
	SOpen("look", "Display animation", "How the display draws items and how long each one stays.");
	RSelOpen("Animation in", nullptr, "scrollmodein");
	for (int t = 0; t < SCROLLMODES; t++) SOpt(t, scroll[t].desc, t == EEP.scrollmodein);
	RSelClose();
	RSelOpen("Animation out", nullptr, "scrollmodeout");
	for (int t = 0; t < SCROLLMODES; t++) SOpt(t, scroll[t].desc, t == EEP.scrollmodeout);
	RSelClose();
	RSelOpen("Font", nullptr, "font");
	SOpt(1, "Default", EEP.font == 1);
	SOpt(2, "Extended", EEP.font == 2);
	SOpt(3, "Modified", EEP.font == 3);
	SOpt(4, "Segments", EEP.font == 4);
	RSelClose();
	RSelNum("Bright level", "0 is dimmest, 9 is brightest.", "lumhigh", EEP.lumhigh, 0, 9);
	RSelNum("Dim level", "0 is dimmest, 9 is brightest.", "lumlow", EEP.lumlow, 0, 9);
	RSeg("Main page shows", "The display emulation, or just the big temperature.", "showemu", EEP.showemu, "Display", "Temperature");
	RSeg("Display on the web page", "Colour of the display shown on the main page.", "ledblue", EEP.ledblue, "Blue", "Red");
	RNum("Time stays for", "0 to 8000.", "lookdelaytime", String(EEP.lookdelaytime), "0", "8000", "1", "ms");
	RNum("Other items stay for", "0 to 5000.", "lookdelayother", String(EEP.lookdelayother), "0", "5000", "1", "ms");
	RNum("Pause between items", "0 to 1000.", "hidedelay", String(EEP.hidedelay), "0", "1000", "1", "ms");
	RNum("Animation speed", "0 to 99.", "runspeed", String(EEP.runspeed), "0", "99", "1", "");
	RNum("Long text scroll speed", "0 to 99.", "scrollspeed", String(EEP.scrollspeed), "0", "99", "1", "");
	SClose();

	/* ---- Brightness schedule ---- */
	SOpen("sched", "Brightness schedule", "Pick bright, dim or off for each hour of the day.");
	RSwitch("Follow sunrise and sunset", "Use sunrise and sunset to switch between bright and dim.", "usesunstatus", EEP.usesunstatus);
	webString += F("<div class=\"legend\"><span><i class=\"dot h2\"></i>Bright</span><span><i class=\"dot h1\"></i>Dim</span><span><i class=\"dot h0\"></i>Off</span><span class=\"gap\"></span>"
		"<button type=\"button\" class=\"btn\" data-p=\"bright\">Bright all day</button>"
		"<button type=\"button\" class=\"btn\" data-p=\"dim\">Dim 22:00 to 06:00</button>"
		"<button type=\"button\" class=\"btn\" data-p=\"off\">Off 00:00 to 06:00</button></div>"
		"<div class=\"day\">");
	for (int h = 0; h < 24; h++) {
		webString += F("<div class=\"hr\">");
		for (int lv = 2; lv >= 0; lv--) {
			webString += F("<label><input type=\"radio\" name=\"H");
			webString += String(h);
			webString += F("\" value=\"");
			webString += String(lv);
			webString += '"';
			if (EEP.brightness[h] == lv) webString += F(" checked");
			webString += F(" aria-label=\"");
			sprintf(buf, "%02d:00 ", h);
			webString += buf;
			webString += (lv == 2) ? F("bright") : (lv == 1) ? F("dim") : F("off");
			webString += F("\"><span class=\"dot h");
			webString += String(lv);
			webString += F("\"></span></label>");
		}
		sprintf(buf, "%02d", h);
		webString += F("<em>");
		webString += buf;
		webString += F("</em></div>");
	}
	webString += F("</div>");
	SClose();

	/* ---- Slogans ---- */
	SOpen("slogan", "Slogans", "Text that scrolls across the display.");
	webString += F("<div class=\"blk\"><b>Placeholders</b>"
		"<small>Tap a placeholder to insert it where the cursor is, in the slogan you last clicked. The clock fills in the live value. Both slogans accept them.</small><div class=\"chips\">");
	for (unsigned i = 0; i < sizeof(SETUP_TOKENS) / sizeof(SETUP_TOKENS[0]); i++) {
		if (!enableP1 && (SETUP_TOKENS[i].tok[1] == 'P' || SETUP_TOKENS[i].tok[1] == 'Q' || SETUP_TOKENS[i].tok[1] == 'T')) continue;	// the P1 tags
		webString += F("<button type=\"button\" class=\"chip\" data-t=\"");
		webString += SETUP_TOKENS[i].tok;
		webString += F("\"><b>");
		webString += SETUP_TOKENS[i].tok;
		webString += F("</b>");
		webString += SETUP_TOKENS[i].desc;
		webString += F("</button>");
	}
	webString += F("</div></div>"
		"<div class=\"blk\"><label for=\"mainslogan\"><b>Main slogan</b></label>"
		"<textarea id=\"mainslogan\" name=\"mainslogan\" maxlength=\"255\" rows=\"3\" style=\"margin-top:10px\">");
	webString += SEsc(EEP.mainslogan);
	webString += F("</textarea><div class=\"cc\" id=\"mscnt\"></div></div>"
		"<div class=\"blk\"><label for=\"guestslogan\"><b>Secondary slogan</b></label>"
		"<small>Shown after the main slogan, as often as you set above.</small>"
		"<textarea id=\"guestslogan\" name=\"guestslogan\" maxlength=\"255\" rows=\"3\" style=\"margin-top:10px\">");
	webString += SEsc(EEP.guestslogan);
	webString += F("</textarea><div class=\"cc\" id=\"gscnt\"></div></div>");
	SClose();

	/* ---- Other sensors ---- */
	SOpen("sensors", "Other sensors", "Where temperature, pressure, air quality and solar data come from. The sensor inside this clock is detected on its own.");
	SGroup("Corrections for the inside sensor");
	RNum("Temperature", "Added to the reading. Use a negative number to subtract.", "tmpcor", String(EEP.cortmp, 1), "-20", "20", "0.1", "\xC2\xB0""C");
	RNum("Humidity", "Added to the reading.", "humcor", String(EEP.corhum, 1), "-50", "50", "0.1", "%");
	SGroup("JSON relay server");
	RText("Relay address", "Full address, for example http://192.168.1.14:1060/json. Used by the outside and the optional temperature when they are read through the relay.", "relayurl", EEP.relayurl, 40, 1);
	SGroup("Outside temperature");
	RSwitch("Search for the sensor automatically", nullptr, "autosearchext", EEP.autosearchext);
	RText("Sensor address", "Name or IP address.", "exturl", EEP.exturl, 40, 1, "!autosearchext");
	RNum("Port", nullptr, "extport", String(EEP.extport), "0", "65535", "1", "", "!autosearchext");
	RSwitch("Read it through the JSON relay server", "Instead of asking the sensor itself. The clock looks up the sensor's name, found by the automatic search or typed as Sensor address, in the relay's list.", "userelay", EEP.userelay);
	SGroup("Optional temperature");
	RText("Title", "Shown on the temperatures page instead of \"Optional\". Leave empty to keep \"Optional\".", "opttitle", EEP.opttitle, 20);
	RText("Sensor address", "Name or IP address.", "opturl", EEP.opturl, 40, 1);
	RNum("Port", nullptr, "optport", String(EEP.optport), "0", "65535", "1", "");
	RSwitch("Read it through the JSON relay server", "Instead of asking the sensor itself, by the sensor name below.", "useoptrelay", EEP.useoptrelay);
	RText("Sensor name on the relay", "The sensor's name in the relay list, for example eSENSOR32_A23A9C (with or without .local).", "optname", EEP.optname, 40, 1, "useoptrelay");
	SGroup("Air quality (eAir)");
	RSwitch("Search for the sensor automatically", nullptr, "autosearchair", EEP.autosearchair);
	RText("Sensor address", "Name or IP address.", "airurl", EEP.airurl, 40, 1, "!autosearchair");
	RNum("Port", nullptr, "airport", String(EEP.airport), "0", "65535", "1", "", "!autosearchair");
	RSwitch("Read it through the JSON relay server", "Instead of asking the sensor itself, by the sensor name below.", "useairrelay", EEP.useairrelay);
	RText("Sensor name on the relay", "The sensor's name in the relay list, for example eAIR_E4D5E (with or without .local).", "airname", EEP.airname, 40, 1, "useairrelay");
	SGroup("Solar power (SolarEdge)");
	RSwitch("Search for the monitor automatically", nullptr, "autosearchsun", EEP.autosearchsun);
	RText("Monitor address", "Name or IP address.", "sunurl", EEP.sunurl, 40, 1, "!autosearchsun");
	RNum("Port", nullptr, "sunport", String(EEP.sunport), "0", "65535", "1", "", "!autosearchsun");
	SGroup("Pressure");
	webString += F("<div class=\"blk\"><span class=\"pill");
	webString += PSpresent ? F(" ok\">Pressure sensor found") : F("\">No pressure sensor detected");
	webString += F("</span></div>");
	if (!PSpresent) {
		RSelOpen("Get pressure from", nullptr, "pressuremode");
		SOpt(2, "Another eClock", EEP.pressuremode == 2);
		SOpt(3, "A web request", EEP.pressuremode == 3);
		RSelClose();
		RText("Other eClock", "IP address or .local name.", "pressureurl", EEP.pressureurl, 40, 1);
	}
	RSeg("Show", nullptr, "pressurereference", EEP.pressurereference, "Local", "Sea level");
	RSelOpen("Nearest city", "Used to correct pressure to sea level.", "pressurelocation");
	for (int ofs = 0; ofs < PLACESCOUNT; ofs++) SOpt(PLACE[ofs].sequence, PLACE[ofs].city, EEP.pressurelocation == PLACE[ofs].sequence);
	RSelClose();
	SClose();

	/* ---- Prices ---- */
	SOpen("prices", "Prices", "Only Oil and Gold prices come from a price service that needs an API key.");
	SGroup("Brent oil");
	webString += F("<div class=\"blk\"><small style=\"margin:0\">Get a key at <a href=\"https://www.oilpriceapi.com/auth/signup\" target=\"_blank\" rel=\"noopener\">oilpriceapi.com</a>.</small></div>");
	RText("API key", nullptr, "stockapikey", EEP.stockapikey, 65, 2);
	RSwitch("Use an external source", nullptr, "getstockexternal", EEP.getstockexternal);
	RText("Source address", nullptr, "stockurl", EEP.stockurl, 40, 1, "getstockexternal");
	RNum("Source port", nullptr, "stockport", String(EEP.stockport), "0", "65535", "1", "", "getstockexternal");
	PriceButton("stock", "Get the Brent oil price");
	SGroup("Gold");
	webString += F("<div class=\"blk\"><small style=\"margin:0\">Get a key at <a href=\"https://goldprice.dev/\" target=\"_blank\" rel=\"noopener\">goldprice.dev</a>.</small></div>");
	RText("API key", nullptr, "goldapikey", EEP.goldapikey, 65, 2);
	RSwitch("Use an external source", nullptr, "getgoldexternal", EEP.getgoldexternal);
	RText("Source address", nullptr, "goldurl", EEP.goldurl, 40, 1, "getgoldexternal");
	RNum("Source port", nullptr, "goldport", String(EEP.goldport), "0", "65535", "1", "", "getgoldexternal");
	PriceButton("gold", "Get the gold price");
	SGroup("Electricity");
	webString += F("<div class=\"blk\"><small style=\"margin:0\">Get info at <a href=\"https://smartprice.be/\" target=\"_blank\" rel=\"noopener\">smartprice.be</a>.</small></div>");
	RSwitch("Use an external source", nullptr, "getelecexternal", EEP.getelecexternal);
	RText("Source address", nullptr, "elecurl", EEP.elecurl, 40, 1, "getelecexternal");
	RNum("Source port", nullptr, "elecport", String(EEP.elecport), "0", "65535", "1", "", "getelecexternal");
	PriceButton("elec", "Get the electricity price");
	SClose();

	if (enableP1) {
	/* ---- P1 meter ---- */
	SOpen("p1", "P1 meter", "Reads a HomeWizard P1 meter on your network and can save its values to SQL. Switch on its Local API in the HomeWizard Energy app first.");
	RText("Meter address", "IP address or name of the P1 meter, for example 192.168.1.50.", "p1url", EEP.p1url, 40, 1);
	RSwitch("Use API v2", "Needs firmware 6.00 or newer, HTTPS and a token. Off uses API v1 over plain HTTP.", "p1v2", EEP.p1v2);
	RText("API v2 token", "Press Get a token below to fetch it from the meter.", "p1token", EEP.p1token, 64, 2, "p1v2");
	SRow("Get a token", "Choose a user name and press Get a token, then press the button on the P1 meter briefly, less than 2 seconds. Holding it longer resets the meter. It keeps trying until the meter hands out a token.", "p1user", nullptr, false);
	webString += F("<input type=\"text\" id=\"p1user\" maxlength=\"30\" value=\"eclock\" autocomplete=\"off\" style=\"width:9em;min-width:0;flex:none\"> <button type=\"button\" class=\"btn\" id=\"p1tk\" style=\"white-space:nowrap;flex:none\">Get a token</button> <button type=\"button\" class=\"btn\" id=\"p1tkstop\" style=\"display:none;white-space:nowrap;flex:none\">Stop</button>");
	SEnd();
	webString += F("<div class=\"blk\"><small id=\"p1tkmsg\" style=\"margin:0\"></small></div>");
	PriceButton("p1", "Read the P1 meter");
	SGroup("Month peak (capacity tariff)");
	webString += F("<div class=\"blk\"><small style=\"margin:0\">The highest quarter hour of each month, kept in the clock. <a href=\"/peak\">Open the month peak page</a> to see it, add earlier months or import them from the Fluvius CSV file.</small></div>");
	RNum("Capacity tariff", "Euro per kW per year, without VAT. See your energy supplier or the Fluvius tariffs.", "caprate", String(EEP.caprate, 2), "0", "500", "0.01", "euro/kW/year");
	RNum("VAT", "Added on the capacity tariff, 6% for homes.", "capvat", String(EEP.capvat, 1), "0", "30", "0.1", "%");
	RSelOpen("Yearly bill starts in", "The month your yearly bill period starts, see your invoice. The month peak page counts the billing year from this month.", "capmonth");
	{
		static const char* bm[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
		for (int j = 1; j <= 12; j++) SOpt(j, bm[j - 1], j == EEP.capmonth);
	}
	RSelClose();
	{
		/* add or correct one month and import the Fluvius CSV: they send to /peakset and /peakimport by themselves, they are not settings */
		static const char* mn[12] = { "January", "February", "March", "April", "May", "June", "July", "August", "September", "October", "November", "December" };
		int cy = year(now()), cm = month(now());
		webString += F("<div class=\"blk\"><b>Add or correct a month</b><br><small style=\"margin:0\">Type an earlier month, for example from your invoices. A month that is already there is replaced.</small><br>"
			"<select id=\"pkmo\" aria-label=\"Month\">");
		for (int i = 0; i < 12; i++) webString += "<option value=\"" + String(i + 1) + "\"" + (i + 1 == cm ? " selected" : "") + ">" + mn[i] + "</option>";
		webString += F("</select> <select id=\"pky\" aria-label=\"Year\">");
		for (int y = cy; y >= cy - 6; y--) webString += "<option value=\"" + String(y) + "\">" + String(y) + "</option>";
		webString += F("</select> <input type=\"number\" id=\"pkkw\" min=\"0\" max=\"100\" step=\"0.01\" placeholder=\"kW\" aria-label=\"Month peak in kW\" style=\"width:7em;min-width:0;flex:none\"> "
			"<button type=\"button\" class=\"btn\" id=\"pksv\">Save the month</button></div>"
			"<div class=\"blk\"><b>Import a CSV file</b><br><small style=\"margin:0\">The file &quot;Historiek piekvermogen elektriciteit&quot; from the Fluvius site (My Digital Meter). Months in the file replace the months that are already here.</small><br>"
			"<input type=\"file\" id=\"pkf\" accept=\".csv,text/csv\"> <small id=\"pkr\" style=\"margin:0\"></small></div>"
			"<script>(function(){function $(i){return document.getElementById(i)}function say(t){$('pkr').textContent=t}"
			"function post(u,b,done){fetch(u,{method:'POST',headers:{'Content-Type':'application/x-www-form-urlencoded'},body:b}).then(function(r){return r.text()}).then(done).catch(function(){say('Failed.')})}"
			"$('pksv').onclick=function(){var v=$('pkkw').value;if(v===''){say('Type the peak in kW.');return}"
			"post('/peakset','ajax=1&mo='+$('pkmo').value+'&y='+$('pky').value+'&kw='+encodeURIComponent(v),function(){say('Saved '+$('pkmo').selectedOptions[0].text+' '+$('pky').value+'.')})};"
			"$('pkf').onchange=function(){var fl=this.files[0];if(!fl)return;var rd=new FileReader();rd.onload=function(){var out=[];"
			"String(rd.result).split(/\\r?\\n/).forEach(function(l){var c=l.split(';');if(c.length<10)return;var m=c[0].match(/^(\\d\\d)-(\\d\\d)-(\\d{4})$/);if(!m||c[7].indexOf('Piek')<0)return;"
			"var v=parseFloat(c[8].replace(',','.'));if(isNaN(v))return;if(c[9].trim().toLowerCase()=='w')v/=1000;out.push(m[3]+m[2]+'='+v.toFixed(3))});"
			"if(!out.length){say('No monthly peaks found in this file.');return}"
			"post('/peakimport','d='+encodeURIComponent(out.join(',')),function(n){say(n+' months imported.')})};rd.readAsText(fl)}})();</script>");
	}
	SGroup("Save to SQL");
	webString += F("<div class=\"blk\"><small style=\"margin:0\">Saved on a schedule, whatever the clock displays. It uses the server, user and password of SQL logging.</small></div>");
	RSwitch("Save the P1 values to SQL", "Power, voltage, current and monthly peak.", "p1sql", EEP.p1sql);
	RText("Table", "Columns: time, active_power_w, active_voltage_l1_v, active_current_a, montly_power_peak_w.", "p1sqltable", EEP.p1sqltable, 40, 1, "p1sql");
	RNum("Save every", "Counted from midnight, for example 15 gives :00, :15, :30 and :45.", "p1sqlfreq", String(EEP.p1sqlfreq), "1", "1440", "1", "minutes", "p1sql");
	PriceButton("p1sql", "Save the P1 values now");
	SClose();
	}

	/* ---- SQL logging ---- */
	SOpen("sql", "SQL logging", "Send readings to an SQL server.");
	RSwitch("Write readings to SQL", nullptr, "sqlactive", EEP.sqlactive);
	RText("Server", nullptr, "sqlserver", EEP.sqlserver, 40, 1, "sqlactive");
	RText("Table", nullptr, "sqltable", EEP.sqltable, 40, 1, "sqlactive");
	RText("User", nullptr, "sqluser", EEP.sqluser, 40, 1, "sqlactive");
	RText("Password", nullptr, "sqlpswd", EEP.sqlpswd, 40, 2, "sqlactive");
	RSwitch("Track minimum and maximum over 24 hours", nullptr, "minmaxenable", EEP.minmaxenable, "sqlactive");
	RSwitch("Save minimum and maximum to SQL", nullptr, "saveminmaxsql", EEP.saveminmaxsql, "sqlactive");
	RText("Minimum and maximum table", nullptr, "sqltableM", EEP.sqltableM, 40, 1, "sqlactive");
	RSwitch("Store pressure", nullptr, "pressuresql", EEP.pressuresql, "sqlactive");
	RSwitch("Store Wi-Fi signal", nullptr, "wifitosql", EEP.wifitosql, "sqlactive");
	SGroup("Prices table");
	webString += F("<div class=\"blk\"><small style=\"margin:0\">Uses the server, user and password above, also when the readings are not written to SQL.</small></div>");
	RSwitch("Save the prices to SQL", "A row with the time and the prices that are read: oil (Brent, USD), gold (EUR per gram) and power (EUR per kWh).", "pricesql", EEP.pricesql);
	RText("Table", "Columns: time, oil, gold, power. A price that is not read yet is saved as NULL.", "pricesqltable", EEP.pricesqltable, 40, 1, "pricesql");
	RSwitch("Column oil", nullptr, "pricesqloil", EEP.pricesqloil, "pricesql");
	RSwitch("Column gold", nullptr, "pricesqlgold", EEP.pricesqlgold, "pricesql");
	RSwitch("Column power", nullptr, "pricesqlpower", EEP.pricesqlpower, "pricesql");
	RNum("Save every", "The prices are read every 30 minutes, so 30 is the useful minimum. Counted from midnight, plus 2 minutes.", "pricesqlfreq", String(EEP.pricesqlfreq), "5", "1440", "1", "minutes", "pricesql");
	PriceButton("pricesql", "Save the prices now");
	SClose();

	/* ---- Notifications (Pushover) ---- */
	SOpen("push", "Notifications", "Sends a message to your phone with Pushover when something needs attention. Create an account and an application at pushover.net, then enter the two keys here.");
	RText("User key", "Shown on the Pushover home page.", "pushuser", EEP.pushuser, 30, 2);
	RText("Device name", "Optional. Leave empty to reach all your devices.", "pushdevice", EEP.pushdevice, 30, 1);
	SGroup("Temperature alarm");
	RText("Application token", "From an application you created at pushover.net/apps, for example one named after the clock.", "pushtoken", EEP.pushtoken, 30, 2);
	PriceButton("push", "Send a test message");
	RSwitch("Alarm on the inside temperature", "A message when it goes out of range, and another when it is back.", "pushtemp", EEP.pushtemp);
	RNum("Alarm above", nullptr, "pushtmax", String(EEP.pushtmax, 1), "-40", "80", "0.5", "&deg;C", "pushtemp");
	RNum("Alarm below", nullptr, "pushtmin", String(EEP.pushtmin, 1), "-40", "80", "0.5", "&deg;C", "pushtemp");
	RNum("Repeat every", "While it stays out of range. 0 sends the message once.", "pushrepeat", String(EEP.pushrepeat), "0", "1440", "1", "minutes", "pushtemp");
	if (enableP1) {
		SGroup("P1 meter peak alarm");
		RText("Application token", "A separate application, so the alarm has its own name and sound in Pushover.", "pushtoken2", EEP.pushtoken2, 30, 2);
		PriceButton("push2", "Send a test message");
		RSwitch("Alarm on a dangerous peak", "A message when the current quarter hour is heading for a new month peak, so you can switch something off in time. Once per quarter hour.", "pushp1", EEP.pushp1);
		RNum("Alarm above", "0 uses the peak of this month, at least 2.5 kW.", "pushp1limit", String(EEP.pushp1limit), "0", "20000", "50", "W", "pushp1");
		RNum("Read the meter every", "Faster reading warns earlier. 60 reads once a minute. Each reading takes about a second, longer with API v2.", "pushp1poll", String(EEP.pushp1poll), "10", "60", "5", "seconds", "pushp1");
		RNum("Wait after the start of a quarter hour", "The projection is unreliable right after the start, so the alarm waits this long.", "pushp1wait", String(EEP.pushp1wait), "30", "600", "10", "seconds", "pushp1");
		RNum("Warn again when it climbs by", "A second message when the projection rises this much above the last warning in the same quarter hour. 0 sends one message only.", "pushp1step", String(EEP.pushp1step), "0", "5000", "100", "W", "pushp1");
	}
	SClose();

	/* ---- Cloud backup ---- */
	SOpen("backup", "Cloud backup", "Keep a copy of your settings on an FTP server.");
	RText("Server", nullptr, "ftpserver", EEP.ftpserver, 40, 1);
	RText("User", nullptr, "ftpuser", EEP.ftpuser, 40, 1);
	RText("Password", nullptr, "ftppswd", EEP.ftppswd, 40, 2);
	SRow("Back up and restore", "Local file or cloud copy.", nullptr, nullptr, false);
	webString += F("<a class=\"btn\" href=\"/maintenance\">Open backup page</a>");
	SEnd();
	SClose();

	/* ---- Info page ---- */
	SOpen("infopage", "Info page", "What the temperature page on this clock shows, and in which colours.");
	RSwitch("Sunrise and sunset times", nullptr, "showsuntime", EEP.showsuntime);
	RSwitch("Pressure", nullptr, "addpressure", EEP.addpressure);
	RSwitch("Times of the minimum and maximum", nullptr, "showtimeinhtml", EEP.showtimeinhtml);
	RSeg("Minimum and maximum", "Only used while 24 hour tracking is off. With tracking on, both are shown.", "showabsminmax", EEP.showabsminmax, "All time", "Today", "!minmaxenable");
	webString += F("<div class=\"pal\">");
	static const char* const PAL[6] = { "", "Sunrise, sunset, pressure", "Temperature now", "Minimum", "Maximum", "Humidity, other sensors" };
	for (int c = 1; c < 6; c++) {
		webString += F("<label><input type=\"color\" name=\"hcolor");
		webString += String(c);
		webString += F("\" value=\"");
		webString += SEsc(EEP.htmlcolors[c]);
		webString += F("\"><span>");
		webString += PAL[c];
		webString += F("</span></label>");
	}
	webString += F("</div>");
	SClose();

	/* ---- Updates & restart ---- */
	SOpen("system", "Updates & restart", nullptr);
	RSwitch("Install firmware updates automatically", nullptr, "updateenable", EEP.updateenable);
	RSwitch("Check for an update on the next cycle", "One time only.", "updateforced", EEP.updateforced);
	SRow("Restart the clock", "Unsaved changes are saved first.", nullptr, nullptr, true);
	webString += F("<button type=\"button\" class=\"btn\" id=\"restart\">Restart</button>");
	SEnd();
	webString += F("<p class=\"foot\">Firmware ");
	webString += String(MAJOR_VERSION) + "." + String(MINOR_VERSION) + "." + String(PATCH_VERSION);
	webString += F(", built ");
	webString += compile_date;
	webString += F("</p>");
	SClose();

	webString += F("</form></div>");
	webString += SETUP_TAIL;
	webString += F("<script src=\"/setup.js?v=");
	webString += uiRev;
	webString += F("\"></script></body></html>");
	SFlush(true);
	server.sendContent("");
}

/******************************************************************************************************
** STATIC FILES (cached by the browser) ***************************************************************
*******************************************************************************************************
* Call once in setup(), after the web server is created. Registers /ui.css, /ui.js, /setup.css,
* /setup.js and /favicon.ico, and computes the ?v= token from the content so a changed style is never
* served stale.
*/
static void UiRegisterAssets(void)
{
	uint32_t crc = 0;
	crc = esp_crc32_le(crc, (const uint8_t*)UI_BASE_CSS, strlen(UI_BASE_CSS));
	crc = esp_crc32_le(crc, (const uint8_t*)UI_PAGE_CSS, strlen(UI_PAGE_CSS));
	crc = esp_crc32_le(crc, (const uint8_t*)UI_JS, strlen(UI_JS));
	crc = esp_crc32_le(crc, (const uint8_t*)SETUP_CSS, strlen(SETUP_CSS));
	crc = esp_crc32_le(crc, (const uint8_t*)SETUP_JS, strlen(SETUP_JS));
	snprintf(uiRev, sizeof(uiRev), "%08lx", (unsigned long)crc);

	server.on("/ui.css", HTTP_GET, []() { UiSendStatic("text/css", UI_BASE_CSS, UI_PAGE_CSS); });
	server.on("/ui.js", HTTP_GET, []() { UiSendStatic("application/javascript", UI_JS); });
	server.on("/setup.css", HTTP_GET, []() { UiSendStatic("text/css", UI_BASE_CSS, SETUP_CSS); });
	server.on("/setup.js", HTTP_GET, []() { UiSendStatic("application/javascript", SETUP_JS); });
	server.on("/favicon.ico", HTTP_GET, []() {
		UiNoDelay();
		server.sendHeader(F("Cache-Control"), F("public, max-age=604800"));
		server.send(204);
	});
}

#endif
