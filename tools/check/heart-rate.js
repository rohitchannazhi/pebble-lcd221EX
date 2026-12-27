// The heart rate in the bottom bar's right box: the heart's and the digits' boxes, heart to digits (4), the
// least gap to the border, clock, steps or P (>= 4; 3 with three digits), and the status row's P against the time's right edge.
// Digits must stay within x 159..193. Spec: CustomColors 1, ColBadge 0x00FFFF (heart), ColHeart 0xFF8800
// (digits), ColPm 0xFFFF00, ColWeekday 0x00FF00, ColHours 0x0000FF, ColMinutes 0xFF00FF, ColColon 0xFF0000,
// ColRules 0xAA55FF; "hr" in the spec sets the reading (-1: none). Usage: node heart-rate.js RAW.json
const {chromium}=require('playwright');const fs=require('fs');
const shots=JSON.parse(fs.readFileSync(process.argv[2]));
(async()=>{const b=await chromium.launch();const p=await b.newPage();
for(const s of shots){const r=await p.evaluate(async(url)=>{const im=new Image();im.src=url;await im.decode();const c=document.createElement('canvas');c.width=im.width;c.height=im.height;const g=c.getContext('2d');g.drawImage(im,0,0);
const d=g.getImageData(0,0,c.width,c.height).data,W=c.width,H=c.height;const col=(x,y)=>{const k=(y*W+x)*4;return d[k]+','+d[k+1]+','+d[k+2];};
const cnt={};for(let y=0;y<H;y++)for(let x=0;x<W;x++){const c=col(x,y);cnt[c]=(cnt[c]||0)+1;}
const bgs=Object.entries(cnt).sort((a,b)=>b[1]-a[1]).slice(0,2).map(e=>e[0]);
const HEART='0,255,255',HR='255,170,0',PM='255,255,0',CLK=new Set(['0,0,255','255,0,255','255,0,85','255,0,0']),WK='0,255,0';
const box=(f,y0=0,y1=H)=>{let l=999,t=999,r=-1,bb=-1;for(let y=y0;y<y1;y++)for(let x=0;x<W;x++)if(f(col(x,y),x,y)){l=Math.min(l,x);r=Math.max(r,x);t=Math.min(t,y);bb=Math.max(bb,y);}return {l,t,r,b:bb};};
const he=box(c=>c==HEART,140),hr=box(c=>c==HR,140),pm=box(c=>c==PM,0,100),clk=box(c=>CLK.has(c),40,175);
// steps in status row: weekday colour within pm rows
const st=pm.r>=0?box((c,x,y)=>c==WK&&y>=pm.t-2&&y<=pm.b+2,0,100):{r:-1};
// min gap from heart/hr to any other non-bg ink
const mine=[];for(let y=140;y<H;y++)for(let x=140;x<W;x++){const c=col(x,y);if(c==HEART||c==HR)mine.push([x,y]);}
let best=99,what='';for(let y=120;y<H;y++)for(let x=120;x<W;x++){const c=col(x,y);if(!['0,0,255','255,0,255','255,0,0','0,255,0','170,85,255','255,255,0','0,170,170','0,170,255','170,170,0'].includes(c))continue;for(const [mx,my] of mine){const dd=Math.max(Math.abs(mx-x),Math.abs(my-y))-1;if(dd<best){best=dd;what=c+'@'+x+','+y;}}}
return `heart ${he.l}-${he.r} ${he.t}-${he.b}  hr ${hr.l}-${hr.r} ${hr.t}-${hr.b}  heart->hr ${hr.t-he.b-1}  minGap ${best} (${what})  P ${pm.l}-${pm.r} ${pm.t}-${pm.b} clockR ${clk.r} stepsR ${st.r} steps->P ${pm.l-st.r-1}`;},s.url);
console.log(s.label.padEnd(22),r);}
await b.close();})();
