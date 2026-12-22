// The battery plate in the bottom bar's border: its rows, the gap from the time's bottom (>= 4) and to the
// low / high / feels-like's top (>= 5), and whether the border's line runs through it.
// Spec: CustomColors 1, ColRules and ColChg 0xAA00FF (the border and the plate), ColHours 0x0000FF,
// ColMinutes 0xFF00FF, ColTopRight 0x00AAFF (the low / high / feels-like). Usage: node battery-plate.js RAW.json
const {chromium}=require('playwright');const fs=require('fs');
const shots=JSON.parse(fs.readFileSync(process.argv[2]));
(async()=>{const b=await chromium.launch();const p=await b.newPage();
for(const s of shots){const r=await p.evaluate(async(url)=>{const im=new Image();im.src=url;await im.decode();
const c=document.createElement('canvas');c.width=im.width;c.height=im.height;const g=c.getContext('2d');g.drawImage(im,0,0);
const d=g.getImageData(0,0,c.width,c.height).data;const W=c.width;const px=(x,y)=>{const i=(y*W+x)*4;return [d[i],d[i+1],d[i+2]]};
const pur=(x,y)=>{const [R,G,B]=px(x,y);return R>140&&R<200&&G<60&&B>200};
const clk=(x,y)=>{const [R,G,B]=px(x,y);return (B>150&&R<90&&G<90)||(R>200&&B>200&&G<90)};
const rng=(x,y)=>{const [R,G,B]=px(x,y);return R<60&&G>130&&G<200&&B>200};
let cb=-1;for(let y=60;y<175;y++)for(let x=0;x<186;x++)if(clk(x,y))cb=Math.max(cb,y);
let rt=999;for(let y=176;y<228;y++)for(let x=12;x<150;x++)if(rng(x,y))rt=Math.min(rt,y);
// plate: rows where purple run in x 8..40 is >= 20 wide
let pt=999,pb=-1;for(let y=150;y<200;y++){let n=0;for(let x=18;x<56;x++)if(pur(x,y))n++;if(n>=26){pt=Math.min(pt,y);pb=Math.max(pb,y);}}
// line rows at x 100 (purple)
let lt=999,lb=-1;for(let y=160;y<190;y++)if(pur(100,y)){lt=Math.min(lt,y);lb=Math.max(lb,y);}
// line at x=20 (left, under plate) — use x 60 instead for left line row
let ll=999;for(let y=160;y<190;y++)if(pur(12,y)){ll=Math.min(ll,y);}
return `plate ${pt}-${pb}  clock->plate ${pt-cb-1}  plate->range ${rt-pb-1}  lineLeft ${ll} inPlate ${ll>=pt&&ll+1<=pb}`;},s.url);
console.log(s.label.padEnd(20),r);}
await b.close();})();
