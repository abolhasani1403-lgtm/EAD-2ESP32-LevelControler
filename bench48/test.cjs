const fs=require('node:fs'),vm=require('node:vm'),assert=require('node:assert');
const html=fs.readFileSync(__dirname+'/src/main/assets/index.html','utf8');
const scripts=[...html.matchAll(/<script[^>]*>([\s\S]*?)<\/script>/gi)];assert(scripts.length);for(const m of scripts)new vm.Script(m[1]);
assert(html.includes("$('settings').prepend($('styles'),$('prefs'))"));
const el={},ctx={window:{},$:()=>el};vm.runInNewContext(html.match(/window.board48=.*/)[0],ctx);ctx.window.board48('4,1,98,1');assert(el.textContent.includes('98٪'));ctx.window.board48('5,0,98,0');assert(el.textContent.includes('نامعلوم'));
