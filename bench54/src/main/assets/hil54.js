(()=>{
const get=id=>document.getElementById(id),health=get('health54'),result=get('result54'),box=get('rows54');
let last=0,tick=-1,wait=null,flags=1;
const names=['سطح شروع ٪','شناور بالا (۱ پر)','مصرف','آب ورودی (۱ موجود)','دبی هنگام کار','اجازه مجازی (۱ مجاز)'],max=[100,1,300,1,300,1];
const rows=names.map((name,i)=>{
 const el=document.createElement('div');box.appendChild(el);
 el.innerHTML=`<div>${name} · ثبت برد: <b>—</b></div><select style="width:35%"><option>مجازی</option><option>غیرفعال</option><option disabled>واقعی 🔒</option></select> <input type="number" style="width:23%" min="0" max="${max[i]}" placeholder="۰–${max[i]}"> <button disabled>اعمال</button>`;
 const [mode,n,b]=el.querySelectorAll('select,input,button');mode.onchange=()=>n.disabled=!!mode.selectedIndex;
 b.onclick=()=>{
  if(wait||!last||Date.now()-last>4000||(i>=3&&(flags&1))||!window.Tank48)return;
  const value=mode.selectedIndex?65535:n.valueAsNumber;
  if(!mode.selectedIndex&&(!Number.isInteger(value)||value<0||value>max[i])){result.textContent='مقدار صحیح در محدوده وارد کنید';return;}
  const tx=1+Math.floor(Math.random()*2147483646);wait={tx,i,value,time:Date.now()};result.textContent='منتظر پاسخ مقصد…';refresh();Tank48.apply54(tx,i,value);
 };
 return {b,out:el.querySelector('b')};
});
function refresh(){const stale=!last||Date.now()-last>4000;
 if(stale)health.textContent='داده تازه HIL نداریم؛ اتصال و نسخه را بررسی کنید';
 if(wait&&(stale||Date.now()-wait.time>9000)){wait=null;result.textContent='تأیید نشد؛ مقدار ثبت برد را دوباره بررسی کنید';}
 rows.forEach(({b,out},i)=>{const lost=stale||(i>=3&&(flags&1));b.disabled=!!wait||!!lost;if(lost)out.textContent='—';});
}
window.reset54=()=>{last=0;tick=-1;result.textContent='';refresh()};
window.state54=bytes=>{
 if(bytes.length!==20)return;
 const d=new DataView(Uint8Array.from(bytes).buffer),seq=d.getUint16(16,true),tx=d.getUint32(12,true),v=rows.map((_,i)=>d.getUint16(i*2,true));
 if(seq===tick||bytes[19]>100||bytes[18]>127||v.some((x,i)=>x!==65535&&x>max[i]))return;
 tick=seq;last=Date.now();flags=bytes[18];
 const reasons=['قطع لینک پمپ','سطح غیرفعال','شناور پر یا غیرفعال','آب قطع یا غیرفعال','دبی صفر یا غیرفعال','عدم اجازه','توقف یا خطای سریال'];
 health.textContent=(v[0]===65535?'سطح نامعتبر':`سطح مدل ${bytes[19]}٪`)+ ' · '+(flags?'SAFE MODE: '+reasons.filter((_,i)=>flags&(1<<i)).join('، '):'آزمایش مجازی مجاز');
 rows.forEach(({out},i)=>out.textContent=v[i]===65535?'غیرفعال':String(v[i]));
 if(wait&&wait.tx===tx&&wait.value===v[wait.i]&&(wait.i<3||!(flags&1))&&last-wait.time<=9000){result.textContent='تأیید مقصد: '+names[wait.i];wait=null;}
 refresh();
};refresh();setInterval(refresh,400);
})();
