const {chromium}=require('playwright-core'),check=require('node:assert/strict');
(async()=>{
 const b=await chromium.launch({executablePath:process.env.CHROME,args:['--no-sandbox']});
 try{
 const p=await b.newPage({viewport:{width:390,height:844}}),errors=[];
 p.on('pageerror',e=>errors.push(e.message));
 await p.goto('file://'+__dirname+'/src/main/assets/index.html');
 check.deepEqual(errors,[]);
 console.log(await p.evaluate(()=> $('plan').textContent));
 for(const i of [0,1]){
 const r=await p.evaluate(i=>{$('cases').children[i].click();advance(int('hour')*60-t);const at=v;advance((int('endHour')-int('hour'))*60);return [at,minCut,starts,shortage,noon]},i);
 console.log(r);check(r[0]===r[4]&&r[0]>=2178&&r[1]>0);check.equal(r[3],0);check.equal(r[1]>=300,i===0)}
 for(const key of ['unsynced','dry'])check(await p.evaluate(key=>{$('cases').firstChild.click();$(key).checked=true;decide(true);return key==='dry'?!on:plan49()===null},key));
 check(await p.evaluate(()=>{$('cases').firstChild.click();$('flow').value=1;$('initial').value=50;$('fixed').checked=true;$('load').value=5;reset();return plan49().minutes===Infinity}));
 for(const k of ['power','dry','lost','full'])check(await p.evaluate(k=>{$('cases').firstChild.click();$(k).checked=true;decide(true);return !on},k));
 check(await p.evaluate(()=>{$('cases').firstChild.click();$('flow').value=0;decide(true);return locked&&!on}));
 check(await p.evaluate(()=>{$('cases').firstChild.click();$('load').value=10;$('fixed').checked=true;reset();return plan49().balance<0}));
 check(await p.evaluate(()=>{$('cases').firstChild.click();advance(10080);return week.every(d=>d.some(a=>a.n))}));
 check.deepEqual(errors,[]);console.log('PASS');
 }finally{await b.close()}
})();
