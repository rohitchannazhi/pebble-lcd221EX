const {chromium}=require('playwright');const fs=require('fs');
const s=JSON.parse(fs.readFileSync(process.argv[2]))[+process.argv[3]];const [x0,y0,w,h]=process.argv.slice(4).map(Number);
(async()=>{const b=await chromium.launch();const p=await b.newPage();
const rows=await p.evaluate(async([url,x0,y0,w,h])=>{const im=new Image();im.src=url;await im.decode();
const c=document.createElement('canvas');c.width=im.width;c.height=im.height;const g=c.getContext('2d');g.drawImage(im,0,0);
const d=g.getImageData(0,0,c.width,c.height).data;const W=c.width;const out=[];
for(let y=y0;y<y0+h;y++){let r=(''+y).padStart(3)+' ';for(let x=x0;x<x0+w;x++){const i=(y*W+x)*4;const v=d[i]+d[i+1]+d[i+2];r+=v<200?'#':v<500?'+':v<700?'.':' ';}out.push(r);}return out;},[s.url,x0,y0,w,h]);
console.log(rows.join('\n'));await b.close();})();
