#ifndef CELLMONITOR_JS_H
#define CELLMONITOR_JS_H

// The pure helpers of the cell monitor page script, kept apart from the page so that the unit test
// (test/battery/CellMonitorJsTest.cpp) can run exactly this text under node. They touch no DOM:
// everything comes in as arguments. Plain function declarations, no exports, since the page loads
// this as its own script element ahead of the page script.
//
// m is the pack's bricks per module (the "m" of the cell JSON), or undefined when unknown.
//
// modulesRow(m): the line under Delta, empty when the grouping is unknown. Just the count
// (Modules: 16), with no brick-size breakdown.
//
// columns(n, m): the graph columns for n drawn cells. A cell's column holds its number, and a module
// boundary gets a column of -1 (the gap), but only when there are at least 2 modules and they add
// up to exactly n. Otherwise it is one column per cell. Kept for the ungrouped pointer path.
//
// cellAt(q, f): the cell number at fraction f (0 to 1) of the graph's width, or undefined/-1 over a
// gap or outside the graph.
//
// moduleGroups(n, m): the modules for n drawn cells, or null when the grouping is unknown, a single
// module, or the sizes do not add up to n. Each group is {i0, i1, size, label} with label "M1"…
//
// MODULE_GAP_PX: the width of the gap between module groups, in CSS pixels.
//
// IMBALANCE_YELLOW_MV / IMBALANCE_RED_MV: a module's max-min (mV) is yellow above the first and red
// above the second. Equal to the threshold stays on the quieter side (10 is normal, 30 is yellow).
//
// moduleImbalance(d, g): max-min of the voltages in d[g.i0]…d[g.i1-1], or 0 if that span is empty.
//
// imbalanceClass(delta): "" , "yellow", or "red" for that delta.
//
// cellAtGrouped(n, m, width, x, gapPx): the cell at x in a graph of width CSS pixels, with fixed
// gapPx holes between modules. Returns -1 over a gap or outside the graph. When there are no
// groups, the width is split equally across the n cells, the same as cellAt on one column per cell.
static const char cellmonitor_logic_js[] = R"js(
function modulesRow(m){return m?'<br>Modules: '+m.length:''}
function columns(n,m){const s=m&&m.length>1&&m.reduce((a,x)=>a+x)==n&&m,q=[];let u=0,w=s?s[0]:-1;for(let i=0;i<n;i++){if(i==w){q.push(-1);w+=s[++u]}q.push(i)}return q}
function cellAt(q,f){return q[f*q.length|0]}
const MODULE_GAP_PX=10,IMBALANCE_YELLOW_MV=10,IMBALANCE_RED_MV=30;
function moduleGroups(n,m){if(!m||m.length<2||m.reduce((a,x)=>a+x)!=n)return null;const g=[];let i=0;for(let k=0;k<m.length;k++){g.push({i0:i,i1:i+m[k],size:m[k],label:'M'+(k+1)});i+=m[k]}return g}
function moduleImbalance(d,g){let lo,hi;for(let i=g.i0;i<g.i1;i++){const v=d[i];if(v==null)continue;if(lo==null||v<lo)lo=v;if(hi==null||v>hi)hi=v}return lo==null?0:hi-lo}
function imbalanceClass(delta){return delta>IMBALANCE_RED_MV?'red':delta>IMBALANCE_YELLOW_MV?'yellow':''}
function cellAtGrouped(n,m,width,x,gapPx){if(!(x>=0&&x<width)||!n)return -1;const g=moduleGroups(n,m);if(!g){const i=x/width*n|0;return i<n?i:-1}const inner=width-gapPx*(g.length-1);if(inner<=0)return -1;const unit=inner/n;let acc=0,cell=0;for(let i=0;i<g.length;i++){if(i){if(x<acc+gapPx)return -1;acc+=gapPx}const w=unit*g[i].size;if(x<acc+w)return cell+Math.min(g[i].size-1,Math.max(0,(x-acc)/unit|0));acc+=w;cell+=g[i].size}return -1}
)js";

#endif
