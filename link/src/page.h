/* The page behind the code on the screen. SPDX-License-Identifier: MIT */
static const char PAIR_PAGE[] =
"<!DOCTYPE html><html lang=\"zh-CN\"><head><meta charset=\"UTF-8\"><meta name=\"viewport\" content=\"width=device-width,initial-scale=1\"><title>填订阅链接</title><style>"
"body{margin:0;padding:28px 20px;background:#0e1633;color:#f4f6ff;font:17px/1.6 system-ui,-apple-system,'PingFang SC','Noto Sans SC',sans-serif}main{max-width:560px;margin:auto}h1{font-size:24px;margin:0 0 6px}"
"p{color:#aeb8dc;margin:0 0 16px}label{display:block;font-weight:700;margin:0 0 8px}textarea{box-sizing:border-box;width:100%;height:170px;padding:14px;border:2px solid #3a4778;border-radius:16px;background:#1d264d;color:inherit;font:15px/1.5 ui-monospace,monospace}"
"textarea:focus,button:focus-visible{outline:3px solid #8aa2ff;outline-offset:2px}button{width:100%;margin:16px 0;padding:15px;border:0;border-radius:16px;background:#4b6bff;color:#fff;font:700 18px system-ui,sans-serif}button:disabled{opacity:.6}#m{font-weight:700;min-height:28px}.bad{color:#ff9aa5}.ok{color:#63e8b4}"
"</style></head><body><main><h1>填订阅链接</h1><p>填好后存在 TopFlow 里，不发给别的地方。</p><form id=\"f\"><label for=\"t\">订阅链接，或者节点链接，一行一个</label>"
"<textarea id=\"t\" autocapitalize=\"off\" autocorrect=\"off\" spellcheck=\"false\" placeholder=\"https://…\"></textarea><button>保存</button><div id=\"m\" role=\"status\"></div></form></main><script>"
"var f=document.getElementById('f'),t=document.getElementById('t'),m=document.getElementById('m'),b=f.querySelector('button');f.onsubmit=function(e){e.preventDefault();if(!t.value.trim()){m.className='bad';m.textContent='尚未填写';return}b.disabled=true;m.className='';m.textContent='正在保存';"
"fetch('/p'+location.search,{method:'POST',body:t.value}).then(function(r){return r.json()}).then(function(j){b.disabled=false;m.className=j.ok?'ok':'bad';m.textContent=j.ok?'存好了。回到 TopFlow 的屏幕，打开代理。':j.error;if(j.ok)t.value=''}).catch(function(){b.disabled=false;m.className='bad';m.textContent='没有存上，请确认手机连着 TopFlow 的无线局域网'})}"
"</script></body></html>";
