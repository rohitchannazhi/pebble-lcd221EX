const {chromium}=require('playwright');const fs=require('fs');
const shots=JSON.parse(fs.readFileSync(process.argv[2]));
(async()=>{const b=await chromium.launch();const p=await b.newPage();let bad=0;
for(const s of shots){const r=await p.evaluate(async([url,bar])=>{const im=new Image();im.src=url;await im.decode();
const c=document.createElement('canvas');c.width=im.width;c.height=im.height;const g=c.getContext('2d');g.drawImage(im,0,0);
const d=g.getImageData(0,0,c.width,c.height).data;const W=c.width;const px=(x,y)=>{const i=(y*W+x)*4;return d[i]*65536+d[i+1]*256+d[i+2]};
const y0=bar?174:146,y1=bar?228:197,bg=px(158,y1-1);
const rows=[];for(let y=y0;y<y1;y++){let l=-1,r=-1;for(let x=157;x<200;x++)if(px(x,y)!==bg){if(l<0)l=x;r=x;}rows.push([y,l,r]);}
const runs=[];let cur=null;for(const [y,l,r] of rows){if(l>=0){if(!cur){cur={t:y,b:y,l,r};runs.push(cur);}else{cur.b=y;cur.l=Math.min(cur.l,l);cur.r=Math.max(cur.r,r);}}else cur=null;}
// time right ink
const ty0=bar?88:56;let tr=-1;const tbg=px(199,ty0+2);for(let y=ty0;y<ty0+74;y++)for(let x=120;x<200;x++)if(px(x,y)!==tbg)tr=Math.max(tr,x);
let rb=-1;const rbg=px(60,y1-1);for(let y=y0+4;y<y1;y++)for(let x=8;x<150;x++){if((x>=50&&x<=56)||(x>=100&&x<=106))continue;if(px(x,y)!==rbg)rb=Math.max(rb,y);}
return {runs,tr,rb};},[s.url,s.label.includes(' bar ')]);
const runs0=r.runs;const runs=[];for(const x of runs0){const p=runs[runs.length-1];if(p&&x.t-p.b<=3){p.b=x.b;p.l=Math.min(p.l,x.l);p.r=Math.max(p.r,x.r);}else runs.push({...x});}
const dig=runs[runs.length-1], pct=runs.length>1?runs[0]:null;
const gap=dig?dig.l-157:null, ok=dig&&gap>=6&&(200-1-dig.r)>=6&&dig.r===r.tr&&pct&&pct.r===r.tr&&runs.length===2&&dig.b===r.rb;
if(!ok)bad++;
console.log((ok?'ok  ':'BAD ')+s.label.padEnd(34),'gap',gap,'digR',dig&&dig.r,'pctR',pct&&pct.r,'timeR',r.tr,'runs',runs.length,'digB',dig&&dig.b,'rangeB',r.rb);}
console.log('bad',bad);await b.close();})();
