const {chromium}=require('playwright');const fs=require('fs');
const shots=JSON.parse(fs.readFileSync(process.argv[2]));
(async()=>{const b=await chromium.launch();const p=await b.newPage();const agg={};
for(const s of shots){const r=await p.evaluate(async(url)=>{const im=new Image();im.src=url;await im.decode();
const c=document.createElement('canvas');c.width=im.width;c.height=im.height;const g=c.getContext('2d');g.drawImage(im,0,0);
const d=g.getImageData(0,0,c.width,c.height).data;const W=c.width;
const k=(x,y)=>{const i=(y*W+x)*4,R=d[i],G=d[i+1],B=d[i+2];if(G>200&&R<90&&B<90)return 's';if(B>200&&G>200&&R<90)return 'heart';if(B>150&&R<90&&G<90)return 'h';if(R>200&&G<90&&B<90)return 'c';if(R>200&&B>200&&G<90)return 'm';return null;};
let st=1e9,sb=-1,tt=1e9,tb=-1,hb=-1,sr=-1,tl=1e9;
for(let y=40;y<200;y++)for(let x=0;x<200;x++){const t=k(x,y);
 if(t==='s'&&x<16&&y>50){st=Math.min(st,y);sb=Math.max(sb,y);sr=Math.max(sr,x);}
 if(t==='h'||t==='m'||t==='c'){tt=Math.min(tt,y);tb=Math.max(tb,y);tl=Math.min(tl,x);}
 if(t==='heart')hb=Math.max(hb,y);}
// panel top: first row at x=60 below clock that is not white
let pt=-1;for(let y=tb+1;y<228;y++){const i=(y*W+60)*4;if(d[i]+d[i+1]+d[i+2]<700){pt=y;break;}}
return {topDiff:st-tt,botDiff:sb-tb,heartGap:st-hb-1,clockHeartGap:tt-hb-1,panelGap:pt-tb-1,side:tl-sr-1};},s.url);
const key=s.label.split(' ')[0];const a=agg[key]=agg[key]||{};for(const f in r){a[f]=a[f]||new Set();a[f].add(r[f]);}}
for(const k in agg){console.log(k.padEnd(12),Object.entries(agg[k]).map(([f,v])=>f+'='+[...v].sort((x,y)=>x-y).join('/')).join(' '));}
await b.close();})();
