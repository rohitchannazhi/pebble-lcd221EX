// The weather icon's clearance from the day (left) and the temperature (right), at least 4 px each.
// Usage: node icon-gaps.js RAW.json   (use several temperatures: -12, -0, 25)
const {chromium}=require('playwright');const fs=require('fs');
const shots=JSON.parse(fs.readFileSync(process.argv[2]));
(async()=>{const b=await chromium.launch();const p=await b.newPage();
for(const s of shots){const r=await p.evaluate(async(url)=>{const im=new Image();im.src=url;await im.decode();
const c=document.createElement('canvas');c.width=im.width;c.height=im.height;const g=c.getContext('2d');g.drawImage(im,0,0);
const d=g.getImageData(0,0,c.width,c.height).data;const W=c.width;
const or=(x,y)=>{const i=(y*W+x)*4;return d[i]>200&&d[i+1]>100&&d[i+1]<200&&d[i+2]<100};
const gr=(x,y)=>{const i=(y*W+x)*4;return d[i+1]>200&&d[i]<120&&d[i+2]<120};
const cols=[];for(let x=0;x<200;x++){let a=false;for(let y=0;y<46;y++)if(or(x,y))a=true;cols.push(a);}
const runs=[];let st=-1;for(let x=0;x<=200;x++){if(x<200&&cols[x]){if(st<0)st=x;}else if(st>=0){runs.push([st,x-1]);st=-1;}}
let dayR=-1;for(let x=0;x<130;x++)for(let y=0;y<46;y++)if(gr(x,y))dayR=Math.max(dayR,x);
// icon = first run; temp = rest
const icon=runs[0];const temp=runs.slice(1);
return `day..${dayR} icon ${icon} gapDay ${icon[0]-dayR-1} temp ${temp[0][0]}.. gapTemp ${temp[0][0]-icon[1]-1}`;},s.url);
console.log(s.label.padEnd(20),r);}
await b.close();})();
