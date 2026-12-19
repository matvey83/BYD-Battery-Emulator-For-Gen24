#include "cellmonitor_html.h"
#include <Arduino.h>
#include "../../battery/BATTERIES.h"
#include "../../datalayer/datalayer.h"
#include "../../lib/ESP32Async-ESPAsyncWebServer/src/ESPAsyncWebServer.h"
#include "index_html.h"

namespace {

// One pack is rendered per request, selected by the tab strip, the way the More Battery Info page
// works. The markup and the script below are therefore written once instead of once per battery.
const DATALAYER_BATTERY_TYPE& battery_data(unsigned index) {
  if (index == 1) {
    return datalayer.battery2;
  }
  if (index == 2) {
    return datalayer.battery3;
  }
  return datalayer.battery;
}

// Battery 1 always has a panel, so the page still explains itself before a battery type is picked.
bool battery_present(unsigned index) {
  if (index == 1) {
    return battery2 != nullptr;
  }
  if (index == 2) {
    return battery3 != nullptr;
  }
  return true;
}

// Appending through a stack buffer keeps the per-cell String temporaries (and their allocations)
// out of the loop that runs once for every cell in the pack.
void append_uint(String& out, unsigned value, const char* suffix) {
  char buffer[64];
  snprintf(buffer, sizeof(buffer), "%u%s", value, suffix);
  out += buffer;
}

/* Everything the page draws from, as JSON: d = cell millivolts, b = per cell balancing flags (a cell
   not read yet is 0 in both, so every cell keeps its place), n = cells configured, l and h = the min and max cell voltage the BMS reports (0 = not reported), a = the pack
   reports balancing active, p = the pack reports balancing pending. A BMS can flag cells for
   balancing long before it actually bleeds them; while the aggregate status reports that waiting state, the page labels the
   flagged bars as pending instead. m = bricks per module, left out unless the battery integration
   knows the grouping (see module_grouping.h). i = balancing inferred from a long rest (see BalancingInference),
   only for batteries that run the detector: phase, seconds in it, verdict, inconclusive reason,
   verdict is from the rest going on now (1/0), seconds measured, spread at start and end (mV),
   change of the high cells and of the median (0.1 mV), and the three fastest falling cells, and the highest cell voltage detection needs (mV).
   The same text goes into the page and answers its polls. */
void append_cell_json(String& out, const DATALAYER_BATTERY_TYPE& pack) {
  const uint8_t cells = pack.info.number_of_cells;
  // A pack can report its cell count late (Tesla after its first scan, which can take minutes). Until
  // then the cells received so far are drawn: up to the last one that has a voltage.
  unsigned shown = cells;
  if (shown == 0) {
    shown = MAX_AMOUNT_CELLS;
    while (shown > 0 && pack.status.cell_voltages_mV[shown - 1] == 0) {
      shown--;
    }
  }
  const char* separator = "";
  out += "{\"d\":[";
  for (unsigned i = 0u; i < shown; i++) {
    out += separator;
    append_uint(out, pack.status.cell_voltages_mV[i], "");
    separator = ",";
  }
  out += "],\"b\":[";
  separator = "";
  for (unsigned i = 0u; i < shown; i++) {
    out += separator;
    out += (pack.status.cell_voltages_mV[i] != 0 && pack.status.cell_balancing_status.get(i)) ? "1" : "0";
    separator = ",";
  }
  out += "],\"n\":";
  append_uint(out, cells, ",\"l\":");
  append_uint(out, pack.status.cell_min_voltage_mV, ",\"h\":");
  append_uint(out, pack.status.cell_max_voltage_mV, ",\"a\":");
  out += (pack.status.balancing_status == BALANCING_STATUS_ACTIVE) ? "1" : "0";
  out += ",\"p\":";
  out += (pack.status.balancing_status == BALANCING_STATUS_BLOCKED) ? "1" : "0";
  if (pack.info.module_grouping.known()) {
    out += ",\"m\":";
    pack.info.module_grouping.append_json(out);
  }
  const BalancingInference& r = pack.status.balancing_inference;
  if (r.phase != BalancingRestPhase::Unavailable) {
    char buffer[120];
    snprintf(buffer, sizeof(buffer), ",\"i\":[%u,%lu,%u,%u,%u,%lu,%u,%u,%d,%d,%u,%u,%u,%u]", (unsigned)r.phase,
             (unsigned long)r.phase_s, (unsigned)r.verdict, (unsigned)r.reason, r.verdict_current ? 1u : 0u,
             (unsigned long)r.window_s, r.spread_start_mV, r.spread_end_mV, r.high_dV_dmV, r.median_dV_dmV,
             r.fastest[0], r.fastest[1], r.fastest[2], r.min_max_cell_mV);
    out += buffer;
  }
  out += "}";
}

// Page chrome. The More Battery Info link carries location.search along, so the pack selected here
// stays selected there; the browser assembles it, nothing is built on the ESP.
const char page_head[] = INDEX_HTML_SUBPAGE_STYLE
    R"html(.container{display:grid;grid-template-columns:repeat(auto-fill,minmax(110px,1fr))}
.cell{padding:4px;border:1px solid #fff;text-align:center}
.lv{color:red}
#graph{display:flex;align-items:flex-end;height:200px;border:1px solid #ccc;cursor:pointer;touch-action:pan-y}
.bar{flex:1;border:1px solid #fff}
.row{display:flex;flex-wrap:wrap;align-items:center;justify-content:flex-end;gap:6px;margin:10px 0}
#val,.lgd{font-weight:700}
.lgd{padding:2px 8px;border:1px solid transparent;border-radius:4px}
#graph.grouped{align-items:stretch;height:auto;overflow-x:auto;padding:0 4px 6px}
#graph.grouped .gap{flex:0 0 6px;border:none}
.mod{display:flex;flex-direction:column;min-width:0;container-type:inline-size}
.modbars{display:flex;align-items:flex-end;height:200px;width:100%}
#graph.grouped .bar{flex:1 1 0;min-width:2px;box-sizing:border-box}
.bracket{margin-top:4px;height:8px;border:2px solid #8ecae6;border-top:none;border-radius:0 0 2px 2px;box-sizing:border-box}
.mlbl{text-align:center;font-size:12px;font-size:clamp(9px,2.2cqi,12px);font-weight:700;color:#8ecae6;line-height:15px;margin:2px 0 0;white-space:nowrap;overflow:hidden}
.mdelta{display:block;font-size:10px;font-size:clamp(8px,1.8cqi,10px);font-weight:700;color:#c5c5c5;line-height:13px;margin:0 0 2px;white-space:nowrap;overflow:hidden}
.mod.yellow .mlbl,.mod.yellow .mdelta{color:#e8c547}
.mod.red .mlbl,.mod.red .mdelta{color:#ff7a7a}
.mod.yellow .bracket{border-color:#c4a63a}
.mod.red .bracket{border-color:#c45c5c}
#bal{margin:-4px 0 10px;font-size:.9em;color:#ccc}
</style>)html" INDEX_HTML_NAV_START
    R"html(<button onclick="location.href='/advanced'+location.search">More Battery Info</button>)html" INDEX_HTML_NAV_END
    R"html(
)html";

// Voltage summary, selected cell's value, graph and legend come first, the cell table below them.
// The value readout has a line of its own above the graph: a finger sliding along the bars covers
// what is below it, not what is above, and a readout whose length changes from cell to cell would
// rewrap a row it shared with the badges, bouncing the table up and down on a phone. The legend
// badges keep their right aligned row under the graph and wrap only on a screen too narrow for them.
// The middle badge is filled in by the script: balancing or pending bars, or a pack that reports
// balancing without per cell flags. On a battery that reports none and runs the rest detector
// (Tesla), the badge shows the detector's verdict instead and the line under the legend the numbers
// behind it; that line stays hidden on the others.
const char panel[] =
    "<div class='battery-panel'><div id='volt'></div><div id='val'>Value: ...</div><div id='graph'></div>"
    "<div class='row'><span class='lgd' style='background:blue'>Idle</span>"
    "<span id='lgd' class='lgd' style='color:#000' hidden></span>"
    // Outlined rather than filled, the way a min/max bar is marked in the graph.
    "<span class='lgd' style='border-color:red'>Min/Max</span></div><div id='bal' hidden></div>"
    "<div id='cells' class='container'></div></div>";

// U = where to poll, J = the data at the time the page was sent (see append_cell_json).
//
// A cell is selected rather than hovered, so one code path serves mouse, pen and touch. The
// selection lights up the bar and the table cell and prints the cell number and voltage above the
// graph, and it stays until another cell is picked, because a finger has no hover to end. It also
// survives the refresh: every 20 s (1 s while cells are still arriving) the page fetches fresh data and redraws in place, instead of
// reloading and forgetting the selection. A hidden tab does not poll; it catches up when shown
// again. A failed poll dims the panel, so old values are not taken for fresh ones, and retries.
//
// In the graph the whole column counts, not just the bar, so a finger does not have to hit a bar a
// few pixels wide and can slide along the pack to scrub through the cells. touch-action:pan-y keeps
// the browser from cancelling that slide as a pan, while vertical swipes still scroll the page. The
// column comes from the pointer's x position inside the graph's border, which also follows a finger
// that has slid off the bar it started on: the bars share the width equally (flex:1), and
// scrollWidth still spans all of them when 192 bars overflow a phone screen. Table cells select on
// a tap or a mouse hover, so a swipe that scrolls the table does not move the selection.
//
// When the pack reports its module grouping (m) and the modules add up to exactly the cells drawn,
// each module is a .mod column: the bars, a bracket, an M# label, and the module's max-min
// imbalance in mV (yellow above 10 mV, red above 30 mV, otherwise the normal label colour). A
// fixed 6px gap (GAP) sits between groups, and 4px of padding (PAD) before the first bar and after
// the last keeps them off the graph's border; both must match #graph.grouped in page_head. Without
// a grouping the graph is drawn as before, one flex row of bars, so #graph.grouped is applied only
// on this path. B holds the bars by cell number.
// The pointer uses cellAtGrouped for the fixed gaps and padding, which returns -1 over a gap, over
// the padding or outside the graph.
//
// H(cell, selected) holds both colour schemes, so the bars take their initial colour from it too. A
// selected bar turns white whatever its colour: the lighter cyan a balancing bar used to get was
// next to invisible on the two pixel wide bars of a phone.
const char page_script[] = R"html(<script>
const g=i=>document.getElementById(i),G=g('graph'),V=g('val'),C=g('cells'),T=g('volt'),Y=g('lgd'),BL=g('bal'),P=G.parentNode;
let d=[],b=[],B=[],p=-1,t,M,E=0;
const GAP=6,PAD=4;
const modulesRow=m=>m?'<br>Modules: '+m.length:'',
moduleGroups=(n,m)=>{if(!m||m.length<2||m.reduce((a,x)=>a+x)!=n)return null;const g=[];let i=0;for(let k=0;k<m.length;k++){g.push({i0:i,i1:i+m[k],size:m[k],label:'M'+(k+1)});i+=m[k]}return g},
moduleImbalance=(d,g)=>{const s=d.slice(g.i0,g.i1).filter(x=>x);return s.length?Math.max(...s)-Math.min(...s):0},
imbalanceClass=v=>v>30?'red':v>10?'yellow':'',
cellAtGrouped=(n,m,width,x)=>{x-=PAD;width-=2*PAD;if(!(x>=0&&x<width))return -1;const g=moduleGroups(n,m),inner=width-GAP*(g.length-1);if(inner<=0)return -1;const unit=inner/n;let acc=0,cell=0;for(let i=0;i<g.length;i++){if(i){if(x<acc+GAP)return -1;acc+=GAP}const w=unit*g[i].size;if(x<acc+w)return cell+Math.min(g[i].size-1,Math.max(0,(x-acc)/unit|0));acc+=w;cell+=g[i].size}return -1};
const H=(j,o,z=b[j])=>{B[j].style.background=o?'#fff':z?'#0ff':'blue';C.children[j].style.background=o?z?'#066':'blue':''},
S=i=>{if(!d[i])return;if(d[p])H(p,0);H(p=i,1);V.textContent='Cell '+(i+1)+': '+d[i]+' mV'+(b[i]?' (balancing)':'')},
h=s=>(s/3600).toFixed(1)+' h',
R=([ph,ps,v,r,c,w,s0,s1,dh,dm,f0,f1,f2,mv])=>{
const L=['','Balancing','Not balancing','Balancing: inconclusive'],O=['#555','#0ff','#999','#f90'],
x=['',' The rest ended after '+h(w)+', 2 h are needed.',' The cells were within 5 mV, too close to tell.'][r]||'',
n=v&&('From a '+h(w)+' rest: spread '+s0+' to '+s1+' mV, high cells '+(dh/(w||1)*360).toFixed(1)+' mV/h against the median '
+(dm/(w||1)*360).toFixed(1)+' mV/h.'+(f0?' Fastest: cells '+[f0,f1,f2].filter(x=>x).join(', ')+'.':'')+x),
q=v?' Last rest ('+h(w)+'): '+L[v].replace('Balancing: ','').toLowerCase()+'.':'';
return c?[L[v],O[v],n]:ph==4?['Balancing: waiting',O[0],'Balancing detection needs max cell \u2265 '+(mv/1000).toFixed(2)+' V'+(mv==3350?' (LFP)':'')+q]:ph==2?['Balancing: calculating',O[0],'At rest '+(ps/60|0)+' min. Measuring starts at 45 min and takes 2 h.'+q]
:ph==3?['Balancing: calculating',O[0],'Measuring '+h(ps)+' of 2.0 h.'+q]
:v?[L[v],O[v],'Current is above 2 A now. '+n]:['Balancing: waiting',O[0],'Checks once the current stays under 2 A.']},
draw=j=>{
d=j.d;b=j.b;M=j.m;B=[];G.textContent=C.textContent='';
const k=b.some(x=>x),I=!k&&j.i&&R(j.i);
Y.textContent=k?(j.p?'Pending':'Balancing'):I?I[0]:j.a?'Balancing is active now!':'';
Y.style.background=k?'#0ff':I?I[1]:'#f90';Y.style.color=I&&I[1]=='#555'?'#fff':'#000';Y.hidden=!Y.textContent;
BL.hidden=!I;BL.textContent=I?I[2]:'';
G.classList.remove('grouped');
const c=d.filter(x=>x);
if(!c.length){p=-1;V.textContent='Value: ...';T.textContent=j.n?j.n+' cells configured, but cellvoltages not yet read':'Amount of cells unknown. Cellvoltages not yet read';return}
// E = bars laid out. The count is known up front, or the usual 96 until the pack reports it, so the bars keep their width as cells arrive.
E=Math.max(j.n||96,d.length);
// While cells are missing or the count is unknown they were read up to a minute apart, so the BMS's own min and max (l, h) give Min/Max, Delta and the scale.
const cn=Math.min(...c),cx=Math.max(...c),done=c.length==E,u=(!done||!j.n)&&j.l&&j.h>=j.l,mn=u?j.l:cn,mx=u?j.h:cx,lo=mn-20,sc=180/(mx-mn+40),fm=d.indexOf(cn),fx=d.indexOf(cx),groups=moduleGroups(d.length,M);
T.innerHTML='Min/Max: '+mn+'/'+mx+' mV<br>Delta: '+(mx-mn)+' mV'+(j.a&&!j.i?' (balancing now!)':'')+modulesRow(groups)+(!done?'<br>'+c.length+(j.n?' of '+j.n:'')+' cells read so far':j.n||groups?'':'<br>'+c.length+' cells read, waiting for the pack to report its cell count');
const addBar=(parent,i)=>{
const mV=d[i],e=document.createElement('div'),r=document.createElement('div');
e.className='cell';
r.className='bar';
if(!mV){e.style.opacity=.5;e.innerHTML='Cell '+(i+1)+'<br>--';r.style.height='20px';r.style.background='#888';r.style.opacity=.3;parent.appendChild(r);B[i]=r;C.appendChild(e);return}
e.innerHTML='<span'+(mV<3000?' class=lv>':'>')+'Cell '+(i+1)+'<br>'+mV+' mV</span>';
e.onclick=e.onmouseover=()=>S(i);
// The 10% floor (+20 of 200) is intentional so only the gaps between module groups ever read as 0 height. No cell bar should ever be drawn at or near 0.
r.style.height=Math.min(200,Math.max(0,(mV-lo)*sc+20))+'px';
if(b[i])r.style.borderColor='#0ff';
// Only a spread marks a min or max, and until the pack reports its cell count only the first of each, so ties of the early cells do not light every bar.
if(cx>cn&&(done&&j.n?mV==cn||mV==cx:i==fm||i==fx)){e.style.borderColor='red';r.style.borderColor='red'}
parent.appendChild(r);B[i]=r;C.appendChild(e);H(i,0)};
if(!groups){
for(let i=0;i<E;i++)addBar(G,i);
}else{
G.classList.add('grouped');
groups.forEach((gr,gi)=>{
if(gi){const gap=document.createElement('div');gap.className='gap';G.appendChild(gap)}
const mod=document.createElement('div');
mod.className='mod';
const tone=imbalanceClass(moduleImbalance(d,gr));
if(tone)mod.classList.add(tone);
mod.style.flex=gr.size;
const bars=document.createElement('div');
bars.className='modbars';
for(let i=gr.i0;i<gr.i1;i++)addBar(bars,i);
const br=document.createElement('div');br.className='bracket';
const lab=document.createElement('div');lab.className='mlbl';lab.textContent=gr.label;
const dl=document.createElement('div');dl.className='mdelta';dl.textContent=moduleImbalance(d,gr)+' mV';
mod.appendChild(bars);mod.appendChild(br);mod.appendChild(lab);mod.appendChild(dl);
G.appendChild(mod)})}
d[p]?S(p):(p=-1,V.textContent='Value: ...')},
// Every 1 s while cells are still arriving, then every 20 s. 20 s could be lowered, e.g. to 5 s.
wait=j=>!j.n||j.d.filter(x=>x).length<j.n?1000:20000,
tick=()=>{clearTimeout(t);if(document.hidden)return;let w=5000,ok=0;
fetch(U,{cache:'no-store'}).then(r=>{if(!r.ok)throw 0;return r.json()}).then(j=>{draw(j);ok=1;w=wait(j)}).catch(()=>0)
.then(()=>{P.style.opacity=ok?'':.5;clearTimeout(t);t=setTimeout(tick,w)})};
G.onpointerdown=G.onpointermove=v=>{
const r=G.getBoundingClientRect(),x=v.clientX-r.left-G.clientLeft+G.scrollLeft;
const i=G.classList.contains('grouped')?cellAtGrouped(d.length,M,G.scrollWidth,x):(v.clientX-r.left-G.clientLeft)/G.scrollWidth*E|0;
i in d&&S(i)};
document.addEventListener('visibilitychange',tick);
draw(J);t=setTimeout(tick,wait(J))
</script>)html";

String cellmonitor_processor(const String& var, unsigned selected) {
  if (var != "X") {
    return String();
  }

  const DATALAYER_BATTERY_TYPE& pack = battery_data(selected);

  String content;
  content.reserve(4096);
  content += page_head;

  // Tab strip, shown only once a second pack exists.
  if (battery2 || battery3) {
    content += "<nav aria-label='Battery selection'>";
    for (unsigned i = 0; i < 3; i++) {
      if (!battery_present(i)) {
        continue;
      }
      char tab[112];
      snprintf(tab, sizeof(tab), "<a class='battery-tab' href='/cellmonitor?battery=%u'%s>Battery %u</a>", i + 1,
               i == selected ? " aria-current='page'" : "", i + 1);
      content += tab;
    }
    content += "</nav>";
  }

  content += panel;
  content += "<script>const U='/cellmonitor?battery=";
  append_uint(content, selected + 1, "&data=1',J=");
  append_cell_json(content, pack);
  content += ";</script>";

  content += page_script;
  return content;
}
}  // namespace

void send_cellmonitor_page(AsyncWebServerRequest* request) {
  unsigned selected = 0;
  if (request->hasParam("battery")) {
    const String value = request->getParam("battery")->value();
    if (value.length() != 1 || value[0] < '1' || value[0] > '3') {
      request->send(400, "text/plain", "Invalid battery selection.");
      return;
    }
    selected = value[0] - '1';
  }
  if (!battery_present(selected)) {
    request->send(404, "text/plain", "This battery is not configured.");
    return;
  }
  if (request->hasParam("data")) {
    // The page's refresh: the cell data alone, a fraction of the page it used to reload.
    String json;
    json.reserve(64 + 8 * battery_data(selected).info.number_of_cells);
    append_cell_json(json, battery_data(selected));
    AsyncWebServerResponse* response = request->beginResponse(200, "application/json", json);
    response->addHeader("Cache-Control", "no-store");
    request->send(response);
    return;
  }
  // The page carries the script, so a stale copy from the browser cache would keep running old code.
  AsyncWebServerResponse* page = request->beginResponse(
      200, "text/html", index_html, [selected](const String& var) { return cellmonitor_processor(var, selected); });
  page->addHeader("Cache-Control", "no-store");
  request->send(page);
}
