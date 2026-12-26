'use strict';
/* TopFlow 管理后台：公用的部分。页面在 page-*.js。没有框架，也不从外面读任何脚本。SPDX-License-Identifier: MIT */

/* ------------------------------------------------------------ 小工具 */
const $ = (s, r = document) => r.querySelector(s);
const esc = s => String(s ?? '').replace(/[&<>"']/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
const ic = (n, s = 18, cls = '') => `<svg class="${cls}" aria-hidden="true" width="${s}" height="${s}" viewBox="0 0 24 24" fill="none" stroke="currentColor" stroke-width="1.7" stroke-linecap="round" stroke-linejoin="round">${ICONS[n] || ''}</svg>`;
const wait = ms => new Promise(r => setTimeout(r, ms));
const GIB = 2 ** 30, n0 = v => Number(v) || 0;
const trim0 = s => String(s).replace(/\.0$/, '');
const gb = b => b >= 1024 * GIB ? trim0((b / GIB / 1024).toFixed(1)) + ' TB' : b >= GIB ? trim0((b / GIB).toFixed(b >= 100 * GIB ? 0 : 1)) + ' GB' : b >= 1048576 ? Math.round(b / 1048576) + ' MB' : b >= 1024 ? Math.round(b / 1024) + ' KB' : b > 0 ? '不到 1 KB' : '0';
const gbp = b => { const s = gb(b), i = s.lastIndexOf(' '); return b > 0 && b < 1024 ? ['1', 'KB 以内'] : i < 0 ? [s, 'MB'] : [s.slice(0, i), s.slice(i + 1)]; };        /* 数和单位分开 */
const rate = b => { const v = b * 8 / 1e6; return v >= 100 ? v.toFixed(0) + ' Mbps' : v >= 1 ? v.toFixed(1) + ' Mbps' : Math.round(v * 1000) + ' Kbps'; };        /* 字节每秒，三端同一个写法 */
const neg = v => v < 0 ? '−' + -v : String(v ?? '-');
const big = v => n0(v).toLocaleString('en-US');
const bytes = s => new TextEncoder().encode(s).length;
const two = a => n0(a?.[0]) + n0(a?.[1]);
const p2 = v => String(v).padStart(2, '0');
const D = t => new Date(t * 1000), sameDay = (a, b) => a.toDateString() === b.toDateString();
const hm = t => { const d = D(t); return `${p2(d.getHours())}:${p2(d.getMinutes())}`; };
const when = t => { if (!t) return '-'; const d = D(t), n = new Date(), y = new Date(n - 864e5); return (sameDay(d, n) ? '今天 ' : sameDay(d, y) ? '昨天 ' : `${d.getFullYear() !== n.getFullYear() ? d.getFullYear() + ' 年 ' : ''}${d.getMonth() + 1} 月 ${d.getDate()} 日 `) + hm(t); };
const long = s => { s = Math.max(0, Math.round(s)); return s < 60 ? s + ' 秒' : s < 3600 ? Math.round(s / 60) + ' 分钟' : s < 86400 ? `${Math.floor(s / 3600)} 小时${Math.round(s % 3600 / 60) ? ' ' + Math.round(s % 3600 / 60) + ' 分' : ''}` : `${Math.floor(s / 86400)} 天${Math.floor(s % 86400 / 3600) ? ' ' + Math.floor(s % 86400 / 3600) + ' 小时' : ''}`; };
const dur = m => m >= 60 ? `${Math.floor(m / 60)} 小时${m % 60 ? ' ' + m % 60 + ' 分' : ''}` : m + ' 分钟';
const mid = a => { const s = a.filter(x => x > 0).sort((x, y) => x - y); return s.length ? s[s.length >> 1] : 0; };
const low = s => String(s || '').toLowerCase();
const today8 = () => { const d = new Date(); return `${d.getFullYear()}${p2(d.getMonth() + 1)}${p2(d.getDate())}`; };

/* ------------------------------------------------------------ 出口：卡 1 到卡 3 和代理节点 */
const SIMN = ['5G', '4G1', '4G2'], EXN = ['卡 1', '卡 2', '卡 3', '代理节点', '跟随分流'];
const exIdx = s => { const i = SIMN.indexOf(s); return i >= 0 ? i : s === '节点' || s === 'proxy' ? 3 : -1; };
const ex = (i, t) => i < 0 ? esc(t || '-') : `<span class="ex x${i}"><i class="sq"></i>${esc(t || EXN[i])}</span>`;
const exOf = (s, t) => { const i = exIdx(s); return i >= 0 ? ex(i, t) : esc(t || TOT(s)); };
const cardName = id => EXN[exIdx(id)] || id;
/* “国外 → 4G1” 这类走法里，最后真的从哪里出去 */
const viaIdx = v => { const s = String(v || '').split('→').pop().trim(); const i = exIdx(s); return i >= 0 ? i : /拒绝|默认/.test(s) || !s ? -1 : X.px?.nodes?.some(n => n.name === s) ? 3 : -1; };
const viaHtml = v => { const i = viaIdx(v); if (i >= 0) return ex(i); const s = String(v || '').split('→').pop().trim(); return s === '拒绝' ? '<span class="tag bad">拒绝</span>' : s === '默认' ? '默认' : esc(s || '-'); };
/* 分流里的一个去处：5G、4G1、4G2、proxy、direct、block、node:名字，空的是照常 */
const wayText = t => { const i = exIdx(t); return i >= 0 ? EXN[i] : { '': '默认', direct: '默认', DIRECT: '默认', block: '停用', REJECT: '停用' }[t] ?? (t.startsWith('node:') ? t.slice(5) : t); };
const wayHtml = t => { const i = exIdx(t); return i >= 0 ? ex(i) : t.startsWith('node:') || X.px?.nodes?.some(n => n.name === t) ? ex(3, wayText(t)) : esc(wayText(t)); };
/* 这张卡在分流里管什么：把它排在第一的策略组 */
const roleOf = i => { const g = (X.rp?.on ? X.rp.groups : []).filter(g => g.use[0] === (i === 3 ? '节点' : SIMN[i]) || (i === 3 && !g.use.length && g.nodes)).map(g => g.name); return g.slice(0, 2).join('、'); };

/* ------------------------------------------------------------ 和设备说话 */
class Fail extends Error { constructor(msg, kind) { super(msg); this.kind = kind; } }
const KEEP = { get(k) { try { return localStorage.getItem(k) || sessionStorage.getItem(k) || ''; } catch (e) { return ''; } }, set(k, v, here) { try { localStorage.removeItem(k); sessionStorage.removeItem(k); if (v) (here ? sessionStorage : localStorage).setItem(k, v); } catch (e) { /* 浏览器不让存：这次打开期间有效 */ } } };
let token = KEEP.get('tf.token'), S = null, fails = 0;
const X = { prefs: {}, hist: [[], [], []], v: {} };      /* X：另外读的内容；X.v：页面自己的选择 */
async function http(method, path, body, ms = 15000) {
  const c = new AbortController(), t = setTimeout(() => c.abort(), ms);
  try {
    const r = await fetch(path, { method, signal: c.signal, cache: 'no-store', headers: { ...(token ? { authorization: 'Bearer ' + token } : {}), ...(body !== undefined ? { 'content-type': 'application/json' } : {}) }, body: body === undefined ? undefined : JSON.stringify(body) });
    const s = await r.text(); let j = null; try { j = JSON.parse(s); } catch (e) { /* 不是 JSON */ }
    return { status: r.status, j };
  } catch (e) { throw new Fail(c.signal.aborted ? '设备无响应' : '无法连接设备，请检查电脑网络', c.signal.aborted ? 'lost' : 'off'); } finally { clearTimeout(t); }
}
async function ask(method, path, body, ms) {
  const r = await http(method, path, body, ms);
  if (r.status === 401) { if (token) out('登录已过期，请重新登录'); throw new Fail('', 'login'); }
  return r;
}
const reason = j => {
  const e = j?.error || {}, c = e.code || '', m = e.message || '';
  if (typeof e === 'string') return e;
  return { wifi_acl_allow_mode: '请先在原厂网页后台关闭白名单', device_session_expired: '后台登录已失效，请退出后重新登录', operation_busy: '设备正忙，请稍后再试', invalid_parameter: '未保存：设备拒绝该设置' }[c]
    || (m === 'oem_schedule_enabled' ? '请先在原厂网页后台关闭定时重新启动' : m === 'device_clock_unavailable' ? '设备时间未校准，请联网后重试' : m.includes('dBm policy') ? '已设置固定功率，请先恢复原厂设置' : m.includes('reload failed') ? '已保存，但无线局域网未重新启动，请重新启动设备' : '操作失败，请重试');
};
const get = async (path, ms = 9000) => { const r = await ask('GET', path, undefined, ms); if (r.status !== 200) throw new Fail(r.j ? reason(r.j) : '无法读取'); return r.j; };
const post = async (path, body = {}, ms = 20000) => { const r = await ask('POST', path, body, ms); if (r.status !== 200) throw new Fail(reason(r.j)); return r.j; };
async function control(action, params = {}, ms = 30000) { const r = await ask('POST', '/admin/control', { action, params }, ms); if (r.status !== 200 || !r.j?.ok) throw new Fail(reason(r.j)); return r.j.result || {}; }
async function ubus(service, method, args = {}) { const r = await ask('POST', '/admin/ubus', { service, method, args }, 15000); if (r.status !== 200) throw new Fail(reason(r.j)); return r.j?.result || {}; }
const web = (way, url, o = {}) => post('/admin/fetch', { way, url, ...o }, (o.secs || 12) * 1000 + 6000);
const webJ = async (way, url, o) => { const r = await web(way, url, o); let j = null; try { j = JSON.parse(r.body); } catch (e) { /* 不是 JSON */ } if (!j) throw new Fail(r.err ? r.why : '对方未返回结果'); return j; };

/* ------------------------------------------------------------ 读什么 */
const AP = ['main_2g', 'main_5g', 'guest_2g', 'guest_5g'];
const apOf = o => o?.ssid ? { ssid: o.ssid, key: o.encryption === 'none' ? '' : o.key || '', enc: o.encryption || '', on: o.disabled !== '1', hidden: o.hidden === '1' } : null;
const load = {
  async dev() { X.dev = await get('/dev'); },
  async px() { X.px = await get('/proxy'); X.lan = await get('/lan'); },
  async rp() { X.rp = await get('/proxy/rp'); },
  async sp() { X.sp = await get('/split'); },
  async sms() { X.sms = await get('/sms'); X.smsc = X.sms.cards; smsAt = Date.now(); },
  async conns() { X.conns = await get('/proxy/rp/conns'); },
  async care() { X.care = await get('/care'); },
  async guard() { X.guard = await get('/guard'); },
  async sum() { X.sum = await get('/stats?part=summary'); },
  async qual() { X.qual = await get('/stats?part=quality'); },
  async cells() { X.cells = await get('/stats?part=cells'); },
  async nbr() { X.nbr = await get('/stats?part=nbr'); },
  async speeds() { X.speeds = await get('/stats?part=speeds'); },
  async sites() { X.sites = await get('/stats?part=sites'); },
  async rank() { X.rank = await get('/stats?part=rank&per=' + (X.v.per || 'today')); },
  async rankt() { X.rankt = await get('/stats?part=rank&per=today'); },
  async cards() { X.cards = await Promise.all(SIMN.map(id => get('/stats?part=card&id=' + id))); },
  async month() { X.month = await get('/stats?part=month' + (X.v.m ? '&m=' + X.v.m : '')); },
  async log() { X.log = await get('/dev/log'); },
  async sta() { X.sta = (await get('/dev/clients')).list || []; },
  async esim() { const l = X.esl || 0, r = await get('/esim?line=' + SIMN[l]); if (l === (X.esl || 0)) X.esim = r; },
  async sys() { const r = await get('/admin/sys', 12000); netRate(r); X.sys = r; },
  async routes() { X.routes = await get('/admin/routes', 15000); },
  async dns() { X.dns = await get('/admin/dns', 14000); },
  async own() { const r = await get('/admin/own'); X.own = { block: r.block || [], allow: r.allow || [] }; },
  async core() { X.core = await get('/admin/core'); },
  async logs() { X.logs = await get('/admin/logs', 15000); },
  async store() { X.store = await get('/admin/data'); },
  async tool() { X.tool = await get('/admin/tool'); },
  async update() { X.update = await get('/admin/update'); },
  async remote() { X.remote = await get('/remote'); },
  async keys() { X.keys = await get('/admin/keys'); },
  async ips() { X.ips = await get('/admin/ips'); },
  async batch() { X.batch = await get('/admin/batch'); },
  async rec() { X.rec = await get('/admin/recovery'); },
  async charge() { X.charge = await control('battery.charge_protection.status'); },
  async nat() { X.nat = (await control('nat.status')).last; },
  async sim() {
    const a = await ubus('zwrt_zte_mdm.api', 'get_sim_info'), b = await ubus('zwrt_zte_mdm.api', 'get_v3t_sim_info').catch(() => ({}));
    const d = v => v === '0' || v === 0 ? 0 : v === '1' || v === 1 ? 1 : -1; let m = d(a.st_slot); if (m < 0) m = { 1: 0, 2: 1 }[a.current_sim_slot] ?? -1;
    X.sim = [m, d(b.v3t_2_st_slot), d(b.v3t_1_st_slot)];
  },
  async wifi() {
    const w = await control('wifi.status'), ap = { main_2g: apOf(w.main_2g), main_5g: apOf(w.main_5g) };
    for (const s of ['guest_2g', 'guest_5g']) ap[s] = apOf((await ubus('uci', 'get', { config: 'wireless', section: s }).catch(() => ({}))).values);
    const g = await control('wifi.guest.status').catch(() => null);
    if (g) for (const x of g.guests || []) if (ap[x.section] && typeof x.enabled === 'boolean') ap[x.section].on = x.enabled;
    X.ap = ap; X.guest = g; X.wstate = await control('wifi.state').catch(() => X.wstate);
  },
  async radio() { const c = await control('wireless.config'), w = await control('wifi.state').catch(() => ({})), p = await control('wifi.txpower.status').catch(() => ({})); X.wstate = w.radios ? w : X.wstate; const o = {}; for (const b of ['2g', '5g']) { const r = c.radios?.[b] || {}, q = (w.radios || []).find(x => x.band === b) || {}; o[b] = { ch: r.channel === 'auto' ? 0 : n0(r.channel), chs: r.supported_channels || [], w: q.width, ws: q.widths || [], pct: p[b]?.percent ?? -1 }; } X.radio = o; },
};
/* 网卡的速度：两次读数之差 */
function netRate(r) { const o = X.sys; if (!o || r.ms <= o.ms) return; for (const i of r.ifs) { const w = o.ifs.find(x => x.name === i.name); if (w) { i.down = Math.max(0, (i.rx - w.rx) * 1000 / (r.ms - o.ms)); i.up = Math.max(0, (i.tx - w.tx) * 1000 / (r.ms - o.ms)); } } }
const tried = {};
async function need(k) { try { await load[k](); tried[k] = 1; } catch (e) { tried[k] = -1; if (e.kind === 'login') return; } paint(); }
const reading = k => k && tried[k] < 0 ? `<div class="blank">${ic('warn', 24)}<b>此部分无法读取</b>读取失败，将自动重试。</div>` : '<div class="blank">正在载入</div>';
const blank = (i, t, s = '', b = '') => `<div class="blank">${ic(i, 26)}<b>${t}</b>${s}${b ? '<br>' + b : ''}</div>`;

/* ------------------------------------------------------------ 提示、弹出层 */
let toastTimer, sheetClose = null, busy = '';
function toast(t) { if (!t) return; const e = $('#toast'); e.innerHTML = `<span>${esc(t)}</span>`; e.classList.add('on'); clearTimeout(toastTimer); toastTimer = setTimeout(() => e.classList.remove('on'), Math.max(2400, t.length * 130)); }
/* fields: [{k,label,value,type,hint,rows,opts:[[值,字]],max(字节)}]；返回 {k:值} 或 null。html：放在表单上面的内容 */
function sheet({ title, text = '', html = '', fields = [], yes = '完成', no = '取消', danger = false, wide = false, check }) {
  if (sheetClose) sheetClose(null);
  return new Promise(done => {
    const v = document.createElement('div'), last = document.activeElement; v.className = 'veil';
    v.innerHTML = `<form class="dlg${wide ? ' wide' : ''}" role="dialog" aria-modal="true" aria-label="${esc(title)}"><h2>${esc(title)}</h2>${text ? `<p>${esc(text)}</p>` : ''}${html}${fields.map(f => `<${f.radio ? 'div' : 'label'} class="field"><span>${esc(f.label)}</span>${f.radio ? `<input type="hidden" data-f="${f.k}"><div class="rads">${f.radio.map(([a, b]) => `<label><input type="radio" name="r-${f.k}" data-r="${f.k}" value="${esc(a)}">${b}</label>`).join('')}</div>` : f.opts ? `<select data-f="${f.k}">${f.opts.map(([a, b]) => `<option value="${esc(a)}">${esc(b)}</option>`).join('')}</select>` : f.rows ? `<textarea rows="${f.rows}" data-f="${f.k}" placeholder="${esc(f.hint || '')}"></textarea>` : `<input data-f="${f.k}" type="${f.type || 'text'}"${f.type === 'number' ? ' step="any"' : ''} autocomplete="off" spellcheck="false" placeholder="${esc(f.hint || '')}">`}</${f.radio ? 'div' : 'label'}>`).join('')}<div class="err" hidden></div><div class="acts">${no ? `<button class="btn" type="button" data-no>${esc(no)}</button>` : ''}${yes ? `<button class="btn fill${danger ? ' danger' : ''}" type="submit">${esc(yes)}</button>` : ''}</div></form>`;
    const form = v.firstChild, err = $('.err', v), val = {};
    fields.forEach(f => { $(`[data-f="${f.k}"]`, v).value = f.value ?? ''; });
    v.querySelectorAll('[data-r]').forEach(e => { const h = $(`[data-f="${e.dataset.r}"]`, v); e.checked = e.value === String(h.value); e.onchange = () => { h.value = e.value; }; });
    sheetClose = r => { sheetClose = null; v.remove(); last?.focus?.(); done(r); };
    form.onsubmit = e => {
      e.preventDefault(); let bad = '';
      for (const f of fields) { val[f.k] = $(`[data-f="${f.k}"]`, v).value; if (f.max && bytes(val[f.k]) > f.max) bad ||= `${f.label}最多 ${f.max} 位，一个汉字占 3 位`; }
      bad ||= check?.(val) || ''; if (bad) { err.textContent = bad; err.hidden = false; return; }
      sheetClose(val);
    };
    if ($('[data-no]', v)) $('[data-no]', v).onclick = () => sheetClose(null);
    v.onpointerdown = e => { if (e.target === v) sheetClose(null); };
    v.onkeydown = e => { if (e.key === 'Escape') sheetClose(null); if (e.key === 'Tab') { const l = [...v.querySelectorAll('button,input,select,textarea')], a = document.activeElement; if (e.shiftKey && a === l[0]) { e.preventDefault(); l[l.length - 1].focus(); } else if (!e.shiftKey && a === l[l.length - 1]) { e.preventDefault(); l[0].focus(); } } };
    document.body.append(v); ($('[data-r]:checked', v) || $('[data-f]:not([type=hidden])', v) || $('[type=submit]', v) || $('button', v))?.focus();
  });
}
const sure = (title, text, yes, danger) => sheet({ title, text, yes, danger });
async function job(what, f, ok) {
  if (busy) { toast('上一操作尚未完成'); return false; }
  busy = what; paint(); let good = false;
  try { const r = await f(); good = true; toast(typeof ok === 'function' ? ok(r) : ok); }
  catch (e) { if (e.kind === 'lost') toast('设备无响应，请稍后查看结果'); else if (e.kind !== 'login') toast(e.message); }
  busy = ''; await tick(true); paint(); return good;
}
/* 选一个文件。选择框要放在网页里：没放进去的，Safari 会在选文件时收走它，选完没有任何反应 */
function pickFile(accept, then) {
  $('#pick')?.remove(); const i = document.createElement('input'); i.id = 'pick'; i.type = 'file'; i.accept = accept; i.tabIndex = -1; i.setAttribute('aria-hidden', 'true');
  i.onchange = () => { const f = i.files[0]; i.remove(); if (f) then(f); }; i.oncancel = () => i.remove(); document.body.append(i); i.click();
}
const step = t => { if (t && t !== busy) { busy = t; paint(); } };
/* 设备上一步步做的事：等它做完 */
async function follow(read, state, most, dismiss) {
  const end = Date.now() + most;
  for (;;) { const s = state(); if (!s.running) { if (s.error) { dismiss?.().catch(() => { }); throw new Fail(s.error); } return; } step(s.step); await wait(1000); if (Date.now() > end) throw new Fail('设备仍在处理，请稍后查看'); try { await read(); } catch (e) { if (e.kind === 'login') throw e; } }
}
const devPost = async (path, body) => { X.dev = await post('/dev/' + path, body, 25000); };
const devJob = (what, path, body, ok, most = 240000) => job(what, async () => { const was = X.dev?.job?.id; await devPost(path, body); if (was != null && X.dev.job.id === was) return; await follow(load.dev, () => ({ running: X.dev.job.state === 'running', step: X.dev.job.step, error: X.dev.job.state === 'failed' ? X.dev.job.error || '操作失败' : '' }), most, () => post('/dev/dismiss')); }, ok);
const pxPost = async (path, body) => { const r = await post('/proxy/' + path, body); X.px = r; return r; };
const pxJob = (what, path, body, ok) => job(what, async () => { await pxPost(path, body); await follow(load.px, () => ({ running: !!X.px.job?.kind, step: X.px.job?.step, error: X.px.job?.error }), 150000, () => post('/proxy/dismiss')); if (X.px.error) throw new Fail(X.px.error); }, ok);
const rpPost = async (path, body) => { const r = await post('/proxy/rp/' + path, body, 45000); X.rp = r; return r; };
const rpJob = (what, path, body, ok) => job(what, async () => { await rpPost(path, body); await follow(load.rp, () => ({ running: !!X.rp.job?.kind, step: X.rp.job?.step, error: X.rp.job?.error }), 150000, () => post('/proxy/dismiss')); }, ok);
/* 分流：设备上的 /split，一处管三种分法、每一类走哪里、个别设备 */
const spJob = (what, path, body, ok) => job(what, async () => { X.sp = await post('/split/' + path, body, 45000); await follow(load.sp, () => ({ running: !!X.sp.job?.kind, step: X.sp.job?.step, error: X.sp.job?.error }), 150000, () => post('/proxy/dismiss')); }, ok);
/* 三张卡的短信：卡 1 的在系统里，卡 2、卡 3 的在各自的 4G 模块里。模块慢，发一条最多要 40 秒 */
const smsPost = async (what, body) => { try { return await post('/sms/' + what, body, 60000); } finally { await load.sms().catch(() => { }); } };
const smsNew = () => n0(S?.sms?.unread) + (X.smsc || []).reduce((a, c) => a + (c.card === '5G' ? 0 : n0(c.unread)), 0);
const lanPost = async (path, body) => { X.lan = await post('/lan/' + path, body); };
const carePost = async (path, body) => { X.care = await post('/care/' + path, body); return X.care; };
const statPost = (path, body) => post('/stats/' + path, body);
const cut = async f => { try { return await f(); } catch (e) { if (e.kind !== 'lost' && e.kind !== 'off') throw e; return null; } };
/* WiFi 重启：这台电脑自己也可能断开，等它回来 */
async function settle(most = 150000) { const end = Date.now() + most; await wait(4000); while (Date.now() < end) { try { const w = await control('wifi.state', {}, 4000); X.wstate = w; if (!w.busy) return true; } catch (e) { if (e.kind === 'login') throw e; } await wait(2500); } return false; }
async function savePrefs(o) { X.prefs = { ...X.prefs, ...o }; await post('/admin/prefs', X.prefs); }

/* ------------------------------------------------------------ 状态怎么看（和 App、屏幕一样） */
const dbm = m => n0(m?.nr_rsrp) || n0(m?.lte_rsrp);
const rsrpOk = v => { v = n0(v); return v < 0 && v > -150 ? v : 0; }, badNet = t => /no_service|limit/i.test(t || '');       /* 0、32767、-32768 都是没读到 */
/* 设备给的状态先理顺：cards 是 topflow-linkd 自己读的（原厂的服务停了，状态里是旧值；不查 4G 模块时是空的） */
function tidy(s, cards) {
  const m = s.modems || [], n = s.net, old = !!cards?.[0]?.net;
  m.forEach((c, i) => { const own = cards?.[i]?.net; if (own) { c.net = { ...c.net, ...own }; if (!i) { const none = own.type ? {} : { type: '', band: '', nr_band: '' }; Object.assign(c.net, none); Object.assign(n, own, none, { bars: 0 }); } } });
  for (const x of [n, ...m.map(c => c.net)]) if (x) { x.nr_rsrp = rsrpOk(x.nr_rsrp); x.lte_rsrp = rsrpOk(x.lte_rsrp); if (/^inter(national|nal)$/i.test(x.roaming || '')) x.roaming = 'Roaming'; }
  const off = w => w && !/(^|_)connected/.test(w);
  s.reach = m.map((c, i) => off(c.wwan?.status) ? 0 : cards?.[i]?.up === 1 ? cards[i].reach : cards?.[i]?.up === 0 ? 0 : -1);       /* 1：一分钟内通过这张卡连上过互联网 */
  const now = m[0]?.net; if (!now) return s;
  if (badNet(n.type) && s.reach[0] === 1) n.type = badNet(now.type) ? '' : now.type || '';       /* 能上网，就不是无服务 */
  if (!old && !/no_service/i.test(n.type || '') && !now.nr_rsrp && !now.lte_rsrp) for (const k of ['nr_rsrp', 'lte_rsrp', 'nr_rsrq', 'lte_rsrq', 'nr_snr', 'lte_snr', 'nr_pci', 'lte_pci', 'band']) if (n[k]) now[k] = n[k];
  return s;
}
/* 没连上：基带说无服务，或者什么都没说也没有信号，才写无服务 */
const offWord = (t, v) => /no_service/i.test(t || '') || (v >= 0 && !t) ? '无服务' : '未连接';
const noRead = i => S.reach?.[i] === 1 && !dbm(S.modems?.[i]?.net) && !noCard(S.modems[i].sim?.state) && (!line(i) || use(line(i)));       /* 能上网，只是信号没读到 */
const level = v => v >= -80 ? 3 : v >= -90 ? 2 : v >= -105 ? 1 : 0, WORD = ['差', '中', '良', '优'], LIT = [1, 3, 4, 5];
function oper(net, plmn) {
  const raw = net?.operator || '', p = String(plmn || net?.plmn || ''), mcc = net?.mcc || n0(p.slice(0, 3)), mnc = net?.mcc ? net.mnc : n0(p.slice(3)), t = raw.toLowerCase().replace(/[^a-z0-9]/g, '');
  if (mcc === 460) { if ([0, 2, 4, 7, 8, 13].includes(mnc)) return '中国移动'; if ([1, 6, 9, 10].includes(mnc)) return '中国联通'; if ([3, 5, 11, 12].includes(mnc)) return '中国电信'; if (mnc === 15) return '中国广电'; }
  if (!/hongkong|hk|macau/.test(t)) for (const [k, v] of [[/chinamobile|cmcc/, '中国移动'], [/chinaunicom|cucc|chnunicom|chncu/, '中国联通'], [/chinatelecom|ctcc|chnct/, '中国电信'], [/chinabroadnet|chnbn/, '中国广电']]) if (k.test(t)) return v;
  return raw;
}
/* 运营商图标（logos.js，和屏幕、App 同一套）：有图标就不写名字，没有的才写。图标用到时读一次，记在 OPURL 里，重画时不闪 */
const opLogo = (net, plmn) => {
  const p = String(plmn || net?.plmn || '').replace(/\D/g, ''), mcc = net?.mcc || n0(p.slice(0, 3)), mnc = net?.mcc ? net.mnc : n0(p.slice(3));
  if (mcc) return OPNET[mcc + ' ' + mnc] || '';
  const t = low(net?.operator || '').replace(/[^a-z0-9]/g, ''), n = oper(net);
  return { 中国移动: 'china-mobile', 中国联通: 'china-unicom', 中国电信: 'china-telecom', 中国广电: 'china-broadnet' }[n] || (/cmhk|chinamobile/.test(t) ? 'china-mobile' : /smartone/.test(t) ? 'smartone' : /csl/.test(t) ? 'csl' : t && Object.keys(OPL).find(k => k.replace(/-/g, '') === t) || '');
};
const OPURL = {};
function opFile(k, dark) {
  const f = dark && OPL[k][1] ? k + '-d' : k;
  if (OPURL[f] === undefined) {
    OPURL[f] = '';
    fetch(`/admin/op-${f}.png`).then(r => r.ok ? r.blob() : Promise.reject()).then(b => { const r = new FileReader(); r.onload = () => { OPURL[f] = r.result; document.querySelectorAll(`[data-op="${f}"]`).forEach(i => i.setAttribute(i.localName === 'image' ? 'href' : 'src', r.result)); }; r.readAsDataURL(b); }).catch(() => { delete OPURL[f]; });
  }
  return f;
}
function opImg(k, name, h = 20) {
  const f = opFile(k, isDark());
  return `<img class="opl" data-op="${f}"${OPURL[f] ? ` src="${OPURL[f]}"` : ''} alt="${esc(name)}" title="${esc(name)}" width="${Math.round(h * OPL[k][0])}" height="${h}">`;
}
const opTag = (net, plmn, h) => { const k = net?.operator || plmn ? opLogo(net, plmn) : '', n = oper(net, plmn); return k ? opImg(k, n, h) : esc(n); };
/* 这张卡自己的运营商，看 IMSI 开头几位；漫游时和正在使用的网络不是一家。读不到 IMSI 就按网络算。i: 0 到 2 */
const MNC3 = /^(302|31[0-6]|33[048]|34[2468]|35[02468]|36[056]|37[46]|405|441|502|708|71[04]|722|73[28]|750)/;      // 网络号有三位数的国家和地区
function own(i) {
  const m = S.modems?.[i], net = i ? m?.net : S.net, n = net && { operator: net.operator, mcc: net.mcc, mnc: net.mnc, plmn: m?.net?.plmn || net.plmn }, q = String(m?.sim?.imsi || ''), mcc = n0(q.slice(0, 3));
  if (!n || noCard(m?.sim?.state) || !/^\d{14,}$/.test(q)) return n;
  for (const l of MNC3.test(q) ? [6, 5] : [5]) { const mnc = n0(q.slice(3, l)), k = mcc + ' ' + mnc; if (OPNET[k] || OPNAME[k]) return { operator: OPNAME[k] || OPNET[k], mcc, mnc }; }
  return mcc === 460 || mcc === (n.mcc || n0(String(n.plmn || '').slice(0, 3))) ? n : { operator: '未知运营商', mcc, mnc: 0 };
}
/* 漫游时正在使用的网络，不在漫游为空 */
const roamOn = i => { const n = i ? S.modems?.[i]?.net : S.net; return n?.roaming === 'Roaming' ? oper(n, S.modems?.[i]?.net?.plmn) : ''; };
/* 查 IP 得到的公司名：认得出是运营商的换成图标，机房和别的公司照样写字 */
const ORG = [[/^china ?mobile|cmnet|^cmi\b|^cmhk/, 'china-mobile'], [/^china ?unicom|china169|^cncgroup/, 'china-unicom'], [/^china ?telecom|^chinanet/, 'china-telecom'], [/^china ?broadnet|broadcasting network/, 'china-broadnet'], [/^rogers/, 'rogers'], [/^telus/, 'telus'], [/^bell (canada|mobility)/, 'bell'], [/^videotron/, 'videotron'], [/^freedom mobile/, 'freedom'], [/^sasktel|^saskatchewan tele/, 'sasktel'],
  [/^(hkt|csl)\b|^hong kong tele|pccw/, 'csl'], [/^smartone/, 'smartone'], [/^hutchison|^three\b/, 'three'], [/^ctm\b|companhia de telecomunicacoes de macau/, 'ctm'], [/^chunghwa/, 'chunghwa-telecom'], [/^at&t|^att[- ]/, 'att'], [/^verizon|^cellco/, 'verizon'], [/^t-?mobile/, 'tmobile'], [/^softbank/, 'softbank'], [/^rakuten mobile/, 'rakuten-mobile'], [/^sk telecom/, 'sk-telecom'], [/^(korea telecom|kt corp)/, 'kt'], [/^lg ?u\+|^lg uplus|^lg powercomm/, 'lg-uplus'],
  [/^singtel|^singapore telecom/, 'singtel'], [/^starhub/, 'starhub'], [/^m1 (ltd|limited|net)/, 'm1'], [/^vodafone/, 'vodafone'], [/^orange (s\.?a|pol|esp|bel)/, 'orange'], [/^telstra/, 'telstra'], [/^optus|^singtel optus/, 'optus'], [/^true (internet|move|corp)/, 'true'], [/^viettel/, 'viettel'], [/^telefonica/, 'movistar'], [/^swisscom/, 'swisscom']];
const orgLogo = org => { const t = low(org || '').replace(/^as\d+\s*/, ''), k = ORG.find(([r]) => r.test(t))?.[1]; return k && OPL[k] ? k : ''; };
const opOrg = (org, words) => { const k = orgLogo(org); return k ? opImg(k, org, 20) + (words ? ' ' + esc(org) : '') : esc(org || '-'); };
const isUp = w => /connected/.test(w?.status || '') && !/disconnected/.test(w?.status || '');
const noCard = s => !s || /absent|no_sim|undetected/.test(s);
/* 制式只写 3G、4G、5G、5G+，和屏幕、App 一样：三个以上 5G 载波，或者加起来超过 100 MHz，算 5G+ */
const unreg = n => /limit/i.test(n?.type || '');       /* 有信号，但没有运营商让这张卡接入；不认识的词不当成 3G */
const GEN = n => {
  const t = String(n?.type || '').toUpperCase();
  if (!t) return ''; if (t === 'NO_SERVICE') return '无服务'; if (unreg(n)) return '未注册';
  if (/SA|ENDC|EN-DC|NR|5G/.test(t)) { const cc = String(n.nrca || '').split(';').map(x => n0(x.split(',')[5])).filter(b => b > 0), bw = n0(n.nr_bw) + cc.reduce((a, b) => a + b, 0); return (n0(n.nr_bw) > 0) + cc.length >= 3 || bw > 100 ? '5G+' : '5G'; }
  return /LTE|4G/.test(t) ? '4G' : /GSM|EDGE|GPRS|2G/.test(t) ? '2G' : /3G|CDMA|UMTS|HSPA|HSDPA|HSUPA|EV-?DO|DC/.test(t) ? '3G' : /^LTE BAND/.test(n.band || '') && n0(n.lte_rsrp) < 0 ? '4G' : '';
};
const bandOf = n => n0(n.nr_rsrp) || (!n0(n.lte_rsrp) && n.nr_band) ? n.nr_band || '5G' : String(n.band || '').replace('LTE BAND ', 'B') || '-';
const line = i => X.dev?.lines?.[i], use = l => !!l && l.on && l.card !== false;
/* 一张卡现在的样子，给所有页面用 */
function sim(i) {
  const m = S?.modems?.[i], n = m?.net || {}, src = i === 0 ? S.net : n, nr = n0(n.nr_rsrp), v = dbm(n), l = line(i), q = X.sum?.quality?.[i], a = X.dev?.accounts?.[i], none = noCard(m?.sim?.state);
  const on = l ? use(l) && l.up === 1 : isUp(m?.wwan);
  return { i, m, v, on, none, nr: !!nr, lv: v < 0 ? level(v) : -1, op: none ? '' : oper(own(i)), opx: none ? '' : opTag(own(i)), roam: none ? '' : roamOn(i), type: none ? '' : GEN(i ? n : { ...S.net, type: unreg(S.net) ? S.net.type : n.type || S.net.type }), band: v < 0 || on ? bandOf(i ? n : { ...n, nr_band: S.net.nr_band }).replace(/^-$/, '') : '', sinr: v < 0 ? n0(nr ? src.nr_snr : src.lte_snr) : null, rsrq: v < 0 ? n0(nr ? n.nr_rsrq : n.lte_rsrq) : null, pci: nr ? n.nr_pci : n.lte_pci, rtt: q?.now_rtt > 0 ? q.now_rtt : 0, rx: n0(m?.traffic?.rx_speed), tx: n0(m?.traffic?.tx_speed), plan: n0(a?.plan), used: n0(a?.used), acc: a, avail: q?.minutes ? q.avail : null,
    st: none ? '未安装 SIM 卡' : l?.card === false ? '号码已停用' : l?.on === false ? '蜂窝数据已关闭' : !i && /no_service/i.test(S.net.type || '') ? '无服务' : !i && unreg(S.net) ? '未注册' : on ? '在线' : offWord((i ? n : S.net).type, v) };
}
const node = () => { const x = X.px; return x?.on && x.nodes?.length ? x.nodes.find(n => n.name === (x.now || x.chosen)) || null : null; };
const devOf = mac => S?.clients?.list?.find(c => low(c.mac) === low(mac));
const devName = (mac, ip) => devOf(mac)?.name || S?.clients?.list?.find(c => c.ip === ip)?.name || X.care?.devices?.find(d => low(d.mac) === low(mac))?.name || ip || mac || '-';
const TOT = p => ({ DIRECT: '默认', REJECT: '拒绝', '5G': '卡 1', '4G1': '卡 2', '4G2': '卡 3', '节点': '代理节点' }[p] || p || '');
function alerts() {
  const a = [], s = S.sim || {}, p = S.thermal?.protection || {}, b = S.battery, st = s.modem_state || '';
  if (p.active) a.push([p.network_restricted ? '设备过热，已停止联网' : '设备过热，已限速', 'power']);
  if (/waitpin|waitpuk/.test(st)) a.push(['卡 1 已锁定，请在原厂网页后台解锁', 'sim']);
  for (let i = 0; i < 3; i++) { const c = sim(i); if (c.none || !line(i) || !use(line(i))) continue; if (!i && unreg(S.net)) a.push(['卡 1 有信号，但未能注册到网络', 'sim/mobile']); else if (!c.on) a.push([`${EXN[i]} 未联网${c.st === '无服务' ? '，无服务' : !i && S.net.roaming === 'Roaming' && S.net.roaming_allowed === 0 ? '，数据漫游已关闭' : ''}`, !i && c.v < 0 ? 'sim/mobile' : 'sim']); else if (noRead(i)) a.push([`${EXN[i]} 信号读取失败，不影响上网`, 'sim']); if (c.plan > 0 && c.used >= c.plan) a.push([`${EXN[i]} 本期流量已用尽`, 'traffic']); else if (c.plan > 0 && c.used * 100 >= c.plan * (c.acc?.ratio || 80)) a.push([`${EXN[i]} 本期流量剩余 ${gb(c.plan - c.used)}`, 'traffic']); }
  if (b && b.percent > 0 && b.percent <= 15 && !b.charger_connect) a.push([`电量剩余 ${b.percent}%，请充电`, 'power']);
  if (X.sp?.cut) a.push(['分流未运行，已断网', 'split']);
  if (X.esim?.lines?.some(l => l.reboot_needed)) a.push(['重新启动后启用新的 eSIM', 'power/more']);
  for (const v of X.guard?.services || []) if (v.open && !v.blocked) a.push([`第三方服务 ${v.name} 无需密码即可访问`, 'backup']);
  return a;
}

/* ------------------------------------------------------------ 拼页面的零件 */
const page = (title, sub, acts, body) => `<header class="head"><div><h1>${esc(bar2 ? titleOf(where) : title)}</h1>${sub ? `<p>${sub}</p>` : ''}</div>${acts ? `<div class="acts">${acts}</div>` : ''}</header>${bar2 ? `<div class="r wrap">${bar2}</div>` : ''}${body}`;
const card = (title, body, o = {}) => `<section class="card ${o.cls || ''}">${title || o.r ? `<div class="hd"><div>${title ? `<h2>${title}</h2>` : ''}${o.sub ? `<p>${o.sub}</p>` : ''}</div>${o.r || ''}</div>` : ''}${body}</section>`;
const btn = (a, t, o = {}) => `<button type="button" class="btn ${o.cls || ''}" data-a="${esc(a)}"${o.off || (busy && !o.free) ? ' disabled' : ''}>${o.ic ? ic(o.ic, 17) : ''}${esc(t)}</button>`;
const lnk = (a, t, cls = '') => `<button type="button" class="lnk ${cls}" data-a="${esc(a)}">${esc(t)}</button>`;
const go = (p, t) => lnk('go:' + p, t);
const sw = (a, on, label, off) => `<button type="button" class="sw" role="switch" aria-checked="${!!on}" aria-label="${esc(label)}" data-a="${esc(a)}"${off ? ' disabled' : ''}><i></i></button>`;
const seg = (a, list, cur, label = '') => `<div class="seg" role="group"${label ? ` aria-label="${esc(label)}"` : ''}>${list.map(([v, t]) => `<button type="button" data-a="${esc(a + ':' + v)}" class="${String(v) === String(cur) ? 'on' : ''}" aria-pressed="${String(v) === String(cur)}">${esc(t)}</button>`).join('')}</div>`;
const pickl = (a, list, cur, label, cls = 's') => `<select class="${cls}" data-c="${esc(a)}" data-v="${esc(cur)}" aria-label="${esc(label)}">${list.map(([v, t]) => `<option value="${esc(v)}"${String(v) === String(cur) ? ' selected' : ''}>${esc(t)}</option>`).join('')}</select>`;
const chips = (a, list, cur) => `<div class="chips">${list.map(([v, t]) => { const on = cur instanceof Set ? cur.has(v) : String(v) === String(cur); return `<button type="button" data-a="${esc(a + ':' + v)}" class="${on ? 'on' : ''}" aria-pressed="${on}">${esc(t)}</button>`; }).join('')}</div>`;
const tag = (t, k = '', i = '') => `<span class="tag ${k}">${i ? ic(i, 13) : ''}${esc(t)}</span>`;
const kv = (k, v, sub = '') => `<div class="kv"><div>${k}${sub ? `<span class="sub">${sub}</span>` : ''}</div><div class="vv">${v}</div></div>`;
const kvs = (...r) => `<div>${r.join('')}</div>`;
const swr = (a, t, sub, on, off) => kv(esc(t), sw(a, on, t, off), esc(String(sub ?? '').replace(/^已(打开|关闭)([，·\s]+|$)/, '')));        /* 开关已经说了的，下面不再说一遍 */
const bar = (p, i = -1, over) => `<div class="bar ${i >= 0 ? 'x' + i : ''}${over ? ' over' : ''}"><i style="width:${Math.min(100, Math.max(0, n0(p))).toFixed(1)}%"></i></div>`;
const sigbars = (lv, i, s = 26) => `<span class="sig x${i}" role="img" aria-label="信号 ${lv < 0 ? '无' : WORD[lv]}">${[0, 1, 2, 3, 4].map(k => `<i class="${lv >= 0 && k < LIT[lv] ? '' : 'un'}" style="height:${Math.round(s * (k + 2) / 6)}px"></i>`).join('')}</span>`;
/* heads: ['名称', {t:'今日', n:1}]，n 靠右；rows: 每行一个数组，或 {c:[…], a:点了做什么, on, off} */
/* 分页：一页 10 项，只多一两项的不分。翻到第几页记在 X.pg；选中的那项换了，就翻到它那一页。o.all: 不分（一行是一个属性的表） */
const PER = 10; let pgN = {};
function pager(key, rows, o = {}) {
  const size = o.size || PER; if (o.all || X.printing || rows.length <= size + 2) return [rows, ''];
  const k = pgN[key] = (pgN[key] || 0) + 1, id = where + '.' + (X.v['t_' + where] || '') + '.' + key + '.' + k, g = (X.pg ||= {})[id] ||= { p: 1, on: '' }, n = Math.ceil(rows.length / size), at = rows.findIndex(r => r.on && r.a), on = at < 0 ? '' : rows[at].a;
  if (on !== g.on) { g.on = on; if (on) g.p = Math.floor(at / size) + 1; }
  const p = Math.min(g.p, n), show = [...new Set([1, p - 1, p, p + 1, n, ...(p === 1 ? [3] : []), ...(p === n ? [n - 2] : [])])].filter(x => x > 0 && x <= n).sort((a, b) => a - b);
  const b = (x, t, label, off, cls = '') => `<button type="button" class="${cls}" data-a="${esc(`pg:${x}:${id}`)}" aria-label="${label}"${off ? ' disabled' : ''}${cls ? ' aria-current="page"' : ''}>${t}</button>`;
  return [rows.slice((p - 1) * size, p * size), `<nav class="pgr" aria-label="分页"><span class="dim sm">共 ${rows.length} ${o.unit || '项'}</span><div>${b(p - 1, ic('right', 16), '上一页', p === 1)}${show.map((x, i) => (i && x - show[i - 1] > 1 ? '<span class="dim">…</span>' : '') + b(x, x, `第 ${x} 页`, false, x === p ? 'on' : '')).join('')}${b(p + 1, ic('right', 16), '下一页', p === n)}</div></nav>`];
}
const pgTop = () => { for (const g of Object.values(X.pg || {})) g.p = 1; };      /* 换了筛选 */
/* 不是表格的长列表。list 里每项 {h: 内容, a, on}，或者直接是内容 */
const paged = (key, list, o = {}) => { const [l, nav] = pager(key, list, o), h = l.map(x => x.h ?? x).join(''); return (o.wrap ? o.wrap(h) : h) + nav; };
/* 一页里分几块，一次看一块。list: [[名字, 标题, 内容]]，内容为空的不列出来；more: 和切换放在同一行的 */
const curSec = (k, list) => list.find(x => x[0] === X.v['s_' + k]) || list[0];
function parts(k, list, more = '') { const l = list.filter(x => x[2]), c = curSec(k, l); if (X.printing) return l.map(x => x[2]).join(''); return `<div class="r wrap secs">${seg('v:s_' + k, l, c[0], '分块')}${more}</div>${c[2]}`; }
function table(heads, all, o = {}) { const [rows, nav] = pager(heads.map(h => h?.t ?? h).join('|'), all, o); return tableOf(heads, rows, o) + nav; }
const tableOf = (heads, rows, o) => !rows.length ? `<div class="blank">${o.none || '暂无记录'}</div>` : `<div class="tw"><table${o.min ? ` style="min-width:${o.min}px"` : ''}><thead><tr>${heads.map(h => `<th class="${h?.n ? 'n' : ''}">${esc(h?.t ?? h)}</th>`).join('')}</tr></thead><tbody>${rows.map(r => { const c = r.c || r; return `<tr class="${r.a ? 'pick' : ''}${r.on ? ' on' : ''}${r.off ? ' offl' : ''}"${r.a ? ` data-a="${esc(r.a)}" tabindex="0"` : ''}>${c.map((x, i) => `<td class="${heads[i]?.n ? 'n' : ''}">${x ?? '-'}</td>`).join('')}</tr>`; }).join('')}</tbody></table></div>`;
const legend = l => `<div class="lg">${l.map(([i, t, v]) => `<span>${ex(i, t)}${v != null ? ` <b>${esc(v)}</b>` : ''}</span>`).join('')}</div>`;
const cell = (t, s) => `<b>${esc(t)}</b>${s ? `<span class="sub">${esc(s)}</span>` : ''}`;
const num = (v, u = '', cls = '') => `<span class="big ${cls}">${esc(v)}</span>${u ? `<span class="unit">${esc(u)}</span>` : ''}`;
const stat = (k, v, u, sub) => `<section class="card"><div class="dim">${esc(k)}</div><div style="margin:6px 0 2px">${num(v, u, 'm')}</div><div class="dim sm">${sub || ''}</div></section>`;

/* ------------------------------------------------------------ 图。每个图的数留在 CH 里，指上去时显示 */
const CH = {};
const nice = m => { if (!(m > 0)) return 1; const p = 10 ** Math.floor(Math.log10(m)), r = m / p; return (r <= 1 ? 1 : r <= 2 ? 2 : r <= 2.5 ? 2.5 : r <= 4 ? 4 : r <= 5 ? 5 : r <= 8 ? 8 : 10) * p; };
/* sets: [{i:出口,n:名字,v:[数或 null]}]，at(k): 第 k 点的时间，o: {h,min,max,unit,xs:[底下的字],fmt} */
function lines(id, sets, at, o = {}) {
  const h = o.h || 200, all = sets.flatMap(s => s.v).filter(x => x != null), lo = o.min ?? 0, hi = o.max ?? (lo + nice(Math.max(...all, o.floor || 0.001) - lo)), n = Math.max(2, ...sets.map(s => s.v.length)), w = 1000, u = o.unit || '', f = o.fmt || (x => trim0(n0(x).toFixed(1)));
  if (!all.length) return `<div class="blank">${o.none || '暂无数据'}</div>`;
  CH[id] = { kind: 'line', sets, at, n, u, f, h };
  const y = v => h - (Math.min(hi, Math.max(lo, v)) - lo) / (hi - lo) * h, ticks = [hi, lo + (hi - lo) / 2, lo];
  const path = v => { let d = '', pen = 0; v.forEach((x, k) => { if (x == null) { pen = 0; return; } d += `${pen ? 'L' : 'M'}${(k * w / (n - 1)).toFixed(1)} ${y(x).toFixed(1)}`; if (!pen && v[k + 1] == null) d += 'h1'; pen = 1; }); return d; };
  return `<div class="plot" data-ch="${id}" style="padding-top:8px">${ticks.map(t => `<span class="y" style="top:${(8 + y(t)).toFixed(0)}px">${esc(f(t))}</span>`).join('')}<svg height="${h}" viewBox="0 0 ${w} ${h}" preserveAspectRatio="none" role="img" aria-label="${esc(o.label || sets.map(s => s.n).join('、') + '变化曲线')}">${ticks.map(t => `<path d="M0 ${y(t)}H${w}" stroke="var(--line)" vector-effect="non-scaling-stroke"/>`).join('')}${sets.map(s => `<path class="x${s.i}" d="${path(s.v)}" fill="none" stroke="var(--x)" stroke-width="2" stroke-linejoin="round" stroke-linecap="round" vector-effect="non-scaling-stroke"/>`).join('')}</svg><div class="xs">${(o.xs || []).map(t => `<span>${esc(t)}</span>`).join('')}</div></div>`;
}
/* cols: [{t:指上去的标题, v:[[出口,数]…]}] */
function columns(id, cols, o = {}) {
  const h = o.h || 170, f = o.fmt || gb, m = nice(Math.max(1, Math.max(0, ...cols.map(c => c.v.reduce((a, x) => a + n0(x[1]), 0))) / (o.div || 1))) * (o.div || 1);
  CH[id] = { kind: 'col', cols, f };
  return `<div class="plot" style="padding-top:8px">${[m, m / 2, 0].map((t, k) => `<span class="y" style="top:${8 + k * h / 2}px">${esc(o.tick ? o.tick(t) : trim0((t / (o.div || 1)).toFixed(t / (o.div || 1) >= 10 || !t ? 0 : 1)))}</span>`).join('')}<div class="cols" data-ch="${id}" style="height:${h}px;border-bottom:1px solid var(--line)" role="img" aria-label="${esc(o.label || '柱状图')}">${cols.map(c => `<i>${c.v.map(([i, v]) => `<s class="x${i}" style="height:${(n0(v) * 100 / m).toFixed(2)}%"></s>`).join('')}</i>`).join('')}</div><div class="xs">${(o.xs || []).map(t => `<span>${esc(t)}</span>`).join('')}</div></div>`;
}
const tipShow = (html, x, y) => { const t = $('#tip'); t.innerHTML = html; t.hidden = false; const r = t.getBoundingClientRect(); t.style.left = Math.min(innerWidth - r.width - 8, Math.max(8, x + 14)) + 'px'; t.style.top = Math.max(8, y - r.height - 12) + 'px'; };
const tipHide = () => { $('#tip').hidden = true; document.querySelectorAll('.plot .cur').forEach(c => c.remove()); };
document.addEventListener('pointermove', e => {
  const p = e.target.closest?.('[data-ch]'), c = p && CH[p.dataset.ch]; if (!c) { if (!$('#tip').hidden) tipHide(); return; }
  if (c.kind === 'line') {
    const s = $('svg', p).getBoundingClientRect(), k = Math.round(Math.min(1, Math.max(0, (e.clientX - s.left) / s.width)) * (c.n - 1));
    let m = $('.cur', p); if (!m) { m = document.createElement('span'); m.className = 'cur'; p.append(m); } m.style.cssText = `left:${s.left - p.getBoundingClientRect().left + k * s.width / (c.n - 1)}px;top:8px;height:${c.h}px`;
    tipShow(`<span class="dim">${esc(c.at(k))}</span>` + c.sets.map(x => `<div>${ex(x.i, x.n)}<b>${x.v[k] == null ? '无' : esc(c.f(x.v[k])) + ' ' + esc(c.u)}</b></div>`).join(''), e.clientX, e.clientY);
  } else {
    const k = [...p.children].indexOf(e.target.closest('.cols>i')), d = c.cols[k]; if (!d) { tipHide(); return; }
    tipShow(`<span class="dim">${esc(d.t)}</span>` + d.v.map(([i, v, n]) => `<div>${ex(i, n)}<b>${esc(c.f(v))}</b></div>`).join(''), e.clientX, e.clientY);
  }
});
addEventListener('scroll', () => { if (!$('#tip').hidden) tipHide(); }, true);

/* ------------------------------------------------------------ 菜单和页面 */
/* 名字、标题、图标、图标颜色的类别（和 tools/palette.py 的 HUE 一致） */
/* 菜单：分组、名称和顺序与屏幕（tools/make_ui.py 的设置页）、App（MENU）相同，tools/check_menu.py 核对。[分组, 短名, [[页面, 名称, 图标, 颜色]], 全名] */
const NAV = [['cell', '蜂窝', [['sim', 'SIM 卡', 'sim', 'sim'], ['traffic', '蜂窝数据用量', 'chart', 'data'], ['rank', '流量排行', 'rank', 'data'], ['sms', '信息', 'mail', 'sms'], ['modem', '基带', 'cpu', 'sim']], '蜂窝网络'],
  ['route', '分流', [['split', '分流', 'split', 'route'], ['proxy', '代理', 'globe', 'route'], ['conns', '连接记录', 'list', 'route'], ['core', '分流引擎', 'core', 'route'], ['routes', '路由与防火墙', 'route', 'route'], ['dns', 'DNS 解析', 'at', 'net']], '分流与代理'],
  ['lan', '无线', [['wifi', '无线局域网', 'wifi', 'wifi'], ['devices', '设备', 'dev', 'wifi'], ['hours', '上网时间', 'clock', 'wifi'], ['block', '广告拦截', 'shield', 'wifi']], '无线局域网与设备'],
  ['check', '检测', [['speed', '测速', 'speed', 'data'], ['quality', '网络质量', 'pulse', 'data'], ['signal', '信号与基站', 'tower', 'net'], ['myip', '我的出口', 'search', 'net'], ['ai', 'AI 可用性', 'bot', 'route'], ['reach', '网络连通', 'link', 'net'], ['leak', '泄露', 'drop', 'net'], ['query', '查询', 'who', 'net']], '网络检测'],
  ['sys', '通用', [['power', '电源与维护', 'power', 'power'], ['backup', '备份与安全', 'save', 'sys'], ['remote', '远程访问', 'link', 'route'], ['update', '软件更新', 'refresh', 'sys'], ['system', '系统与服务', 'cpu', 'sys'], ['store', '数据管理', 'db', 'sys'], ['logs', '日志与诊断', 'bug', 'sys'], ['api', '接口', 'code', 'sys']], '通用']];
/* 搜索：[页面/块, 名称, 在哪里, 别名]。菜单里的页面自动可以搜到，这里写页面里面的功能和页面的别名 */
const DEEP = [
  ['sim/card', 'SIM 卡', '蜂窝网络', '换卡 切换 停用 启用此号码 实体卡 内置卡 套餐'], ['sim/mobile', '蜂窝数据选项', 'SIM 卡', '上网 流量开关'], ['sim/mobile', '数据漫游', 'SIM 卡 > 蜂窝数据选项', '境外 国外 出国'], ['sim/mobile', '网络选择', 'SIM 卡 > 蜂窝数据选项', '搜网 选网 运营商 手动'], ['sim/mobile', '蜂窝数据网络', 'SIM 卡 > 蜂窝数据选项', 'APN 接入点'],
  ['sim/net', '网络模式与频段', 'SIM 卡', '5G 4G SA NSA 锁频 选频'], ['sim/net', '信号优化', 'SIM 卡 > 网络模式与频段', '最快频段 提速 网速慢'], ['sim/multi', '聚合与断线切换', 'SIM 卡', '链路聚合 多卡 叠加 备用卡 断线换卡'], ['sim/esim', '管理 eSIM', 'SIM 卡', '添加 安装 删除 二维码 扫码'],
  ['traffic', '蜂窝数据用量', '蜂窝网络', '流量 套餐 清零日 校准 剩余'], ['month', '月报', '蜂窝数据用量', '每月 报表 流量'], ['rank', '流量排行', '蜂窝网络', '设备 网站 应用 谁在用'], ['sms/list', '信息', '蜂窝网络', '短信 验证码'], ['sms/list', '清空短信', '信息', '删除 全部 短信已满'], ['sms/cmd', '查询流量与话费', '信息', '余额 10086 10010 10001'], ['sms/set', '新短信推送提醒', '信息', 'Bark ntfy 通知'], ['sms/set', '卡 1 无法接收短信时', '信息', '漫游时优先保证短信接收 收不到短信 SA'], ['modem', '基带', '蜂窝网络', '小区锁定 载波聚合 IMEI 天线'],
  ['split', '分流', '分流与代理', '国外 国内 AI 出口 走哪张卡 严格模式'], ['rules', '规则与策略组', '分流', '高级 网址 规则集'], ['proxy', '代理', '分流与代理', '节点 订阅 VPN 翻墙 机场 断线保护'], ['proxy', '节点出站', '代理', '节点使用哪张卡'],
  ['wifi/net', '无线局域网', '无线局域网与设备', 'WiFi 密码 热点 名称 信道 带宽 功率'], ['wifi/guest', '访客网络', '无线局域网', '客人'], ['wifi/guest', 'NFC 快速连接', '无线局域网', '轻触 二维码'], ['devices', '设备', '无线局域网与设备', '屏蔽 拉黑 黑名单 限速 出口'], ['hours', '上网时间', '无线局域网与设备', '家长 孩子 断网 时间安排 时间额度'], ['block', '广告拦截', '无线局域网与设备', '开屏广告 恶意网站 去广告 名单 放行'],
  ['speed', '测速', '网络检测', '网速 定时测速 测速记录'], ['quality/lat', '网络质量', '网络检测', '延迟 丢包 可用率 抖动'], ['quality/out', '断网记录', '网络质量', '掉线'], ['quality/out', 'NAT 类型', '网络质量', '游戏 联机'], ['signal', '信号与基站', '网络检测', '信号检测 信号强度 周边小区 dBm'], ['webrtc', 'WebRTC 泄露', '泄露', ''], ['whois', '域名与归属', '查询', 'whois'], ['ping', '全球测试', '网络连通', 'ping'], ['score', 'IP 详情', '查询', '纯净度检测 可信分'], ['ai', 'AI 可用性', '网络检测', 'Claude ChatGPT'],
  ['power/bat', '电池', '电源与维护', '充电 电量 直供电 优化电池充电'], ['power/cool', '风扇与散热', '电源与维护', '温度 液冷 噪音 发热'], ['power/care', '自动维护', '电源与维护', '断网自动恢复 定时重启'], ['power/more', '重新启动与关机', '电源与维护', '重启 重新拨号'], ['power/more', 'SIM 卡方案', '电源与维护', '场景 在家 外出'], ['power/more', '电源键', '电源与维护', '双击'],
  ['backup', '备份与恢复', '备份与安全', '导出设置 还原'], ['remote', '远程访问', '通用', 'Tailscale 外出'], ['update', '软件更新', '通用', '升级 版本 退回 安装包'], ['system/load', '系统与服务', '通用', 'CPU 处理器 内存'], ['store', '数据管理', '通用', '清除 删除 导出'], ['logs', '日志与诊断', '通用', '抓包 诊断包'], ['update', '阻止系统更新', '软件更新', '中兴 FOTA 自动升级'],
];
/* 名称以它开头的在前，名称里有的其次，别名里有的最后。空格隔开的几个词都要有 */
function finds(q) {
  const w = q.trim().toLowerCase().split(/\s+/), seen = {}; if (!w[0]) return [];
  const all = [...DEEP, ...NAV.flatMap(g => g[2].filter(x => !DEEP.some(d => d[1] === x[1])).map(x => [x[0], x[1], g[3], '']))];
  return all.map(x => { const n = x[1].toLowerCase(), a = `${n} ${x[2]} ${x[3]}`.toLowerCase(); return [!w.every(k => a.includes(k)) ? 9 : n.startsWith(w[0]) ? 0 : w.some(k => n.includes(k)) ? 1 : 2, x]; }).filter(x => x[0] < 9).sort((a, b) => a[0] - b[0]).map(x => x[1]);
}
const pageOf = p => { const k = p.split('/')[0]; return k === 'rules' ? 'split' : OLD[k] || k; };
function findBox() {
  if (sheetClose) sheetClose(null);
  const v = document.createElement('div'), last = document.activeElement; v.className = 'veil top'; let hit = [], at = 0;
  v.innerHTML = `<form class="dlg fd" role="dialog" aria-modal="true" aria-label="搜索功能"><div class="fdi">${ic('search')}<input type="search" placeholder="搜索功能和设置" aria-label="搜索功能和设置" autocomplete="off"></div><div class="fdl"></div></form>`;
  const q = $('input', v), l = $('.fdl', v), draw = () => {
    hit = finds(q.value).slice(0, 12); at = 0;
    l.innerHTML = !q.value.trim() ? '<div class="note">例如“漫游”“APN”“风扇”“限速”。</div>' : !hit.length ? '<div class="blank"><b>无结果</b>请尝试其他关键词。</div>' : hit.map(([p, t, up], i) => { const m = NAV.flatMap(g => g[2]).find(x => x[0] === pageOf(p)); return `<button type="button" class="nv${i ? '' : ' on'}" data-i="${i}"><span class="ic h-${m?.[3] || 'net'}">${ic(m?.[2] || 'gear', 15)}</span><span><b>${esc(t)}</b><span class="sub">${esc(up)}</span></span></button>`; }).join('');
  }, pick = i => { if (!hit[i]) return; sheetClose(); open(hit[i][0]); };
  sheetClose = () => { sheetClose = null; v.remove(); last?.focus?.(); };
  q.oninput = draw; $('form', v).onsubmit = e => { e.preventDefault(); pick(at); }; l.onclick = e => { const b = e.target.closest('[data-i]'); if (b) pick(+b.dataset.i); }; v.onpointerdown = e => { if (e.target === v) sheetClose(); };
  v.onkeydown = e => { if (e.key === 'Escape') sheetClose(); if ((e.key === 'ArrowDown' || e.key === 'ArrowUp') && hit.length) { e.preventDefault(); at = (at + (e.key === 'ArrowDown' ? 1 : hit.length - 1)) % hit.length; [...l.children].forEach((b, i) => b.classList.toggle('on', i === at)); l.children[at].scrollIntoView({ block: 'nearest' }); } };
  document.body.append(v); draw(); q.focus();
}
addEventListener('keydown', e => { if (e.key === '/' && token && !sheetClose && !/^(INPUT|TEXTAREA|SELECT)$/.test(e.target.tagName)) { e.preventDefault(); findBox(); } });
const PAGES = {};       /* 名字: {need:[…], every:毫秒, show(), open()} */
/* 几页并成一页：标题下面多一排切换。PART 是里面的每一页，OLD 是它们以前的网址 */
const PART = {}, OLD = {}; let bar2 = '';
function tabbed(k, list) {
  const id = 't_' + k, cur = () => PART[X.v[id] || list[0][0]];
  for (const [p] of list) if (p !== k) OLD[p] = k;
  PAGES[k] = {
    get need() { return cur().need; }, get every() { return cur().every; }, tick() { cur().tick?.(); }, open() { cur().open?.(); },
    pick(q) { if (q === id) { cur().open?.(); (cur().need || []).forEach(need); scrollTo(0, 0); } else cur().pick?.(q); },
    show() { bar2 = seg('v:' + id, list, X.v[id] || list[0][0], titleOf(k)); try { return cur().show(); } finally { bar2 = ''; } },
  };
}
const DO = {};
let where = 'home', lastHtml = '', held = false, dirty = false;
const groupOf = p => NAV.find(g => g[2].some(x => x[0] === p));
function patch(a, b) {
  const A = [...a.childNodes], B = [...b.childNodes];
  B.forEach((y, i) => {
    const x = A[i];
    if (!x) a.append(y); else if (x.nodeType !== y.nodeType || x.nodeName !== y.nodeName) x.replaceWith(y);
    else if (x.nodeType === 3) { if (x.data !== y.data) x.data = y.data; }
    else {
      for (const t of [...x.attributes]) if (!y.hasAttribute(t.name)) x.removeAttribute(t.name);
      for (const t of y.attributes) if (x.getAttribute(t.name) !== t.value) x.setAttribute(t.name, t.value);
      if (x.dataset?.keep !== undefined) return;             /* 正在填的、自己管自己的 */
      patch(x, y); if (x.nodeName === 'SELECT' && x !== document.activeElement && x.dataset.v !== undefined && x.value !== x.dataset.v) x.value = x.dataset.v;
    }
  });
  A.slice(B.length).forEach(x => x.remove());
}
const isDark = () => { const t = KEEP.get('tf.theme'); return t !== 'light'; };      /* 和屏幕、App 一样默认深色；左下角可以换成浅色 */
const navBtn = ([k, t, i, h = 'net']) => { const u = k === 'sms' ? smsNew() : 0; return `<button type="button" class="nv${where === k ? ' on' : ''}" data-a="go:${k}"${where === k ? ' aria-current="page"' : ''}><span class="ic h-${h}">${ic(i, 15)}</span>${esc(t)}${u ? `<em aria-label="${u} 条未读">${u > 99 ? 99 : u}</em>` : ''}</button>`; };
function shell() {
  const g = groupOf(where), b = S?.battery, side = `<div class="brand"><span class="mark"><i class="xb x0"></i><i class="xb x1"></i><i class="xb x2"></i></span>TopFlow</div><button type="button" class="fbtn" data-a="find">${ic('search', 16)}搜索<kbd>/</kbd></button>${navBtn(['home', '总览', 'home'])}${seg('grp', NAV.map(x => [x[0], x[1]]), g?.[0] || '', '分组')}${(g ? [g] : NAV).map(x => `<div class="ngrp">${x[3]}</div>${x[2].map(navBtn).join('')}`).join('')}
    <div class="sfoot"><b>${esc(S?.device?.model_name || 'TopFlow')}</b><br>${b ? `电量 ${n0(b.percent)}%${b.charger_connect ? '，已接电源' : ''}<br>` : ''}${S?.thermal?.cpu_celsius != null ? `${Math.round(S.thermal.cpu_celsius)}°，风扇 ${n0(S.cooling?.fan?.speed_percent)}%` : ''}<div class="r"><button type="button" class="ib" data-a="theme" aria-label="${isDark() ? '切换为浅色' : '切换为深色'}">${ic(isDark() ? 'sun' : 'moon')}</button><button type="button" class="ib" data-a="logout" aria-label="退出登录">${ic('power')}</button></div></div>`;
  const P = PAGES[where]; let body; pgN = {};
  if (!S) body = fails > 1 ? blank('warn', '无法连接设备', '请检查电脑是否已连接 TopFlow 网络，连接后自动恢复。') : '<div class="blank">正在连接设备</div>';
  else try { body = P.show(); } catch (e) { console.error(e); body = page(titleOf(where), '', '', card('', blank('warn', '页面加载失败', '数据格式异常。请切换页面，或重新打开。'))); }
  const mob = `<nav class="tabs" aria-label="主菜单">${[['home', '总览', 'home'], ...NAV.map(x => [x[0], x[1], { cell: 'tower', route: 'split', lan: 'wifi', check: 'pulse', sys: 'gear' }[x[0]]])].map(([k, t, i]) => `<button type="button" data-a="${k === 'home' ? 'go:home' : 'grp:' + k}" class="${(g?.[0] || 'home') === k ? 'on' : ''}">${ic(i, 21)}${t}</button>`).join('')}</nav>`;
  return `<div class="shell"><nav class="side" aria-label="菜单">${side}</nav><main id="main">${`<div class="sub-nav${g ? '' : ' solo'}"><button type="button" class="fs" data-a="find" aria-label="搜索功能">${ic('search', 16)}${g ? '' : '搜索功能和设置'}</button>${(g?.[2] || []).map(x => `<button type="button" data-a="go:${x[0]}" class="${where === x[0] ? 'on' : ''}">${esc(x[1])}</button>`).join('')}</div>`}${fails > 1 && S ? `<div class="alert bad">${ic('warn')}<div>连接已断开，以下为断开前的数据</div></div>` : ''}${body}</main></div>${mob}${busy ? `<div class="busy" role="status">${ic('refresh', 18, 'spin')}<span>${esc(busy)}</span></div>` : ''}`;
}
const titleOf = p => p === 'home' ? '总览' : groupOf(p)?.[2].find(x => x[0] === p)[1] || '';
function paint() {
  if (held) { dirty = true; return; }
  document.documentElement.className = isDark() ? 'dark' : '';
  const a = $('#app'); if (!token) { if (lastHtml !== 'login') { lastHtml = 'login'; a.innerHTML = loginPage(); bindLogin(); } return; }
  const h = shell(); if (h === lastHtml) return; if (lastHtml === 'login') a.innerHTML = ''; lastHtml = h;
  const t = document.createElement('template'); t.innerHTML = h; patch(a, t.content);
}
function open(p) {
  const [name, part] = p.split('/'); p = name;           /* 'power/care'：直接打开那一页的那一块 */
  if (p === 'rules') { p = 'split'; X.v.spt = 'adv'; }     /* 7.14 前的网址，和要去改规则的按钮 */
  if (PART[p]) { const k = OLD[p] || p; X.v['t_' + k] = p; p = k; }
  if (!PAGES[p]) p = 'home'; const moved = p !== where; where = p; if (moved) { X.pg = {}; for (const k of Object.keys(X.v)) if (k.startsWith('s_')) delete X.v[k]; } if (part) X.v['s_' + p] = part;     /* 换了页面，从第一页、第一块看起 */ const P = PAGES[p];
  if (location.hash !== '#/' + p) history.pushState(null, '', '#/' + p);
  document.title = titleOf(p) + ' · TopFlow'; const m = $('#main'); if (moved && m) { m.innerHTML = ''; lastHtml = ''; }
  P.open?.(); paint(); if (moved) scrollTo(0, 0); at = Date.now(); if (token) (P.need || []).forEach(need);
  if (moved) { const s = $('.side .on'); s?.scrollIntoView({ block: 'nearest' }); $('.sub-nav .on')?.scrollIntoView({ block: 'nearest', inline: 'center' }); }
}
addEventListener('popstate', () => open(location.hash.slice(2) || 'home'));
let at = 0, polling = false, smsAt = 0;
async function tick(now) {
  if (!token || document.hidden || polling) return; polling = true;
  try {
    const s = await get('/admin/state', 7000); if (!s?.net) throw new Fail('', 'off');
    S = tidy(s, s.cards); fails = 0; const t = Date.now(); X.times = [...(X.times || []), t].slice(-300);
    for (let i = 0; i < 3; i++) { X.hist[i].push(n0(S.modems?.[i]?.traffic?.rx_speed) * 8 / 1e6); if (X.hist[i].length > 300) X.hist[i].shift(); }
    const P = PAGES[where]; P.tick?.();
    if (t - smsAt > 30000) { smsAt = t; get('/sms/state', 9000).then(r => { X.smsc = r.cards; }).catch(() => { }); }     /* 菜单上的未读数 */
    if (!busy && (now === true || (P.every && t - at > P.every))) { at = t; await Promise.all((P.need || []).map(k => load[k]().then(() => { tried[k] = 1; }).catch(() => { tried[k] ||= -1; }))); }
  } catch (e) { if (e.kind !== 'login') fails++; } finally { polling = false; paint(); }
}
(function loop() { setTimeout(async () => { await tick(); loop(); }, 2000); })();
document.addEventListener('visibilitychange', () => { if (!document.hidden) tick(true); });

/* ------------------------------------------------------------ 登录。30 分钟没人用就退出 */
const loginPage = () => `<div class="login"><form class="card" id="login"><div class="mark"><i class="xb x0"></i><i class="xb x1"></i><i class="xb x2"></i></div><h1>TopFlow 管理后台</h1><p>请使用原厂网页后台的密码登录，而非无线局域网密码。</p><input type="text" name="u" value="admin" autocomplete="username" hidden><label class="field"><span>密码</span><input type="password" name="pw" autocomplete="current-password" autofocus></label><button type="button" class="check" role="switch" aria-checked="false" id="keep"><span class="sw" aria-hidden="true" style="pointer-events:none"><i></i></span>在此电脑上保持登录</button><div class="err" role="alert" hidden></div><button class="btn fill w" type="submit">登录</button><div class="note" style="margin-top:14px">密码仅发送至此设备。设备仅支持未加密的 HTTP，请勿在公共无线局域网下登录。</div></form></div>`;
function bindLogin() {
  const f = $('#login'), k = $('#keep'), e = $('.err', f), b = $('[type=submit]', f); k.onclick = () => { const on = k.getAttribute('aria-checked') !== 'true'; k.setAttribute('aria-checked', on); k.firstChild.setAttribute('aria-checked', on); };
  f.onsubmit = async ev => {
    ev.preventDefault(); e.hidden = true; if (!f.pw.value) { e.textContent = '请输入密码'; e.hidden = false; return; } b.disabled = true; b.textContent = '正在登录';
    try { const r = await http('POST', '/admin/login', { password: f.pw.value }, 15000); if (r.status !== 200 || !r.j?.token) throw new Fail(reason(r.j)); token = r.j.token; const keep = k.getAttribute('aria-checked') === 'true'; KEEP.set('tf.token', token, !keep); KEEP.set('tf.stay', keep ? '1' : ''); begin(); }
    catch (x) { e.textContent = x.message; e.hidden = false; b.disabled = false; b.textContent = '登录'; }
  };
}
function out(why) { token = ''; S = null; fails = 0; for (const k of Object.keys(X)) delete X[k]; Object.assign(X, { prefs: {}, hist: [[], [], []], v: {} }); for (const k of Object.keys(tried)) delete tried[k]; KEEP.set('tf.token', ''); if (sheetClose) sheetClose(null); paint(); toast(why); }
async function begin() { lastHtml = ''; $('#app').innerHTML = ''; used = Date.now(); get('/admin/prefs').then(p => { X.prefs = p || {}; paint(); }).catch(() => { }); where = ''; open(location.hash.slice(2) || 'home'); tick(true); smsAt = 0; for (const k of ['dev', 'sum', 'rp', 'px', 'sp', 'guard']) if (!PAGES[where].need?.includes(k)) need(k); }
let used = Date.now(); for (const e of ['pointerdown', 'keydown', 'wheel']) addEventListener(e, () => { used = Date.now(); }, { passive: true });
setInterval(() => { if (token && !KEEP.get('tf.stay') && X.prefs.idle !== false && Date.now() - used > 30 * 60000) out('30 分钟无操作，已退出登录'); }, 20000);

/* ------------------------------------------------------------ 点了什么 */
Object.assign(DO, {
  find: () => findBox(), go: p => open(p), grp: k => open(NAV.find(g => g[0] === k)[2][0][0]),
  theme() { KEEP.set('tf.theme', isDark() ? 'light' : 'dark'); paint(); },
  async logout() { if (await sure('退出登录', '下次打开时需重新输入密码。', '退出')) out('已退出'); },
  pg(n, ...id) { const k = id.join(':'), g = X.pg?.[k]; if (!g) return; g.p = +n; paint(); const c = [...document.querySelectorAll('.pgr button')].find(b => b.dataset.a.endsWith(':' + k))?.closest('.card'); if (c && c.getBoundingClientRect().top < 0) c.scrollIntoView(); },
  v(k, ...v) { X.v[k] = v.join(':'); if (!PICKS.includes(k)) pgTop(); const P = PAGES[where]; paint(); P.pick?.(k); },     /* 页面上的选择：只改显示 */
});
const PICKS = ['mac', 'ck', 'rule', 'sms', 'reveal', 'imei'];      /* 选中一项、显示密码：不回到第一页。别的是换了筛选 */
const FREE = ['find', 'go', 'grp', 'v', 'pg', 'theme', 'copy'];
const run = (a, extra) => { const [k, ...r] = a.split(':'); if (busy && !FREE.includes(k) && !DO[k]?.free) { toast('上一操作尚未完成'); return; } if (extra !== undefined) r.push(extra); DO[k]?.(...r); };
document.addEventListener('click', e => { const b = e.target.closest('[data-a]'); if (b && !b.disabled) run(b.dataset.a); });
document.addEventListener('keydown', e => { if ((e.key === 'Enter' || e.key === ' ') && e.target.matches?.('tr[data-a]')) { e.preventDefault(); run(e.target.dataset.a); } });
document.addEventListener('change', e => { const b = e.target.closest('[data-c]'); if (b) run(b.dataset.c, b.value); });
document.addEventListener('submit', e => { const f = e.target.closest('[data-s]'); if (!f) return; e.preventDefault(); const o = {}; for (const i of f.querySelectorAll('[name]')) o[i.name] = i.value.trim(); X.form = o; run(f.dataset.s); });
const hold = on => { held = on; if (!on && dirty) { dirty = false; setTimeout(paint, 60); } };
addEventListener('pointerdown', () => hold(true)); for (const e of ['pointerup', 'pointercancel', 'blur']) addEventListener(e, () => hold(false));
function save(name, text, type = 'text/plain') { const a = document.createElement('a'); a.href = URL.createObjectURL(text instanceof Blob ? text : new Blob([text], { type })); a.download = name; document.body.append(a); a.click(); a.remove(); setTimeout(() => URL.revokeObjectURL(a.href), 30000); }
async function copy(t, ok = '已复制') { try { if (navigator.clipboard && isSecureContext) await navigator.clipboard.writeText(t); else { const a = document.createElement('textarea'); a.value = t; a.style.cssText = 'position:fixed;opacity:0'; document.body.append(a); a.select(); const r = document.execCommand('copy'); a.remove(); if (!r) throw 0; } toast(ok); } catch (e) { sheet({ title: '复制此段', fields: [{ k: 't', label: '内容', value: t, rows: 6 }], yes: '', no: '关闭' }); } }
