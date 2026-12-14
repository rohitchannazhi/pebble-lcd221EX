const {chromium}=require('playwright');const fs=require('fs');
const [,,raw,out,x,y,w,h,z,pick]=process.argv;
let shots=JSON.parse(fs.readFileSync(raw));if(pick)shots=pick.split(',').map(i=>shots[+i]);
(async()=>{const b=await chromium.launch();const p=await b.newPage();
const html='<body style="margin:8px;font:12px sans-serif;display:flex;flex-wrap:wrap;gap:10px;width:'+(3*(w*z+10))+'px">'+shots.map(s=>`<div><div style="width:${w*z}px;height:${h*z}px;background:url(${s.url}) -${x*z}px -${y*z}px/${200*z}px auto;image-rendering:pixelated"></div>${s.label}</div>`).join('')+'</body>';
await p.setContent(html);await p.screenshot({path:out,fullPage:true});await b.close();})();
