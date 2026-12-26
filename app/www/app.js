'use strict';
/* TopFlow 管家：界面。和手机系统打交道的事（联网、扫码、保存）都在 Host 里，见 src/。SPDX-License-Identifier: MIT */

/* ------------------------------------------------------------ 小工具 */
const $ = s => document.querySelector(s), view = $('#view');
const esc = s => String(s ?? '').replace(/[&<>"']/g, c => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' }[c]));
const ic = n => `<svg class="i" viewBox="0 0 16 16" aria-hidden="true">${ICONS[n]}</svg>`;
const wait = ms => new Promise(r => setTimeout(r, ms));
const GIB = 2 ** 30, n0 = v => Number(v) || 0;
const trim0 = s => s.replace(/\.0$/, '');
const gb = b => b >= GIB ? trim0((b / GIB).toFixed(1)) + ' GB' : Math.round(b / 1048576) + ' MB';
const speed = b => { const v = b * 8 / 1e6; return v >= 100 ? v.toFixed(0) + ' Mbps' : v >= 1 ? v.toFixed(1) + ' Mbps' : Math.round(v * 1000) + ' Kbps'; };        /* 字节每秒，三端同一个写法 */
const neg = v => v < 0 ? '−' + -v : String(v);
const bytes = s => new TextEncoder().encode(s).length;
/* 图标的颜色按类别走，和屏幕同一张表：tools/palette.py 的 FEAT。feat('功能') 取图标和颜色，不要在页面里另选 */
const pic = (n, h, cls = '') => `<span class="ic ${cls}"${h ? ` style="background:var(--h-${h})"` : ''}>${ic(n)}</span>`;
const feat = (k, cls = '') => pic(...FEAT[k], cls);
/* 卡的颜色：卡 1 蓝、卡 2 橙、卡 3 青。名字以“卡 N”开头的，前面自动带一个小方块 */
const sq = i => `<i class="cq k${i + 1}"></i>`, ttl = h => h.replace(/^卡 ([123])(?!\d)/, (m, n) => sq(n - 1) + m);

/* ------------------------------------------------------------ 手机这一边 */
let seq = 0; const waiting = {};
function host(name, args = {}) { return new Promise(r => { const id = ++seq; waiting[id] = r; Host.call(id, name, JSON.stringify(args)); }); }
window.hostReply = (id, text) => { const r = waiting[id]; delete waiting[id]; if (r) r(JSON.parse(text)); };
window.hostBack = () => { if (sheetClose) { sheetClose(null); return true; } if (stack.length > 1) { back(); return true; } if (tab !== 'home' && me.token) { open('home'); return true; } return false; };
window.hostText = (text, from) => got(text, from);          /* 扫到的、从相册选的、别的 APP 分享来的 */
window.hostShown = on => { shown = on; if (on) tick(true); };
let shown = true;

/* ------------------------------------------------------------ 和设备说话 */
const me = { ip: '192.168.0.1', far: '', key: '', token: '', theme: 0, look: '' };
class Fail extends Error { constructor(msg, kind) { super(msg); this.kind = kind; } }
let S = null, fails = 0, relogin = null;                    /* S：设备现在的状态 */

/* 在家走局域网地址，在外面走 Tailscale 的地址。外面的 WiFi 里也会有一个 192.168.0.1，那是别人的路由器：
 * 所以先让对方证明自己是登录过的那台 TopFlow（见 link/src/remote.c），证明不了就不把登录和密码发过去。 */
const SHK = [], SHI = []; for (let n = 2; SHK.length < 64; n++) { let p = true; for (let d = 2; d * d <= n; d++) if (n % d === 0) { p = false; break; } if (p) { const f = x => ((x - Math.floor(x)) * 2 ** 32) | 0; if (SHI.length < 8) SHI.push(f(n ** (1 / 2))); SHK.push(f(n ** (1 / 3))); } }
function sha256(b) {
  const n = b.length, m = new Uint8Array(((n + 72) >> 6) << 6), v = new DataView(m.buffer), h = [...SHI], w = new Int32Array(64), R = (x, k) => (x >>> k) | (x << (32 - k)); m.set(b); m[n] = 128; v.setUint32(m.length - 4, n * 8);
  for (let p = 0; p < m.length; p += 64) {
    for (let i = 0; i < 64; i++) w[i] = i < 16 ? v.getInt32(p + i * 4) : (R(w[i - 2], 17) ^ R(w[i - 2], 19) ^ (w[i - 2] >>> 10)) + w[i - 7] + (R(w[i - 15], 7) ^ R(w[i - 15], 18) ^ (w[i - 15] >>> 3)) + w[i - 16];
    let [a, c, d, e, f, g, q, r] = h;
    for (let i = 0; i < 64; i++) { const x = (r + (R(f, 6) ^ R(f, 11) ^ R(f, 25)) + ((f & g) ^ (~f & q)) + SHK[i] + w[i]) | 0, y = ((R(a, 2) ^ R(a, 13) ^ R(a, 22)) + ((a & c) ^ (a & d) ^ (c & d))) | 0; r = q; q = g; g = f; f = (e + x) | 0; e = d; d = c; c = a; a = (x + y) | 0; }
    [a, c, d, e, f, g, q, r].forEach((x, i) => { h[i] = (h[i] + x) | 0; });
  }
  const o = new Uint8Array(32), ov = new DataView(o.buffer); h.forEach((x, i) => ov.setInt32(i * 4, x)); return o;
}
const hexOf = b => [...b].map(x => x.toString(16).padStart(2, '0')).join('');
function hmac(key, text) { const k = new Uint8Array(64), t = new TextEncoder().encode(text); k.set(key.match(/../g).map(x => parseInt(x, 16))); return hexOf(sha256([...k.map(x => x ^ 0x5c), ...sha256([...k.map(x => x ^ 0x36), ...t])])); }
let door = { ip: '', till: 0 }, seeking = null, stranger = false;
/* 1 是它，0 没有回答，-1 有回答但不是它 */
async function prove(ip, timeout) {
  const n = hexOf(crypto.getRandomValues(new Uint8Array(16))), r = await host('http', { url: `http://${ip}:9470/remote/hello?n=${n}`, method: 'GET', body: '', token: '', basic: '', timeout });
  if (r.status <= 0) return 0;
  try { return JSON.parse(r.body).proof === hmac(me.key, 'topflow ' + n) ? 1 : -1; } catch (e) { return -1; }
}
const enter = ip => { door = { ip, till: Date.now() + (ip === me.far ? 30000 : 15000) }; stranger = false; return ip; };
async function seek() {
  const near = me.ip, far = me.far;
  if (far && door.ip === far) {                              /* 在外面：接着用，顺便看看是不是回家了 */
    const k = prove(near, 2500).then(k => { if (k === 1 && me.ip === near) enter(near); });
    if (await prove(far, 9000) === 1) return door.ip === near ? near : enter(far);
    await k; if (door.ip === near) return near;
  } else {
    const a = prove(near, 2500), late = door.ip === near ? a : null, b = far ? (late ? late.then(k => k === 1 ? 0 : prove(far, 9000)) : prove(far, 9000)) : Promise.resolve(0), k = await a;
    if (k === 1) return enter(near); if (await b === 1) return enter(far); stranger = k < 0;
  }
  door = { ip: '', till: 0 }; return '';
}
const where = () => !me.key ? me.ip : door.ip && Date.now() < door.till ? door.ip : seeking ??= seek().finally(() => { seeking = null; });
const away = () => !!me.key && !!me.far && door.ip === me.far;
const NOWAY = () => stranger ? '此无线局域网下的 ' + me.ip + ' 不是已登录的 TopFlow，未发送密码' : me.far ? '无法连接设备。外出时请先打开 Tailscale，在家请连接设备的无线局域网' : '无法连接设备，请检查手机的无线局域网';
async function send(port, method, path, body, o = {}) {
  const ip = o.ip || await where(); if (!ip) return { status: -1, sent: false, j: null };
  const r = await host('http', { url: `http://${ip}:${port}${path}`, method, body: body === undefined ? '' : JSON.stringify(body), token: o.token ?? me.token, basic: o.basic || '', timeout: o.timeout || 15000 });
  let j = null;
  try { j = JSON.parse(r.body); } catch (e) { /* 不是 JSON */ }
  if (r.status <= 0 && me.key && !o.ip) { if (door.ip === ip) door.till = 0; if (!r.sent && !o.second) return send(port, method, path, body, { ...o, second: true }); }      /* 刚出门或刚回家：换另一个地址再试一次 */
  return { status: r.status, sent: r.sent, j };
}
/* 登录后记下在外面用的地址和它的钥匙 */
async function learn() {
  const r = await ask(9470, 'GET', '/remote', undefined, { timeout: 8000 }); if (r.status !== 200) { X.remote = null; X.rmOff = r.status === 404; return; }
  const q = X.remote = r.j; X.rmOff = false;
  const keep = async (k, v, secret) => { if (me[k] !== v) { me[k] = v; await host('save', { k, v, secret }); } };
  if (q.ip && me.ip === q.ip && /^\d+(\.\d+){3}$/.test(q.lan)) await keep('ip', q.lan);                 /* 第一次就是在外面登录的 */
  if (!q.on || q.state === 'login') await keep('far', ''); else if (/^100\.\d+\.\d+\.\d+$/.test(q.ip)) await keep('far', q.ip);
  if (/^[0-9a-f]{64}$/.test(q.key)) await keep('key', q.key, true);
}
async function ask(port, method, path, body, o = {}) {
  let r = await send(port, method, path, body, o);
  if (r.status === 401 && !o.token) { if (await again()) r = await send(port, method, path, body, o); if (r.status === 401) { out('登录已过期，请重新登录'); throw new Fail('', 'login'); } }
  if (r.status <= 0) throw new Fail(r.status === -2 ? '设备无响应' : NOWAY(), r.sent ? 'lost' : 'off');
  return r;
}
async function login(ip, password) {                         /* 自己填地址登录：以前记的那台不算数了 */
  me.ip = ip; me.key = me.far = ''; door = { ip: '', till: 0 }; for (const k of ['key', 'far']) await host('save', { k, v: '', secret: k === 'key' });
  await signIn(ip, password); await host('save', { k: 'ip', v: ip });
}
async function signIn(ip, password) {
  const r = await send(9461, 'POST', '/auth/login', undefined, { ip, token: '', basic: 'admin:' + password, timeout: 12000 });
  if (r.status <= 0) throw new Fail(X.ios ? '无法连接设备。请先连接设备的无线局域网，系统询问本地网络权限时选择“允许”，再轻点登录' : '无法连接设备。请先连接设备的无线局域网，并确认已安装 zwrt-datad', 'off');
  if (r.status === 404) throw new Fail('后端版本过旧，请先更新 zwrt-datad');
  if (r.status === 429) throw new Fail('密码错误次数过多，请数分钟后重试');
  if (r.status !== 200 || !r.j?.access_token) throw new Fail('密码错误。请输入网页后台的登录密码，而非无线局域网密码');
  me.token = r.j.access_token;
  await host('save', { k: 'token', v: me.token, secret: true });
}
function again() {                                          /* 记住了密码就自己重新登录一次 */
  relogin ??= (async () => { try { const p = (await host('load', { k: 'password', secret: true })).v; if (!p) return false; const ip = await where(); if (!ip) return false; await signIn(ip, p); return true; } catch (e) { return false; } finally { setTimeout(() => relogin = null, 3000); } })();
  return relogin;
}
function reason(j) {
  const e = j?.error || {}, c = e.code || '', m = e.message || '';
  if (typeof e === 'string') return e;
  if (c === 'wifi_acl_allow_mode') return '请先在网页后台关闭白名单';
  if (c === 'device_session_expired') return '后台登录已失效，请退出后重新登录';
  if (c === 'operation_busy') return '设备正忙，请稍后再试';
  if (m === 'oem_schedule_enabled') return '请先在网页后台关闭原厂定时重新启动';
  if (m === 'device_clock_unavailable') return '设备时间未校准，请联网后重试';
  if (m.includes('dBm policy')) return '已设置固定功率，请先恢复原厂设置';
  if (m.includes('reload failed')) return '已保存，但无线局域网未重新启动，请重新启动设备';
  if (c === 'invalid_parameter') return '未保存：设备拒绝该设置';
  return '操作失败，请重试';
}
async function control(action, params = {}, o = {}) {
  const r = await ask(9461, 'POST', '/control', { action, params }, { timeout: o.timeout || 30000 });
  if (r.status !== 200 || !r.j?.ok) throw new Fail(reason(r.j));
  return r.j.result || {};
}
async function ubus(service, method, args = {}) {
  const r = await ask(9461, 'POST', '/ubus/call', { service, method, args });
  if (r.status !== 200) throw new Fail(reason(r.j));
  return r.j?.result || {};
}
/* X.esl：看的是哪张卡。旧设备只会管卡 1，回答里没有 lines，不给选 */
async function esim(path, body) {
  const l = X.esl || 0, r = await ask(9470, path ? 'POST' : 'GET', '/esim' + (path ? '/' + path : l ? '?line=' + SIMN[l] : ''), path ? l ? { ...body, line: SIMN[l] } : body || {} : undefined, { timeout: 10000 });
  if (r.status !== 200) throw new Fail(r.j?.error || '操作失败，请重试');
  if (l !== (X.esl || 0)) return X.esim;           /* 等回答时换了一张卡 */
  if (l && !r.j.lines) { X.esl = 0; X.esim = null; return null; }
  X.esim = r.j; X.esimOff = 0; return r.j;
}

/* 三张卡的开关、聚合、选网、收短信、套餐：设备上的服务一步步做，做完自己确认没断网 */
async function dev(path, body) {
  const r = await ask(9470, path ? 'POST' : 'GET', '/dev' + (path ? '/' + path : ''), path ? body || {} : undefined, { timeout: 25000 });
  if (r.status === 404 && !path) { X.devOff = 1; return null; }
  if (r.status !== 200) throw new Fail(r.j?.error || '操作失败，请重试');
  X.dev = r.j; X.devOff = 0; return r.j;
}
const devJob = (what, path, body, ok, most = 240000) => job(what, async () => {
  const was = X.dev?.job?.id; await dev(path, body); if (was != null && X.dev.job.id === was) return;       /* 没有要等的事，例如改没在用的 APN */
  const end = Date.now() + most;
  while (X.dev.job.state === 'running') {
    busy = X.dev.job.step || what; paint(); await wait(T.poll / 2);
    if (Date.now() > end) throw new Fail('设备仍在处理，请稍后查看');
    try { await dev(); } catch (e) { if (e.kind === 'login') throw e; }       /* 切换时手机可能断一下 */
  }
  if (X.dev.job.state === 'failed') { const e = X.dev.job.error; dev('dismiss').catch(() => { }); throw new Fail(e); }
}, ok);
const noDev = () => { if (X.dev) return false; toast('需要设备版本 6.1 或更高'); return true; };

/* 代理、每台设备走哪里和限速：设备上的服务做，做完读回来 */
async function px(path, body) {
  const lan = path.startsWith('lan/'), r = await ask(9470, 'POST', '/' + (lan ? path : 'proxy/' + path), body || {}, { timeout: 20000 });
  if (r.status !== 200) throw new Fail(r.j?.error || '操作失败，请重试');
  if (lan) X.lan = r.j; else X.px = r.j; return r.j;
}
const pxRun = () => !!X.px?.job?.kind;
const pxJob = (what, path, body, ok) => job(what, async () => {
  await px(path, body); const end = Date.now() + 120000;
  while (pxRun()) { busy = X.px.job.step || what; paint(); await wait(T.poll / 2); if (Date.now() > end) throw new Fail('设备仍在处理，请稍后查看'); await load.px().catch(e => { if (e.kind === 'login') throw e; }); }
  if (X.px?.job?.error) { const e = X.px.job.error; px('dismiss').catch(() => { }); throw new Fail(e); }
  if (X.px?.error) throw new Fail(X.px.error);
}, ok);
/* 网络数据：设备上的服务一直在记，这里只读和改设置 */
async function st(q) {
  const r = await ask(9470, 'GET', '/stats?' + q, undefined, { timeout: 9000 });
  if (r.status === 404) { X.stOff = 1; return null; }
  if (r.status !== 200 || !r.j?.ok) throw new Fail('无法读取网络数据');
  X.stOff = 0; return r.j;
}
async function stDo(path, body) { const r = await ask(9470, 'POST', '/stats/' + path, body || {}, { timeout: 15000 }); if (r.status !== 200) throw new Fail(r.j?.error || '操作失败，请重试'); }
const two = a => n0(a?.[0]) + n0(a?.[1]);
const hm = t => { const d = new Date(t * 1000), p = v => String(v).padStart(2, '0'); return `${d.getMonth() + 1}/${d.getDate()} ${p(d.getHours())}:${p(d.getMinutes())}`; };
const cardK = id => { const i = SIMN.indexOf(id); return i >= 0 ? ' k' + (i + 1) : ''; };      /* 图说的是哪张卡，就用哪张卡的颜色 */
const bars = (v, l, r, bad = [], card) => { const m = Math.max(1, ...v); return `<div class="days sm${cardK(card)}" role="img" aria-label="${esc(l)}至${esc(r)}">${v.map((x, i) => `<i class="${bad[i] ? 'bad' : x < 0 ? 'no' : ''}" style="height:${bad[i] ? 100 : x <= 0 ? 2 : Math.max(3, x * 100 / m).toFixed(1)}%"></i>`).join('')}</div><div class="bx"><span>${l}</span><span>${r}</span></div>`; };
const meter = (p, card) => `<div class="meter${cardK(card)}"><i style="width:${Math.min(100, Math.max(0, n0(p)))}%"></i></div>`;
const stWait = x => x === null || X.stOff ? blank('pie', '需要设备版本 7.6 或更高', '安装后重新打开。') : reading(tried.st < 0 ? '无法读取网络数据' : '');
const PERS = [['today', '今天'], ['week', '本周'], ['month', '本月'], ['total', '累计']], KINDS = [['dev', '设备'], ['card', '卡'], ['site', '网站和应用']];
const CAPS = [['', 0, '不限'], ['day', 2 * GIB, '每天 2 GB'], ['day', 5 * GIB, '每天 5 GB'], ['month', 30 * GIB, '每月 30 GB'], ['month', 100 * GIB, '每月 100 GB']];
const EXPS = [['cards', '每张卡的每日流量', 'traffic-cards'], ['devices', '每台设备的每日流量', 'traffic-devices'], ['sites', '网站和应用', 'sites'], ['quality', '最近 24 小时的延迟和丢包', 'quality'], ['signal', '最近 7 天的信号', 'signal'], ['outages', '断网记录', 'outages'], ['cells', '已连接基站', 'cells'], ['speeds', '测速记录', 'speeds']];
const RESETS = [['cards', '卡的流量'], ['devices', '设备的流量'], ['sites', '网站和应用'], ['outages', '断网记录'], ['cells', '基站记录'], ['speeds', '测速记录']];
const pxDirect = mac => (X.px?.direct || []).some(m => m.toLowerCase() === mac.toLowerCase());
const pxPin = mac => (X.px?.pins || []).find(p => p.mac.toLowerCase() === mac.toLowerCase())?.node || '';
const lanOf = mac => (X.lan?.devices || []).find(d => d.mac.toLowerCase() === mac.toLowerCase()) || { line: -1, down: 0, up: 0 };
const egOf = mac => { const l = lanOf(mac); return l.line >= 0 ? 'sim:' + l.line : pxPin(mac) ? 'node' : pxDirect(mac) ? 'direct' : 'def'; };
const WAYT = { '': '默认', direct: '默认', DIRECT: '默认', proxy: '代理节点', 节点: '代理节点', block: '停用', REJECT: '停用' };
const wayText = t => { const i = SIMN.indexOf(t); return i >= 0 ? '卡 ' + (i + 1) : WAYT[t] ?? (t.startsWith('node:') ? t.slice(5) : t); };
const cardImg = i => { const n = own(i), k = n && !noCard(S.modems?.[i]?.sim?.state) ? opLogo(n) : ''; return k ? opImg(k, oper(n)) : ''; };
const outHtml = o => !o ? '' : o.now === 'all' ? '多张卡' : o.now ? wayHtml(o.now) : '未连接';
const nodeCard = t => t === 'all' ? '流量由多张卡分担' : t ? '流量计入' + wayText(t) : '经代理节点出口';
const wayHtml = t => { const i = SIMN.indexOf(t); return ttl(esc(wayText(t))) + (i >= 0 ? cardImg(i) : ''); };
const viaText = t => String(t || '').replace(/5G|4G1|4G2/g, m => wayText(m));      /* 服务说的是 5G、4G1、4G2 */
const egWay = mac => { const e = egOf(mac); return e.startsWith('sim:') ? SIMN[+e.slice(4)] : e === 'node' ? 'node:' + pxPin(mac) : e; };
const egHtml = mac => { const w = egWay(mac); return w === 'def' ? '跟随分流' : wayHtml(w); };
/* 分流：设备上的 /split，一处管三种分法、每一类走哪里、个别设备 */
async function spDo(path, body) {
  const r = await ask(9470, 'POST', '/split/' + path, body || {}, { timeout: 45000 });
  if (r.status === 404) throw new Fail('需要设备版本 7.14 或更高'); if (r.status !== 200) throw new Fail(r.j?.error || '操作失败，请重试');
  X.sp = r.j; return r.j;
}
const spJob = (what, path, body, ok) => job(what, async () => {
  await spDo(path, body); const end = Date.now() + 120000;
  while (X.sp?.job?.kind) { busy = X.sp.job.step || what; paint(); await wait(T.poll / 2); if (Date.now() > end) throw new Fail('设备仍在处理，请稍后查看'); await load.sp().catch(e => { if (e.kind === 'login') throw e; }); }
  if (X.sp?.job?.error) { const e = X.sp.job.error; px('dismiss').catch(() => { }); throw new Fail(e); }
}, ok);
const SPM = [['none', '不分流'], ['kind', '按目的地'], ['share', '均衡']];
const kindSub = k => {                                      /* 这条路断了怎么办，和屏幕上写的一样 */
  const px_ = k.to === 'proxy', w = k.waiting;
  if (k.stop) return w ? px_ ? '代理未打开，暂时停用' : 'SIM 卡未连接，暂时停用' : '断线时停用，不切换出口';
  if (!w && (!k.to || k.to === 'block' || k.to === 'own')) return '';
  const head = w ? px_ ? '代理未打开，' : 'SIM 卡未连接，' : px_ ? '代理关闭时' : '断线时';
  if (!k.main) return head + (w ? '暂时跟随国内和国外' : '跟随国内和国外');
  return head + (w ? k.then?.length ? '优先使用' : '使用' : px_ ? '使用' : '切换至') + (k.then?.length ? k.then.slice(0, 3).map((t, i) => (i ? '，其次' : '') + wayText(t)).join('') : '默认');
};
const kindVal = k => k.to === 'own' ? esc(k.text) : k.to ? wayHtml(k.to) : k.id === 'ai' ? '跟随国外' : k.main ? '默认' : '';
const kindRow = k => li('go:splitto:' + k.id, k.name, { sub: kindSub(k), vhtml: kindVal(k), ink: !!k.to });
const spLined = s => s.devices.some(d => SIMN.includes(d.to));
/* 严格模式：7.23 起才有。开关下面只说后果，开了以后有没管到的再说一句 */
const strictRows = s => s.strict == null || (s.mode !== 'kind' && !spLined(s)) ? '' : grp(sw('spstrict', '严格模式', s.strict, '指定的 SIM 卡断线或分流停止时断网，不切换出口'))
  + (s.strict && s.mode === 'kind' && s.kinds.some(k => k.main && k.id !== 'ai' && !k.to) ? note('设为“默认”的流量跟随主卡，不受严格模式限制。') : '')
  + (s.strict && !s.guard && !s.job?.kind ? note('开机保护未生效，开机后至分流启动前仍使用默认出口。') : '');
const spCut = s => s.cut ? card('<div class="hd"><span class="bad">分流未运行，已断网</span></div><div class="sub">正在自动重新启动。</div>') : '';
const devOff = d => d.cut ? '未连接，已断网' : d.waiting ? '未连接，跟随分流' : '';
const spErr = s => { const e = s.job?.error || s.error; return e ? card(`<div class="hd"><span class="bad">操作失败</span></div><div class="sub">${esc(e)}</div>`) : ''; };
const nameOf = mac => devOf(mac)?.name || X.care?.devices?.find(d => d.mac.toLowerCase() === mac.toLowerCase())?.name || mac;
const PXST = { off: '已关闭', starting: '正在启动', on: '运行中', down: '代理中断，正在重新启动' }, VERD = ['无风险', '一般', '有风险'], LIMS = [0, 1, 2, 5, 10, 20, 50];
/* 上网时间、拦截、分流、备份 */
async function backAgain() {                               /* 恢复备份后设备上的服务会重新启动：等它回来 */
  await wait(4500);
  for (let i = 0; i < 25; i++) { try { const r = await ask(9470, 'GET', '/care', undefined, { timeout: 4000 }); if (r.status === 200) { X.care = r.j; return; } } catch (e) { if (e.kind === 'login') throw e; } await wait(2000); }
  throw new Fail('设备服务尚未恢复，请稍后查看');
}
async function careDo(path, body) { const r = await ask(9470, 'POST', '/care/' + path, body || {}, { timeout: 20000 }); if (r.status === 404 && !r.j?.error) throw new Fail('需要设备版本 7.8 或更高'); if (r.status !== 200) throw new Fail(r.j?.error || '操作失败，请重试'); X.care = r.j; return r.j; }
const careWait = () => X.careOff ? blank('shield', '需要设备版本 7.8 或更高', '安装后重新打开。') : reading(tried.care < 0 ? '无法读取' : '');
const ruleOf = mac => X.care?.devices?.find(d => d.mac.toLowerCase() === mac.toLowerCase());
const mm = m => `${String(Math.floor(m / 60) % 24).padStart(2, '0')}:${String(m % 60).padStart(2, '0')}`;
const dur = m => m >= 60 ? `${Math.floor(m / 60)} 小时${m % 60 ? ' ' + m % 60 + ' 分' : ''}` : m + ' 分钟';
const WEEK = ['一', '二', '三', '四', '五', '六', '日'];
const daysText = d => d === 127 ? '每天' : d === 79 ? '上学日前一晚（周日到周四）' : d === 31 ? '周一到周五' : d === 96 ? '周末' : WEEK.filter((_, i) => d >> i & 1).map(x => '周' + x).join('、') || '不生效';
const winsOf = r => [0, 1].map(k => ({ on: false, days: 127, from: 1320, to: 420, ...(r?.win?.[k] || {}) }));
const QUOTAS = [[0, '不限'], [30, '30 分'], [60, '1 小时'], [90, '1.5 小时'], [120, '2 小时'], [180, '3 小时'], [240, '4 小时'], ['x', '自定义']];
const line = i => X.dev?.lines?.[i], use = l => !!l && l.on && l.card !== false, aggOn = () => X.dev?.bonded >= 0 ? X.dev.bonded === 1 : !!S.aggregation?.enabled;

/* ------------------------------------------------------------ 提示、弹出层 */
let toastTimer;
function toast(t) { if (!t) return; $('#toast').innerHTML = `<span>${esc(t)}</span>`; $('#toast').classList.add('on'); clearTimeout(toastTimer); toastTimer = setTimeout(() => $('#toast').classList.remove('on'), Math.max(2200, t.length * 130)); }
let sheetClose = null;
/* fields: [{k,label,value,max(字节),type,hint,rows}]；返回 {k:值} 或 null */
function sheet({ title, text = '', fields = [], yes = '完成', no = '取消', danger = false, check }) {
  $('#toast').classList.remove('on');
  return new Promise(done => {
    const v = document.createElement('div'); v.className = 'veil';
    v.innerHTML = `<form class="sheet" role="dialog" aria-label="${esc(title)}"><h2>${esc(title)}</h2>${text ? `<p>${esc(text)}</p>` : '<p style="margin-bottom:8px"></p>'}${fields.map(f => `<${f.opts ? 'div' : 'label'} class="field"><span>${esc(f.label)}</span>${f.opts ? `<input type="hidden" data-f="${f.k}"><div class="seg">${f.opts.map(([o, t]) => `<button type="button" data-o="${esc(o)}" class="${String(o) === String(f.value) ? 'on' : ''}">${esc(t)}</button>`).join('')}</div>` : f.rows ? `<textarea rows="${f.rows}" data-f="${f.k}" placeholder="${esc(f.hint || '')}"></textarea>` : `<input data-f="${f.k}" type="${f.type || 'text'}" inputmode="${f.mode || 'text'}" autocapitalize="off" autocomplete="off" autocorrect="off" spellcheck="false" placeholder="${esc(f.hint || '')}">`}</${f.opts ? 'div' : 'label'}>`).join('')}<div class="err" hidden></div><button class="btn fill${danger ? ' danger' : ''}" type="submit">${esc(yes)}</button><button class="btn" type="button">${esc(no)}</button></form>`;
    const form = v.firstChild, err = v.querySelector('.err'), val = {};
    fields.forEach(f => { v.querySelector(`[data-f="${f.k}"]`).value = f.value ?? ''; });
    v.querySelectorAll('[data-o]').forEach(b => { b.onclick = () => { b.closest('.field').querySelector('[data-f]').value = b.dataset.o; b.parentNode.querySelectorAll('button').forEach(x => x.classList.toggle('on', x === b)); }; });
    sheetClose = r => { sheetClose = null; v.remove(); done(r); };
    form.onsubmit = e => {
      e.preventDefault(); let bad = '';
      for (const f of fields) { val[f.k] = v.querySelector(`[data-f="${f.k}"]`).value; if (f.max && bytes(val[f.k]) > f.max) bad ||= `${f.label}最多 ${f.max} 位，一个汉字占 3 位`; }
      bad ||= check?.(val) || '';
      if (bad) { err.textContent = bad; err.hidden = false; return; }
      sheetClose(val);
    };
    form.lastChild.onclick = () => sheetClose(null); v.onclick = e => { if (e.target === v) sheetClose(null); };
    document.body.append(v); if (fields.length) v.querySelector('[data-f]:not([type=hidden])')?.focus();
  });
}
const sure = (title, text, yes, danger) => sheet({ title, text, yes, danger });

let busy = '';                                              /* 正在做的事，同时只做一件 */
async function job(what, f, ok) {
  if (busy) { toast('上一操作尚未完成'); return false; }
  busy = what; paint();
  try { const r = await f(); busy = ''; toast(typeof ok === 'function' ? ok(r) : ok); await tick(true); return true; }
  catch (e) { busy = ''; if (e.kind === 'lost') toast('设备无响应，重新连接后查看结果'); else if (e.kind !== 'login') toast(e.message); console.error(String(e.message)); await tick(true); return false; }
  finally { busy = ''; paint(); }
}
/* 会让 WiFi 重启的操作：手机自己也会断开，等它连回来 */
const settle = async (most = 150000) => {
  const end = Date.now() + most; await wait(T.settle);
  while (Date.now() < end) { try { const w = await control('wifi.state', {}, { timeout: 4000 }); X.wstate = w; if (!w.busy) return true; } catch (e) { if (e.kind === 'login') throw e; } await wait(T.again); }
  return false;
};
async function cut(f) { try { return await f(); } catch (e) { if (e.kind !== 'lost') throw e; return null; } }
const T = { settle: 4000, again: 2500, poll: 2000 };

/* ------------------------------------------------------------ 状态怎么看（规则和设备屏幕一致） */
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
  if (!/hongkong|hk|macau/.test(t)) for (const [k, v] of [[/chinamobile|cmcc|chnmobile|chncm/, '中国移动'], [/chinaunicom|cucc|chnunicom|chncu/, '中国联通'], [/chinatelecom|ctcc|chntelecom|chnct/, '中国电信'], [/chinabroadnet|chinabroadcasting|chnbn|chncbn/, '中国广电']]) if (k.test(t)) return v;
  return raw;
}
/* 运营商图标（tools/logos，和屏幕一样）：有图标就不写名字，没有的才写 */
const opLogo = (net, plmn) => {
  const p = String(plmn || net?.plmn || '').replace(/\D/g, ''), mcc = net?.mcc || n0(p.slice(0, 3)), mnc = net?.mcc ? net.mnc : n0(p.slice(3));
  if (mcc) return OPNET[mcc + ' ' + mnc] || '';
  const t = (net?.operator || '').toLowerCase().replace(/[^a-z0-9]/g, ''), n = oper(net);
  return { 中国移动: 'china-mobile', 中国联通: 'china-unicom', 中国电信: 'china-telecom', 中国广电: 'china-broadnet' }[n] || (/cmhk|chinamobile/.test(t) ? 'china-mobile' : /smartone/.test(t) ? 'smartone' : /csl/.test(t) ? 'csl' : t && Object.keys(LOGOS).find(k => k.replace(/-/g, '') === t) || '');      // eSIM 只有名字，没有网络号
};
const opImg = (k, name, light = me.theme === 1) => `<img class="opl" src="data:image/png;base64,${!light && LOGOS[k + '-d'] || LOGOS[k]}" alt="${esc(name)}">`;      // 没有底色的图标；深色背景用 -d 那份
const opTag = (net, plmn, light) => { const k = net?.operator || plmn ? opLogo(net, plmn) : ''; return k ? opImg(k, oper(net, plmn), light) : esc(oper(net, plmn)); };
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
/* 制式只写 3G、4G、5G、5G+：三个以上 5G 载波，或者加起来超过 100 MHz，算 5G+ */
const unreg = n => /limit/i.test(n?.type || '');       /* 有信号，但没有运营商让这张卡接入；不认识的词不当成 3G */
const GEN = n => {
  const t = String(n?.type || '').toUpperCase();
  if (!t) return ''; if (t === 'NO_SERVICE') return '无服务'; if (unreg(n)) return '未注册';
  if (/SA|ENDC|EN-DC|NR|5G/.test(t)) { const cc = String(n.nrca || '').split(';').map(x => n0(x.split(',')[5])).filter(b => b > 0), bw = n0(n.nr_bw) + cc.reduce((a, b) => a + b, 0); return (n0(n.nr_bw) > 0) + cc.length >= 3 || bw > 100 ? '5G+' : '5G'; }
  return /LTE|4G/.test(t) ? '4G' : /GSM|EDGE|GPRS|2G/.test(t) ? '2G' : /3G|CDMA|UMTS|HSPA|HSDPA|HSUPA|EV-?DO|DC/.test(t) ? '3G' : /^LTE BAND/.test(n.band || '') && n0(n.lte_rsrp) < 0 ? '4G' : '';
};
const up = w => /connected/.test(w?.status || '') && !/disconnected/.test(w?.status || '');
const noCard = s => !s || /absent|no_sim|undetected/.test(s);
const bandOf = n => n0(n.nr_rsrp) || (!n0(n.lte_rsrp) && n.nr_band) ? n.nr_band || '5G' : String(n.band || '').replace('LTE BAND ', 'B') || '-';
const dataOn = () => { const w = /connected/.test(S.net.wan_status || '') && !/disconnected/.test(S.net.wan_status || ''), d = X.dev; if (!d?.lines) return w; if (d.data_off) return false; return (use(d.lines[0]) && w) || d.lines.slice(1).some(l => use(l) && l.up === 1); };
const dataCards = () => X.dev?.lines ? X.dev.lines.filter(use).map(l => wayText(l.id)).join('、') : '卡 1';
const plan = () => { const a = X.dev?.accounts?.[0]; return a ? { bytes: a.plan, on: a.on, ratio: a.ratio, day: a.day, used: a.used } : X.dev?.plan || {}; }, resetDay = () => plan().day || n0(S.traffic?.clear_day?.clearday), month = () => { const v = n0(S.traffic?.month_rx_bytes) + n0(S.traffic?.month_tx_bytes), p = plan(); if (p.used != null) return n0(p.used); return p.used_from > 0 && v >= p.used_from ? Math.max(0, v + p.used_add) : v; }, today = () => n0(S.traffic?.day_rx_bytes) + n0(S.traffic?.day_tx_bytes), quota = () => plan().bytes || n0(S.traffic?.limit?.value), limited = () => plan().bytes ? plan().on : n0(S.traffic?.limit?.enable) === 1, warnAt = () => (plan().bytes ? plan().ratio : n0(S.traffic?.limit?.ratio)) || 80;
const mainV = () => /no_service/i.test(S.net.type || '') ? 0 : dbm(S.modems?.[0]?.net) || dbm(S.net);
const older = (a, b) => { const x = a.split('.').map(Number), y = b.split('.').map(Number); for (let i = 0; i < 3; i++) if (n0(x[i]) !== n0(y[i])) return n0(x[i]) < n0(y[i]); return false; };
/* 关闭：75° 以下不转的曲线，见 link/src/dev.c 的 fan_set */
const fanMode = () => { const c = S.cooling || {}, m = c.fan?.mode; return m === 'custom' && (c.custom_curve || []).some(p => !p.pwm && p.temperature_celsius >= 75) ? 'off' : m; };
const devOld = () => !!X.devv && older(X.devv, BUILT_FOR), appOld = () => !!X.appv && !!X.ver && older(X.ver, X.appv);       /* 设备和 App 要配套：旧的一边没有新功能 */
const roamCut = () => !up({ status: S.net.wan_status }) && S.net.roaming === 'Roaming' && S.net.roaming_allowed === 0 && (!line(0) || use(line(0)));
function alerts() {
  const a = [], s = S.sim || {}, p = S.thermal?.protection || {}, v = mainV(), st = s.modem_state || ''; let ready = true;
  if (p.active) a.push([p.network_restricted ? '设备过热，已停止联网' : '设备过热，已限速', 'cool']);
  if (/waitpin|waitpuk/.test(st)) { ready = false; a.push(['SIM 卡已锁定，请在网页后台解锁', 'net']); } else if (/undetected/.test(st) || /absent|no_sim/.test(s.state || '')) { ready = false; a.push(['卡 1 未安装 SIM 卡', 'sim']); }
  if (ready) { if (/no_service/i.test(S.net.type || '')) a.push(['卡 1 无服务', 'find']); else if (unreg(S.net) && (!line(0) || use(line(0)))) a.push(['卡 1 有信号，但未能注册到网络', 'nets']); else if (roamCut()) a.push(['卡 1 未联网，数据漫游已关闭', 'mobile']); else if (!dataOn()) a.push(['卡 1 未联网', 'mobile']); else if (v < 0 && v <= -110) a.push(['卡 1 信号弱，建议调整设备位置', 'find']); }
  (S.modems || []).forEach((m, i) => { if (noRead(i)) a.push([`卡 ${i + 1} 信号读取失败，不影响上网`, 'net']); });
  SIMN.forEach((id, i) => { const c = acct(id), t = '卡 ' + (i + 1), w = (i ? X.dev?.accounts?.[i]?.ratio : warnAt()) || 80; if (!c.known || !c.on || !c.plan) return; if (c.used >= c.plan) a.push([t + ' 本期流量已用尽', 'usage:' + id]); else if (c.used * 100 >= c.plan * w) a.push([`${t} 本期流量剩余 ${gb(c.plan - c.used)}`, 'usage:' + id]); });
  const b = S.battery; if (b && b.percent > 0 && b.percent <= 15 && !b.charger_connect) a.push([`电量剩余 ${b.percent}%，请充电`, 'power']);
  if (X.px?.cut) a.push(['分流未运行，已断网', 'split']);
  if (devOld()) a.push([`设备版本 ${X.devv} 较旧，部分功能未显示`, 'about']); else if (appOld()) a.push([`App 可更新至 ${X.appv}`, 'about']);
  if (X.esim?.lines?.some(l => l.reboot_needed) || X.esim?.reboot_needed) a.push(['重新启动后启用新的 eSIM', 'power_menu']);
  return a;
}

/* ------------------------------------------------------------ 拼页面用的零件 */
const top_ = (t, right = '', root = false) => `<div class="top">${root ? '' : `<button class="bk" data-a="back" aria-label="返回">${ic('back')}</button>`}<h1>${esc(t)}</h1>${right}</div>`;
const act = (a, t) => `<button class="act" data-a="${a}">${t}</button>`;
const grp = (...r) => `<div class="grp">${r.join('')}</div>`, card = h => `<div class="card">${h}</div>`, note = t => t ? `<div class="note">${t}</div>` : '', group = t => `<div class="group">${ttl(t)}</div>`;
const li = (a, t, o = {}) => `<button class="li" data-a="${esc(a)}">${o.ic || ''}<span class="tx"><span>${o.html ? t : ttl(esc(t))}</span>${o.sub ? `<span class="sub">${o.html ? o.sub : esc(o.sub)}</span>` : ''}</span>${o.val || o.vhtml ? `<span class="val${o.ink ? ' ink' : ''}">${o.vhtml || esc(o.val)}</span>` : ''}<span class="go">${ic('chev')}</span></button>`;
const ro = (t, v, o = {}) => `<div class="li">${o.img || ''}<span class="tx"><span>${ttl(esc(t))}</span>${o.sub ? `<span class="sub">${esc(o.sub)}</span>` : ''}</span><span class="val sel">${o.html ? v : esc(v)}</span>${o.act || ''}</div>`;
const onoff = s => String(s ?? '').replace(/^已(打开|关闭)([，·\s]+|$)/, '');        /* 开关已经说了的，下面不再说一遍 */
const sw = (a, t, on, sub, o = {}) => `<button class="li" data-a="${a}" role="switch" aria-checked="${!!on}"><span class="tx"><span>${ttl(esc(t))}</span>${onoff(sub) ? `<span class="sub">${esc(onoff(sub))}</span>` : ''}</span><span class="sw${on ? ' on' : ''}${o.wait ? ' wait' : ''}"></span></button>`;
const pick = (a, t, on, sub, tag, img) => `<button class="li" data-a="${esc(a)}" role="radio" aria-checked="${!!on}">${img || ''}<span class="tx"><span>${ttl(esc(t))}${tag ? `<span class="tag">${tag}</span>` : ''}</span><span class="sub">${esc(sub)}</span></span><span class="radio${on ? ' on' : ''}"></span></button>`;
const seg = (a, list, cur) => `<div class="seg">${list.map(([v, t]) => `<button data-a="${a}:${v}" class="${String(v) === String(cur) ? 'on' : ''}">${esc(t)}</button>`).join('')}</div>`;
const chips = (a, list, cur, cls = '') => `<div class="chips ${cls}">${list.map(([v, t]) => `<button data-a="${a}:${v}" class="${String(v) === String(cur) ? 'on' : ''}">${t}</button>`).join('')}</div>`;
const btn = (a, t, cls = '', icon = '') => `<button class="btn ${cls}" data-a="${esc(a)}"${busy && !/^(go|x)\b/.test(a) ? ' disabled' : ''}>${icon ? ic(icon) : ''}${esc(t)}</button>`;
const cells = (...c) => `<div class="cells">${c.map(([k, v]) => `<div><span>${k}</span><b class="num">${esc(v || '-')}</b></div>`).join('')}</div>`;
const blank = (i, t, s) => `<div class="blank">${ic(i)}<b>${t}</b>${s}</div>`;
const reading = t => `<div class="empty">${t || '正在载入'}</div>`;
const doing = () => busy ? `<div class="alert" style="background:var(--acc);color:var(--ai)">${ic('spin')}<span>${esc(busy)}</span></div>` : '';
/* 平滑曲线，不会冲过头 */
function curve(v, max, w, h) {
  const n = v.length, x = i => n < 2 ? w : i * w / (n - 1), y = i => h - 3 - (h - 8) * Math.min(1, v[i] / max); if (!n) return '';
  const s = []; for (let i = 0; i < n - 1; i++) s.push(y(i + 1) - y(i));
  const m = v.map((_, i) => i === 0 ? s[0] || 0 : i === n - 1 ? s[n - 2] || 0 : s[i - 1] * s[i] <= 0 ? 0 : 2 * s[i - 1] * s[i] / (s[i - 1] + s[i])), dx = w / Math.max(1, n - 1);
  let d = `M${x(0).toFixed(1)} ${y(0).toFixed(1)}`; for (let i = 0; i < n - 1; i++) d += `C${(x(i) + dx / 3).toFixed(1)} ${(y(i) + m[i] / 3).toFixed(1)} ${(x(i + 1) - dx / 3).toFixed(1)} ${(y(i + 1) - m[i + 1] / 3).toFixed(1)} ${x(i + 1).toFixed(1)} ${y(i + 1).toFixed(1)}`; return d;
}
function chart(sets, max, label) {
  const w = 320, h = 84;
  return `<svg class="chart" viewBox="0 0 ${w} ${h}" preserveAspectRatio="none" role="img" aria-label="${label}"><defs>${sets.map(([, c], i) => `<linearGradient id="g${i}" x1="0" y1="0" x2="0" y2="1"><stop offset="0" stop-color="${c}" stop-opacity=".38"/><stop offset="1" stop-color="${c}" stop-opacity="0"/></linearGradient>`).join('')}</defs>${sets.map(([v, c], i) => { const d = curve(v, max, w, h); return d ? `<path d="${d}L${w} ${h}L0 ${h}Z" fill="url(#g${i})"/><path d="${d}" fill="none" stroke="${c}" stroke-width="2.5" stroke-linecap="round" vector-effect="non-scaling-stroke"/>` : ''; }).join('')}</svg>`;
}

/* ------------------------------------------------------------ 另外读的内容 */
const X = { rx: [], tx: [], find: [], band: '5g', apn: {}, aslot: 1, nsim: 0, stv: { kind: 'dev', per: 'today' }, smsv: -1, smsw: 0, smsn: 50 };
const AP = ['main_2g', 'main_5g', 'guest_2g', 'guest_5g'];
const apOf = o => o?.ssid ? { ssid: o.ssid, key: o.encryption === 'none' ? '' : o.key || '', enc: o.encryption || '', on: o.disabled !== '1', hidden: o.hidden === '1' } : null;
const load = {
  async wifi() {
    const w = await control('wifi.status'), ap = { main_2g: apOf(w.main_2g), main_5g: apOf(w.main_5g) };
    for (const s of ['guest_2g', 'guest_5g']) ap[s] = apOf((await ubus('uci', 'get', { config: 'wireless', section: s }).catch(() => ({}))).values);
    const g = await control('wifi.guest.status').catch(() => null);
    if (g) for (const x of g.guests || []) if (ap[x.section] && typeof x.enabled === 'boolean') ap[x.section].on = x.enabled;
    X.ap = ap; X.guest = g; X.wstate = await control('wifi.state').catch(() => X.wstate);
  },
  async sim() {
    const a = await ubus('zwrt_zte_mdm.api', 'get_sim_info'), b = await ubus('zwrt_zte_mdm.api', 'get_v3t_sim_info').catch(() => ({}));
    const d = v => v === '0' || v === 0 ? 0 : v === '1' || v === 1 ? 1 : -1; let m = d(a.st_slot); if (m < 0) m = { 1: 0, 2: 1 }[a.current_sim_slot] ?? -1;
    X.sim = [m, d(b.v3t_2_st_slot), d(b.v3t_1_st_slot)];
  },
  async dev() { try { await dev(); } catch (e) { if (e.kind === 'login') throw e; } },
  async esim() { try { await esim(); if (X.esim?.card === 'unknown' && !X.looked?.[X.esl || 0] && !esRun() && cur()[0] === 'sim') { (X.looked ??= {})[X.esl || 0] = 1; await esim('scan'); } } catch (e) { if (e.kind === 'login') throw e; X.esimOff = fails ? 2 : 1; } },
  async apn() {
    const s = X.aslot, card = { 201: '4G1', 101: '4G2' }[s], r = card && await ask(9470, 'GET', '/dev/apn?card=' + card, undefined, { timeout: 20000 });
    if (r?.status === 200) { const j = r.j; X.apn[s] = { card, mode: j.on ? 1 : 0, auto: j.on ? '' : j.now, on: j.on, max: j.max, list: j.list.map(p => ({ profileId: p.id, profilename: p.name, wanapn: p.apn, user: p.user, pass: p.has_pass, auth: p.auth })) }; return; }
    if (r && r.status !== 404) throw new Fail(r.j?.error || '无法读取');      /* 404：设备版本低于 7.25，卡 2、卡 3 只有原厂的一条 */
    const a = { slotId: s }, q = (m) => ubus('zwrt_apn_object', m, a); const mode = await q('get_apn_mode'), au = await q('getAutoApnList').catch(() => ({})), li = await q('getManuApnList').catch(() => ({})), on = await q('get_enabled_manu_apn_id').catch(() => ({})); X.apn[s] = { mode: n0(mode.apn_mode), auto: au.apnListArray?.[0]?.wanapn || '', list: li.apnListArray || [], on: on.profileId || '' };
  },
  async radio() { const c = await control('wireless.config'), w = await control('wifi.state').catch(() => ({})), p = await control('wifi.txpower.status').catch(() => ({})); X.wstate = w.radios ? w : X.wstate; X.radio = {}; for (const b of ['2g', '5g']) { const r = c.radios?.[b] || {}, q = (w.radios || []).find(x => x.band === b) || {}; X.radio[b] = { ch: r.channel === 'auto' ? 0 : n0(r.channel), chs: r.supported_channels || [], w: q.width, ws: q.widths || [], pct: p[b]?.percent ?? -1 }; } },
  async charge() { X.charge = await control('battery.charge_protection.status'); },
  async px() { const r = await ask(9470, 'GET', '/proxy', undefined, { timeout: 8000 }); X.px = r.status === 200 ? r.j : null; X.pxOff = r.status === 404 ? 1 : 0; const l = await ask(9470, 'GET', '/lan', undefined, { timeout: 8000 }).catch(() => null); X.lan = l?.status === 200 ? l.j : null; },
  async rec() { const r = await ask(9461, 'GET', '/network/recovery'); X.rec = r.status === 200 ? r.j : null; },
  async nat() { X.nat = (await control('nat.status')).last; },
  async st() { X.sts = await st('part=summary'); },
  async strank() { const v = X.stv; if (v.kind === 'site') X.stsite = await st('part=sites'); else X.str = await st('part=rank&per=' + v.per); },
  async uc() { if (cur()[1] === 'all') return load.stmo(); X.stc = await st('part=card&id=' + encodeURIComponent(cur()[1] || SIMN[0])); X.sts = await st('part=summary'); },
  async stdev() { X.std = await st('part=device&mac=' + encodeURIComponent(cur()[1])); },
  async stq() { X.stq = await st('part=quality'); X.sts = await st('part=summary'); },
  async stcells() { X.stcl = await st('part=cells'); },
  async stnbr() { const r = await ask(9470, 'GET', '/stats?part=nbr', undefined, { timeout: 9000 }); X.stn = r.status === 200 ? r.j : null; if (r.status === 404) X.stOff = 1; },
  async stsp() { X.stsp = await st('part=speeds'); },
  async care() { const r = await ask(9470, 'GET', '/care', undefined, { timeout: 9000 }); X.careOff = r.status === 404 ? 1 : 0; if (r.status === 200) X.care = r.j; else if (r.status !== 404) throw new Fail('无法读取'); },
  async lan() { const l = await ask(9470, 'GET', '/lan', undefined, { timeout: 8000 }); X.lan = l.status === 200 ? l.j : null; X.stw = await st('part=summary').catch(() => null); },
  async stmo() { X.stmo = await st('part=month' + (X.stm ? '&m=' + X.stm : '')); },
  async sp() { const r = await ask(9470, 'GET', '/split', undefined, { timeout: 9000 }); X.spOff = r.status === 404 ? 1 : 0; if (r.status === 200) X.sp = r.j; else if (r.status !== 404) throw new Fail('无法读取'); },
  remote: learn,
  async ver() { if (X.devv && Date.now() - X.verAt < 6e5 && cur()[0] !== 'about') return; const r = await ask(9470, 'GET', '/version', undefined, { timeout: 6000 }); if (r.status === 200 && r.j?.version) { X.devv = r.j.device || r.j.version.replace(/^2\./, '7.'); X.appv = r.j.app || ''; X.verAt = Date.now(); } },
  async sms() { const r = await ask(9470, 'GET', '/sms?modules=1', undefined, { timeout: 9000 }); if (r.status === 200) { X.smsc = r.j.cards; X.smsl = r.j.list; } else if (r.status === 404) X.smsc = X.smsl = null; X.smsAt = Date.now(); },
  async rp() { const r = await ask(9470, 'GET', '/proxy/rp', undefined, { timeout: 9000 }); X.rpOff = r.status === 404 ? 1 : 0; if (r.status === 200) X.rp = r.j; else if (r.status !== 404) throw new Fail('无法读取'); },
  async rpc() { const r = await ask(9470, 'GET', '/proxy/rp/conns', undefined, { timeout: 9000 }); if (r.status === 200) X.rpc = r.j; else throw new Fail('无法读取'); },
  async bk() { try { X.bk = JSON.parse((await host('load', { k: 'backups' })).v || '[]'); } catch (e) { X.bk = []; } },
};
const tried = {};
async function need(k) { try { await load[k](); tried[k] = 1; } catch (e) { tried[k] = -1; if (e.kind === 'login') return; } paint(); }
const same = (a, b) => !a || !b || (a.ssid === b.ssid && a.key === b.key);
const ends = g => g ? ['guest_2g', 'guest_5g'] : ['main_2g', 'main_5g'];
const apShown = g => { const [l, h] = ends(g).map(s => X.ap?.[s]); return !h ? ends(g)[0] : !l ? ends(g)[1] : same(l, h) || X.band === '5g' ? ends(g)[1] : ends(g)[0]; };

/* ------------------------------------------------------------ 页面 */
const modemCard = m => {
  const n = m.net || {}, v = dbm(n), i = S.modems.indexOf(m), t = S.thermal?.modems?.find(x => x.id === m.id), src = i === 0 ? S.net : n, nr = n0(n.nr_rsrp);
  const st = noCard(m.sim?.state) ? '未安装 SIM 卡' : line(i)?.card === false ? '号码已停用' : line(i)?.on === false ? '蜂窝数据已关闭' : !i && /no_service/i.test(S.net.type || '') ? '无服务' : !i && unreg(S.net) ? '未注册' : up(m.wwan) ? '在线' : offWord((i ? n : S.net).type, v);
  return card(`<div class="hd"><span>${ttl(wayText(m.id))}<span class="dim">　${opTag(own(i))}</span></span><span class="${st === '在线' ? 'ok' : st === '未连接' || st === '未注册' || st === '无服务' ? 'warn' : ''}">${st}</span></div>${v < 0 && st !== '未安装 SIM 卡' ? cells(['信号', neg(v) + ' dBm'], ['SINR', (nr ? src.nr_snr : src.lte_snr) ? trim0(String(nr ? src.nr_snr : src.lte_snr)).replace('-', '−') + ' dB' : ''], ['RSRQ', neg(n0(nr ? n.nr_rsrq : n.lte_rsrq)) + ' dB'], ['频段', i ? bandOf(n) : bandOf({ ...n, nr_band: S.net.nr_band })], ['PCI', nr ? n.nr_pci : n.lte_pci], ['温度', t?.celsius != null ? Math.round(t.celsius) + '°' : ''], ['下载', speed(n0(m.traffic?.rx_speed))], ['上传', speed(n0(m.traffic?.tx_speed))], ['制式', GEN(i ? n : S.net)], ...(roamOn(i) ? [['漫游网络', roamOn(i)]] : [])) : ''}`);
};
const smsFix = () => {
  const m = X.dev?.sms; if (!m) return '';
  if (m.left > 0) return card(`<div class="hd"><span>正在等待短信</span><span class="num">剩余 ${Math.ceil(m.left / 60)} 分钟</span></div><div class="dim">当前可接收短信，到时自动恢复。</div>`) + btn('smsnow', '立即恢复');
  return S.net.type === 'SA' && S.net.roaming === 'Roaming' ? card('<div class="hd"><span>当前可能无法接收短信</span></div><div class="dim">卡 1 正在使用 SA 漫游，部分运营商无法送达短信。可在“蜂窝数据选项”中打开“漫游时优先保证短信接收”，无需每次切换。</div>') + btn('smsnow', '切换 5 分钟以接收短信', 'fill') : '';
};
const COLO = { HKG: '香港', SIN: '新加坡', NRT: '东京', HND: '东京', KIX: '大阪', ICN: '首尔', TPE: '台北', KHH: '高雄', MFM: '澳门', BKK: '曼谷', KUL: '吉隆坡', MNL: '马尼拉', CGK: '雅加达', SGN: '胡志明市', HAN: '河内', SYD: '悉尼', LAX: '洛杉矶', SJC: '圣何塞', SEA: '西雅图', EWR: '纽约', IAD: '华盛顿', ORD: '芝加哥', DFW: '达拉斯', LHR: '伦敦', FRA: '法兰克福', AMS: '阿姆斯特丹', CDG: '巴黎', DXB: '迪拜' };
const SIMN = ['5G', '4G1', '4G2'], SRC = ['实体卡', '内置卡'];
const simCard = (i) => { const m = S.modems?.[i]; return m ? `<div class="li"><span class="tx"><span>${sq(i)}卡 ${i + 1}${['（5G 主卡）', '（4G 模块 1）', '（4G 模块 2）'][i]}</span><span class="sub">${noCard(m.sim?.state) ? '未安装 SIM 卡' : [opTag(own(i)), line(i)?.card === false ? '号码已停用' : line(i)?.on === false ? '蜂窝数据已关闭' : up(m.wwan) ? '在线' : offWord((i ? m.net : S.net)?.type, dbm(m.net))].filter(Boolean).join(' ')}</span></span>${seg('sim:' + i, [[0, SRC[0]], [1, SRC[1]]], X.sim?.[i])}</div>` + (line(i) ? sw('card:' + i, '启用此号码', line(i).card !== false)
    + sw('line:' + i, '蜂窝数据', use(line(i)), line(i).card === false && line(i).on ? '启用此号码后恢复' : '') : '') : ''; };
const esName = p => p?.nickname || p?.name || p?.provider || '未命名';
const esn = () => '卡 ' + ((X.esl || 0) + 1), esjl = () => Math.max(0, SIMN.indexOf(X.esim?.job?.line)), esMine = () => esjl() === (X.esl || 0);         /* 看的卡，正在操作的卡 */
const esSeg = () => X.esim?.lines || X.esl ? `<div style="margin:0 16px 14px">${seg('esl', [[0, '卡 1'], [1, '卡 2'], [2, '卡 3']], X.esl || 0)}</div>` : '';
const esRun = () => ['running', 'confirm'].includes(X.esim?.job?.state);
const KIND = { scan: ['正在载入', '未读取到 SIM 卡'], enable: ['正在切换', '切换失败'], delete: ['正在删除', '删除失败'], rename: ['正在重命名', '重命名失败'], download: ['正在安装', '安装失败'], notify: ['正在发送通知', '通知发送失败'], forget: ['正在移除通知', '移除失败'] };
/* 下载、启用、停用、删除之后给运营商的通知：n 开头的还在卡里没发，s 开头的发过了 */
const NOTE = { install: '下载通知', enable: '启用通知', disable: '停用通知', delete: '删除通知' }, noteName = n => n.name || (n.iccid?.length > 4 ? '尾号 ' + n.iccid.slice(-4) : '未知 eSIM');
const noteOf = k => (k?.[0] === 's' ? X.esim?.sent?.find(x => 's' + x.id === k) : X.esim?.notes?.find(x => 'n' + x.seq === k));
const dayAt = t => { const d = new Date(t * 1000), p = v => String(v).padStart(2, '0'), c = `${p(d.getHours())}:${p(d.getMinutes())}`; return d.toDateString() === new Date().toDateString() ? '今天 ' + c : `${d.getMonth() + 1} 月 ${d.getDate()} 日 ${c}`; };
const esJob = (j, nm) => (j.state === 'running' ? card(`<div class="hd"><span>${KIND[j.kind]?.[0] || '正在操作'}${nm}</span><span class="num">${j.percent}%</span></div><div class="bar"><i style="width:${j.percent}%"></i></div><div class="dim">${j.line ? `卡 ${esjl() + 1} · ` : ''}${esc(j.step || '正在准备')}</div>`) + (j.can_cancel && j.kind !== 'scan' ? btn('es:cancel', '停止') : '') : '')
  + (j.state === 'failed' ? card(`<div class="bad"><b>${KIND[j.kind]?.[1] || '操作失败'}${nm}</b></div><div style="margin-top:6px">${esMine() ? '' : `卡 ${esjl() + 1}：`}${esc(j.error)}</div>`) + btn('es:dismiss', '好') : '');
function esimPart() {
  const e = X.esim, j = e?.job || {}, p = e?.profiles?.find(x => x.iccid === j.iccid), nm = j.kind === 'scan' || j.kind === 'rename' ? '' : ' ' + esc(p ? esName(p) : j.name || ''); let h = '';
  if (X.esimOff === 1 && !e) return blank('esim', '设备暂不支持 eSIM 功能', '需要设备版本 6.0 或更高。');
  if (!e) return reading(X.esl ? '' : '正在连接');
  h += esJob(j, nm);
  if (j.state === 'confirm') return h + `<div class="who">${feat('esim', 'big')}<div><b>${esc(j.name || '未命名')}</b><span>${esc(j.provider)}</span></div></div>` + btn('es:yes', j.need_code ? '填写确认码并安装' : j.line ? `安装到卡 ${esjl() + 1}` : '安装到设备内的 SIM 卡', 'fill') + btn('es:no', '取消安装') + note((j.need_code ? '需填写运营商提供的确认码。' : '') + '安装后不会自动启用。');
  if (e.card !== 'euicc') { if ((j.state === 'running' || j.state === 'failed') && esMine()) return h; return h + (e.card === 'ordinary' ? blank('sim', '此卡不支持 eSIM', '将支持 eSIM 的实体卡（如 9eSIM、eSTK）插入' + esn() + ' 卡槽，然后重新读取。') + btn('es:scan', '重新读取') : e.card === 'builtin' ? blank('sim', esn() + ' 正在使用内置卡', `请先将${esn()} 切换为实体卡。`) + btn('es:scan', '重新读取') : e.card === 'full' ? blank('sim', '需重新上电', `SIM 卡通道已占满，重新上电后才能读取。${esn()} 将断开约 30 秒。`) + btn('es:power', '重新上电并读取', 'fill') : e.card === 'none' ? blank('sim', esn() + ' 卡槽未插卡', '插入 SIM 卡后重新读取。') + btn('es:scan', '重新读取') : blank('esim', '未读取', esc(e.message) || '读取后显示卡内 eSIM。') + btn('es:scan', '读取', 'fill')); }
  if (!e.writable && e.message && j.state !== 'running') h += note(esc(e.message));
  h += grp(...(e.profiles.length ? e.profiles.map(q => li('go:esim1:' + q.iccid, `${esc(esName(q))}${q.enabled ? '<span class="tag">使用中</span>' : ''}`, { html: 1, sub: q.provider ? opTag({ operator: q.provider }) : '未知运营商', ic: pic('esim', q.enabled ? 'sim' : '', q.enabled ? '' : 'idle') })) : ['<div class="empty">此卡暂无 eSIM</div>']));
  if (e.writable && !esRun()) h += btn('scan', '使用二维码', 'fill', 'scan') + `<div class="pair">${btn('album', '从相册选择图片')}${btn('code', '手动输入')}</div>`;
  return h + grp(e.free > 0 ? ro('剩余空间', Math.round(e.free / 1024) + ' KB') : '', e.notes ? li('go:esnote', 'eSIM 通知', { val: e.receipts > 0 ? e.receipts + ' 条待发送' : '' }) : e.receipts > 0 ? ro('待发送的通知', e.receipts + ' 条') : '', ro('EID', X.eid ? e.eid : '••••••••', { act: `<button class="lnk" data-a="eid">${X.eid ? '隐藏' : '显示'}</button>` })) + btn('es:scan', '重新读取此卡');
}
const MODES = [['4G_AND_5G', '自动', '优先使用 5G，无 5G 时使用 4G', '推荐'], ['Only_5G', '仅 5G SA', '无 5G SA 信号时断网'], ['LTE_AND_5G', '仅 5G NSA', '同时使用 5G 和 4G'], ['Only_LTE', '仅 4G', '省电，网速较慢']];
const BANDS = { sa: ['5G SA 频段', 'sa_bands', 'nr_sa', 'band.set_nr_sa', 'n'], nsa: ['5G NSA 频段', 'nsa_bands', 'nr_nsa', 'band.set_nr_nsa', 'n'], lte: ['4G 频段', 'lte_bands', 'lte', 'band.set_lte', 'B'] };
const tuneName = b => (X.dev?.tune?.kind === 'lte' ? 'B' : 'n') + b;
const nums = s => String(s || '').split(',').map(Number).filter(Boolean), bandNow = k => nums(S.net[BANDS[k][1]]), bandAll = k => S.net.band_capabilities?.[BANDS[k][2]] || nums(S.net[{ sa: 'nr_sa_supported_bands', nsa: 'nr_nsa_supported_bands', lte: 'lte_supported_bands' }[k]]);
const bandText = k => { const c = bandNow(k), a = bandAll(k); return !c.length || c.length >= a.length ? '不限' : c.length > 4 ? `${c.length} 个` : c.map(b => BANDS[k][4] + b).join('、'); };
const locked = s => /[1-9]/.test(s || '');
const NAT = { full_cone: ['NAT1', '全锥形，联机最顺畅。'], restricted_cone: ['NAT2', '受限锥形，联机通常正常。'], port_restricted_cone: ['NAT3', '端口受限，可能无法与 NAT4 设备联机。'], symmetric: ['NAT4', '对称形，联机常失败。'], open: ['公网地址', '公网地址，无限制。'], firewalled: ['公网地址', '公网地址，外来连接被过滤。'], no_nat: ['公网地址', '公网地址。'], udp_blocked: ['UDP 不可用', 'UDP 可能被拦截，或检测服务器无法连接。'] };
const REC = { online: '网络正常', offline: '网络中断，正在恢复', cooldown: '刚完成重连，稍后检测', limit_reached: '重连次数已达上限，请稍后再试', waiting: '等待首次检测', waiting_cellular: '等待蜂窝网络就绪', manual_pause: '蜂窝数据已关闭，检测暂停', clock_unavailable: '等待设备校准时间', storage_failed: '设置保存失败' };
const devIcon = c => { const n = (c.name || '').toLowerCase(); return /ipad|tablet|matepad|kindle|平板/.test(n) ? ['tablet', 'wifi'] : /tv|电视|投影|chromecast/.test(n) ? ['tv', 'wifi'] : /macbook|imac|mac-|\bmac\b|laptop|desktop|thinkpad|matebook|-pc|windows|surface|电脑|笔记本/.test(n) ? ['laptop', 'wifi'] : !c.band ? ['lan', 'wifi'] : ['phone', 'wifi']; };
const bandName = c => ({ '2g': '2.4 GHz', '5g': '5 GHz', '6g': '6 GHz' }[c.band] || '网线或 USB') + (c.guest ? ' · 访客' : '');
const CMDS = [[['剩余流量', '10086', 'CXSJLL'], ['话费余额', '10086', 'YE'], ['上月账单', '10086', 'ZD']], [['剩余流量', '10010', 'CXLL'], ['话费余额', '10010', 'KYYE'], ['上月账单', '10010', 'SYZD']], [['套餐余量', '10001', '108'], ['话费余额', '10001', '102'], ['上月账单', '10001', '103']]];
const opIdx = (c = 0) => { const n = own(c), mcc = n0(n?.mcc) || n0(String(n?.plmn || '').slice(0, 3)); return !n || (mcc ? mcc !== 460 : !c) ? -1 : ['中国移动', '中国联通', '中国电信'].indexOf(oper(n)); };
/* 三张卡的短信，新的在前。卡 1 的在 datad 里，卡 2、卡 3 的在各自的模块里，由 topflow-linkd 读 */
const smsWhen = t => { const m = /^(\d+)-(\d+) (\d+):(\d+)/.exec(t || ''); if (!m) return 0; const n = new Date(), d = new Date(n.getFullYear(), m[1] - 1, +m[2], +m[3], +m[4]); if (d - n > 864e5) d.setFullYear(n.getFullYear() - 1); return d / 1000; };
const msgs = () => [...(S.sms?.list || []).filter(m => m.tag !== 4).map(m => ({ ...m, c: 0, key: String(m.id), at: m.received_at || smsWhen(m.date), out: m.tag === 2 || m.tag === 3, failed: m.tag === 3 })), ...(X.smsl || []).map(m => ({ ...m, c: SIMN.indexOf(m.card), key: m.card + '.' + m.id }))].map(m => ({ ...m, to: m.failed ? '发送失败 ' : m.out ? '发送至 ' : '' })).sort((a, b) => b.at - a.at || b.id - a.id);
const msg = key => msgs().find(m => m.key === key);
const unread = () => n0(S?.sms?.unread) + (X.smsc || []).reduce((a, c) => a + n0(c.unread), 0);
const smsDo = async (what, body) => { const r = await ask(9470, 'POST', '/sms/' + what, body, { timeout: 60000 }); await load.sms().catch(() => { }); if (r.status !== 200) throw new Fail(r.j?.error || '操作失败，请重试'); };
const acct = id => { const i = SIMN.indexOf(id), a = X.dev?.accounts?.[i]; return i > 0 ? { used: n0(a?.used), plan: n0(a?.plan), on: !!a?.on, day: n0(a?.day), known: !!a } : { used: month(), plan: quota(), on: limited(), day: resetDay(), known: true }; };
const usageCard = () => ['usage', 'day'].includes(cur()[0]) && SIMN.includes(cur()[1]) ? cur()[1] : SIMN[0], dayName = k => { const t = new Date(Date.now() - k * 864e5); return `${t.getMonth() + 1} 月 ${t.getDate()} 日`; };
function clearDay(d = resetDay()) {
  if (!d) return null; const t = new Date(), mk = (y, m) => new Date(y, m, Math.min(d, new Date(y, m + 1, 0).getDate()));
  let a = mk(t.getFullYear(), t.getMonth()), b; if (t < a) { b = a; a = mk(t.getFullYear(), t.getMonth() - 1); } else b = mk(t.getFullYear(), t.getMonth() + 1);
  return { d, next: `${b.getMonth() + 1} 月 ${b.getDate()} 日清零`, days: Math.floor((t - a) / 864e5) + 1 };
}

/* 流量页的月报 */
const monthPart = () => {
  const o = X.stmo; if (!o) return stWait(o);
  const tot = o.down + o.up, pt = o.prev_total, ms = o.months || [], dl = o.daily.map(x => o.current && x[0] > o.gone ? -1 : x[1] + x[2]);
  return `<div style="margin:0 16px 12px">${seg('stmo', ms.slice(0, 4).map(m => [m, m % 100 + ' 月']), o.month)}</div>`
    + card(cells([`${o.month % 100} 月合计`, gb(tot)], ['日均', gb(o.avg)], ['比上月', pt > 0 ? (tot >= pt ? '+' : '') + Math.round((tot - pt) * 100 / pt) + '%' : '-']))
    + group('每天') + card(bars(dl, '1 日', o.days + ' 日')) + (o.peak > 0 ? note(`用量最高日为 ${o.peak_day} 日，${gb(o.peak)}。`) : '')
    + group('各卡用量') + grp(...o.cards.map(c => ro(wayText(c.id), gb(c.down + c.up), { sub: [c.prev ? '上月 ' + gb(c.prev) : '', c.outs ? `断线 ${c.outs} 次，共 ${c.out_min} 分钟` : '无断网记录', c.tests ? `测速平均 ${Math.round(c.sp_down)} Mbps` : ''].filter(Boolean).join(' · ') })))
    + (o.devices?.length ? group('设备用量排行') + `<div class="grp">${o.devices.slice(0, 10).map((d, i) => li('go:stdev:' + d.mac, `${i + 1}. ${d.name}`, { val: gb(d.down + d.up) }) + meter(d.share)).join('')}</div>` : '')
    + (o.sites?.length ? group('网站和应用用量排行') + grp(...o.sites.slice(0, 10).map(t => ro(t.name, gb(t.down + t.up)))) : '')
    + note('每月 1 日提醒查看上月月报。数据与运营商略有差异。');
};

/* 首页上的一张卡：三张卡样子一样。点按看这张卡的流量，没插卡就去 SIM 卡页 */
const homeCard = i => {
  const m = S.modems?.[i], n = m?.net || S.net, none = m ? noCard(m.sim?.state) : /absent|no_sim|undetected/.test((S.sim?.state || '') + (S.sim?.modem_state || '')), v = i ? dbm(n) : mainV(), l = v < 0 ? level(v) : -1, x = line(i), a = acct(SIMN[i]);
  const st = none ? '未安装 SIM 卡' : x?.card === false ? '号码已停用' : x?.on === false ? '蜂窝数据已关闭' : !i && /no_service/i.test(S.net.type || '') ? '无服务' : !i && unreg(S.net) ? '未注册' : !up(i ? m.wwan : m?.wwan || { status: S.net.wan_status }) ? offWord((i ? n : S.net).type, v) : v >= 0 ? '在线' : '';
  const sig = st ? `<span class="hv${/无服务|未连接|未注册/.test(st) ? ' lv1' : ''}">${st}</span>` : `<span class="hs lv${l}" role="img" aria-label="信号${WORD[l]}">${[0, 1, 2, 3, 4].map(k => `<i class="${k < LIT[l] ? '' : 'un'}" style="height:${7 + k * 3}px"></i>`).join('')}</span><span class="hv"><b class="num lv${l}">${neg(v)}</b> dBm</span>`;
  const use_ = none ? '<div class="hu"><span>插卡后单独统计流量</span></div>' : !a.known ? `<div class="hu"><span>${X.dev ? '暂未读取到流量' : X.devOff ? '需要设备版本 6.2 或更高' : '正在载入'}</span></div>`
    : `<div class="hu"><span>本期 <b class="num">${gb(a.used)}</b>${a.plan ? ` / ${gb(a.plan)}` : ''}</span><span class="${a.plan && a.used >= a.plan ? 'bad' : ''}">${!a.plan ? '未设置套餐' : a.used >= a.plan ? '已超出 ' + gb(a.used - a.plan) : '剩余 ' + gb(a.plan - a.used)}</span></div>`;
  return `<button class="hc" data-a="go:${none ? 'sim' : 'usage:' + SIMN[i]}"><div class="ht"><b>${ttl(wayText(SIMN[i]))}</b>${none ? '' : opTag(own(i))}<span class="hbd">${none || (v >= 0 && st !== '在线') ? '' : esc(bandOf(i ? n : { ...n, nr_band: S.net.nr_band }))}</span>${sig}</div>${use_}${!none && a.known && a.plan ? `<div class="bar k${i + 1}"><i style="width:${Math.min(100, a.used * 100 / a.plan)}%"></i></div>` : ''}</button>`;
};

/* ------------------------------------------------------------ 菜单：分组、名称和顺序三端相同（屏幕 make_ui.py 的设置页，网页后台的 NAV），tools/check_menu.py 核对
   [页面, 名称, 图标, 搜索用的别名, 右边的字]。页面里带冒号的是直接执行的操作 */
const MENU = [
  ['蜂窝网络', [['sim', 'SIM 卡', 'sim', '换卡 切换 停用 启用此号码 实体卡 内置卡'], ['mobile', '蜂窝数据选项', 'mobile', '上网 流量开关 数据开关', () => dataOn() ? '已打开' : '已关闭'], ['mode', '网络模式与频段', 'mode', '5G 4G SA NSA 锁频 选频', () => MODES.find(m => m[0] === S.net.net_select || (m[0] === '4G_AND_5G' && S.net.net_select === 'WL_AND_5G'))?.[1]], ['multi', '聚合与断线切换', 'agg', '链路聚合 多卡 备用卡 换卡 自动选线', () => S.aggregation ? aggOn() ? '聚合已打开' : '聚合已关闭' : ''], ['data', '流量', 'data', '用量 统计', () => gb(SIMN.reduce((t, id) => t + acct(id).used, 0))], ['sms', '信息', 'sms', '短信 验证码 清空 删除', () => unread() ? unread() + ' 条未读' : ''], ['check', '网络检测', 'check', '诊断 网速 信号']]],
  ['分流与代理', [['split', '分流', 'split', '国外 国内 AI 出口 走哪张卡', () => ({ none: '不分流', kind: '按目的地', share: '多卡均衡' }[X.sp?.mode] || '')], ['proxy', '代理', 'proxy', '节点 订阅 VPN 翻墙 机场', () => X.px ? PXST[X.px.state] || '' : '']]],
  ['无线局域网与设备', [['wifi', '无线局域网', 'wifi', 'WiFi 密码 热点 二维码 NFC'], ['devices', '设备', 'devices', '连接 屏蔽 拉黑 黑名单', () => (S.clients?.list?.length || 0) + ' 台'], ['care', '上网时间', 'hours', '家长 孩子 断网 时间安排 时间额度'], ['block', '广告拦截', 'block', '开屏广告 恶意网站 去广告 放行', () => X.care?.block?.on ? '已打开' : '']]],
  ['通用', [['look', '外观', 'screen', '颜色 风格 主题 深色 浅色 玻璃'], ['cool', '风扇与散热', 'cool', '温度 液冷 噪音 发热', () => S.thermal?.cpu_celsius != null ? Math.round(S.thermal.cpu_celsius) + '°' : ''], ['power', '电池', 'power', '充电 电量 直供电', () => S.battery ? S.battery.percent + '%' : ''], ['auto', '自动维护', 'auto', '自动恢复 断网重连 定时重启'], ['backup', '备份与恢复', 'backup', '导出设置 还原'], ['remote', '远程访问', 'remote', 'Tailscale 外出 新短信提醒 推送 Bark ntfy', () => !X.remote ? '' : X.remote.on ? { on: '已连接', login: '等待登录', starting: '正在连接' }[X.remote.state] || '未连接' : '已关闭'], ['about', '关于本机', 'about', '版本 型号 IMEI 阻止系统更新 升级'], ['web:', '打开网页后台', 'web', '原厂 管理'], ['reboot:', '重新启动设备', 'reboot', '重启'], ['poweroff:', '关机', 'off', '关闭电源']]],
];
/* 不在设置页上、但可以搜到的：[页面, 名称, 图标, 在哪里, 别名] */
const DEEP = [
  ['mobile', '数据漫游', 'mobile', '蜂窝数据选项', '境外 国外 出国'], ['mobile', '漫游时优先保证短信接收', 'mobile', '蜂窝数据选项', '收不到短信 SA'], ['nets', '网络选择', 'nets', '蜂窝数据选项', '搜网 选网 运营商 手动'], ['apn', '蜂窝数据网络', 'apn', '蜂窝数据选项', 'APN 接入点'],
  ['sim', '管理 eSIM', 'esim', 'SIM 卡', '切换 安装 删除 号码'], ['scan:', '添加 eSIM', 'scan', '首页', '扫码 二维码'], ['tune', '信号优化', 'tune', '网络模式与频段', '最快频段 提速 网速慢'], ['cells', '小区锁定', 'cells', '网络模式与频段', '基站 PCI 锁小区'],
  ['multi', '链路聚合', 'agg', '聚合与断线切换', '多卡叠加 提速'], ['multi', '断线切换', 'agg', '聚合与断线切换', '备用卡 断线换卡'],
  ['usage', '蜂窝数据用量', 'usage', '流量', '套餐 清零日 校准 月报 剩余'], ['strank', '流量排行', 'rank', '流量', '设备 网站 应用 谁在用'], ['stexp', '导出与清除', 'export', '流量', 'CSV 表格 Excel'], ['query', '查询流量与话费', 'query', '信息', '余额 10086 10010 10001'], ['sms', '清空短信', 'smsclear', '信息', '删除 全部 短信已满'],
  ['find', '信号检测', 'find', '网络检测', '位置 信号强度 dBm'], ['speed', '测速', 'speed', '网络检测', '网速 Speedtest'], ['stsp', '测速记录', 'speeds', '测速', '定时测速'], ['stq', '网络质量', 'quality', '网络检测', '延迟 丢包 断网记录 可用率'], ['stcells', '信号与基站记录', 'signal', '网络检测', '历史'], ['stnbr', '周边小区', 'nbr', '网络检测', '扫描 基站'], ['nat', 'NAT 类型', 'nat', '网络检测', '游戏 联机'],
  ['rp', '规则与策略组', 'split', '分流', '高级 规则 网址'], ['rpconns', '连接记录', 'split', '规则与策略组', '出口'], ['splitdev', '单独设置的设备', 'split', '分流', '每台设备 使用的 SIM 卡'], ['pxout', '节点出站', 'nodeout', '代理', '节点使用哪张卡'], ['proxy', '纯净度检测', 'purity', '代理', 'IP 可信分'], ['proxy', '断线保护', 'proxy', '代理', '泄漏'],
  ['guest', '访客网络', 'guest', '无线局域网', '客人'], ['radio', '信道、带宽与功率', 'radio', '无线局域网', 'WiFi 信号'], ['wifi', 'NFC 快速连接', 'wifi', '无线局域网', '轻触'], ['devices', '限速', 'devices', '设备', '网速限制 出口'],
  ['auto', '每天定时重新启动', 'auto', '自动维护', '重启'], ['remote', '新短信推送提醒', 'remote', '远程访问', 'Bark ntfy 通知'], ['about', '阻止系统更新', 'about', '关于本机', '中兴 FOTA 升级'], ['power', '优化电池充电', 'power', '电池', '80% 充满'],
];
const doOf = p => p.endsWith(':') ? p.slice(0, -1) : 'go:' + p;
/* 名称以它开头的在前，名称里有的其次，别名里有的最后。空格隔开的几个词都要有 */
function finds(q) {
  const w = q.toLowerCase().split(/\s+/), all = [...MENU.flatMap(([g, l]) => l.map(([p, t, i, k]) => [p, t, i, '设置', g + ' ' + k])), ...DEEP], rank = ([, t, , up, k]) => { const n = t.toLowerCase(), a = `${n} ${up} ${k}`.toLowerCase(); return !w.every(x => a.includes(x)) ? 9 : n.startsWith(w[0]) ? 0 : w.some(x => n.includes(x)) ? 1 : 2; };
  return all.map(x => [rank(x), x]).filter(x => x[0] < 9).sort((a, b) => a[0] - b[0]).map(([, [p, t, i, up]]) => [doOf(p), t, i, up]);
}
const PAGES = {
  home() {
    const b = S.battery, max = Math.max(65536, ...X.rx, ...X.tx) * 1.1;
    return `<div class="hst"><span>${esc(S.device?.market_name || 'TopFlow')}</span><span>${fails > 1 ? '连接断开' : b ? `${away() ? '远程　' : ''}${b.charger_connect ? '充电中 ' : ''}电量 ${b.percent}%` : ''}</span></div>
      ${doing()}${alerts().map(([t, p]) => `<button class="alert" data-a="${p === 'power_menu' ? 'reboot' : 'go:' + p}">${ic('alert')}<span>${esc(t)}</span>${ic('chev')}</button>`).join('')}
      <div class="grp hcs">${SIMN.slice(0, S.modems?.length || 1).map((_, i) => homeCard(i)).join('')}</div>
      ${card(`<div class="tk"><span>网速</span><span>聚合 ${aggOn() ? `${S.aggregation?.online_path_count ?? 0}/${S.aggregation?.path_count ?? 3} 在线` : '已关闭'} · ${S.clients?.list?.length || 0} 台设备</span></div><div class="rate num"><span class="dn">${ic('down')} ${speed(n0(S.traffic?.rx_speed))}</span><span class="up">${ic('up')} ${speed(n0(S.traffic?.tx_speed))}</span></div>${chart([[X.rx, 'var(--info)'], [X.tx, 'var(--data)']], max, '最近 2 分钟网速')}`)}
      ${grp(li('go:sim', 'SIM 卡', { ic: feat('sim') }), li('scan', '添加 eSIM', { ic: feat('scan') }), li('go:devices', '设备', { val: (S.clients?.list?.length || 0) + ' 台', ic: feat('devices') }), li('go:cool', '风扇与散热', { val: S.thermal?.cpu_celsius != null ? Math.round(S.thermal.cpu_celsius) + '°' : '', ic: feat('cool') }))}`;
  },
  net() {
    const go = p => { const [k, t, i, , v] = MENU[0][1].find(x => x[0] === p); return li('go:' + k, t, { ic: feat(i), val: v?.() || '' }); };
    return top_('蜂窝网络', '', 1) + doing() + grp(...['sim', 'mobile', 'mode', 'multi', 'data'].map(go))
      + group('网络检测') + grp(li('go:find', '信号检测', { ic: feat('find') }), li('go:speed', '测速', { ic: feat('speed') }), li('go:check', '更多检测与记录', { ic: feat('check') })) + group('各卡状态') + (S.modems || []).map(modemCard).join('');
  },
  mobile() {
    return top_('蜂窝数据选项') + doing() + grp(sw('data', '蜂窝数据', dataOn(), (dataOn() ? '已连接，' : '已断开，') + dataCards()), sw('roam', '数据漫游', S.net.roaming_allowed === 1, S.net.roaming === 'Roaming' ? '正在漫游' + (roamOn(0) ? `（${roamOn(0)}）` : '') : S.net.roaming_allowed === 1 ? '已打开' : '已关闭'), X.dev ? sw('guard', '漫游时优先保证短信接收', X.dev.sms.guard, X.dev.sms.guarding ? '正在漫游，当前未使用 SA' : X.dev.sms.guard ? '已打开，漫游时停用 SA' : '部分境外 SIM 卡在 SA 漫游时无法接收短信') : '')
      + grp(li('go:nets', '网络选择', { ic: feat('nets'), val: X.dev?.select.manual === 1 ? '手动' : X.dev?.select.manual === 0 ? '自动' : '' }), li('go:apn', '蜂窝数据网络', { ic: feat('apn') })) + note('漫游可能会产生额外费用，请先咨询运营商。');
  },
  /* 多张卡怎么一起用、断了换哪张 */
  multi() {
    const s = X.sts, fo = s?.failover || {};
    return top_('聚合与断线切换') + doing() + (S.aggregation ? grp(sw('agg', '链路聚合', aggOn(), aggOn() ? `${S.aggregation.online_path_count ?? 0}/${S.aggregation.path_count ?? 3} 路在线` : '多张卡合并使用')) : '')
      + (!s ? stWait(s) : group('断线切换') + grp(sw('stfo', '卡 1 异常时自动切换', fo.on, fo.line >= 0 ? `当前使用${wayText(fo.id)}：${fo.why}` : '连续 3 分钟异常时切换，恢复后切回'), ...(fo.on && fo.cards ? fo.cards.slice(1).map(c => sw('stsub:' + c.id, wayText(c.id) + ' 可作备用', c.use, c.why)) : []))
      + (fo.cards ? group('各卡断线后') + grp(...fo.cards.map(c => `<div class="li"><span class="tx"><span>${wayHtml(c.id)}</span><span class="sub">${esc(c.down)}</span></span></div>`)) + note('卡 1 持续无法连接时将自动重连，可在“自动维护”中设置。') : ''));
  },
  check() {
    const q = X.sts?.quality?.[0];
    return top_('网络检测') + grp(li('go:find', '信号检测', { ic: feat('find'), sub: '寻找最佳位置' }), li('go:speed', '测速', { ic: feat('speed') }), li('go:stq', '网络质量', { ic: feat('quality'), sub: '延迟、断网记录', val: q?.minutes ? trim0(n0(q.avail).toFixed(1)) + '%' : '' }))
      + grp(li('go:stcells', '信号与基站记录', { ic: feat('signal') }), li('go:stnbr', '周边小区', { ic: feat('nbr') }), li('go:nat', 'NAT 类型', { ic: feat('nat'), sub: '联机游戏' }));
  },
  find() {
    const v = mainV(), l = v < 0 ? level(v) : -1, f = X.find, best = Math.max(...f), worst = Math.min(...f);
    return `<div class="hero ${l < 0 ? '' : 'q' + l}" ><div class="top" style="padding:0 0 8px"><button class="bk" data-a="back" aria-label="返回" style="background:rgba(0,0,0,.12)">${ic('back')}</button><h1>信号检测</h1></div><div class="big"><div><div class="lb">信号${l < 0 ? '' : WORD[l]}</div><div class="v num" style="font-size:88px;line-height:92px">${v < 0 ? neg(v) : '--'}<i> dBm</i></div></div><div class="sig">${[0, 1, 2, 3, 4].map(i => `<i class="${l >= 0 && i < LIT[l] ? '' : 'un'}" style="height:${18 + i * 15}px"></i>`).join('')}</div></div><div class="lb" style="margin-top:8px">${!f.length ? '暂无读数' : v >= best ? '当前为最佳位置' : `比最佳位置低 ${best - v} dB`}</div></div>
      <div class="main">${card(`<div class="hd"><span>最近 ${f.length} 次</span><span class="num">${f.length ? `最佳 ${neg(best)} · 最差 ${neg(worst)}` : ''}</span></div>${chart([[f.map(x => Math.max(1, x + 125)), 'var(--info)']], 70, '信号变化')}`)}${grp(...(S.modems || []).slice(1).map((m, i) => `<div class="li"><span class="tx"><span>${ttl(wayText(m.id))}　${opTag(own(i + 1))}</span></span><span class="val">${dbm(m.net) < 0 ? neg(dbm(m.net)) + ' dBm' : up(m.wwan) ? '暂无读数' : offWord(m.net?.type, 0)}</span></div>`))}${note('缓慢移动设备，数值变绿即为较佳位置。')}${btn('x:find', '重新开始')}</div>`;
  },
  speed() {
    const v = X.dev?.speed, j = X.dev?.job || {}, run = j.kind === 'speed' && j.state === 'running', st = run ? v.stage : '', mb = x => x >= 100 ? x.toFixed(0) : x > 0 ? x.toFixed(1) : '--', big = st === 'ping' ? v.ping : st === 'up' ? v.up : v?.down || 0;
    if (!v) return top_('测速') + (X.dev || X.devOff ? blank('speed', '需要设备版本 6.2 或更高', '安装后重新打开。') : reading());
    return top_('测速') + `<div style="margin:0 16px 10px">${seg('x:spsrv', [[0, 'Cloudflare'], [1, '全球网测']], X.spsrv || 0)}</div><div style="margin:0 16px 14px">${seg('x:spl', [['', '全部'], ['5G', '卡 1'], ['4G1', '卡 2'], ['4G2', '卡 3']], X.spl || '')}</div><div class="bigv"><div class="k">${{ ping: '延迟', up: '上传速度' }[st] || '下载速度'}</div><div class="v num">${mb(big)}<i> ${st === 'ping' ? 'ms' : 'Mbps'}</i></div><div class="bar"><i style="width:${run ? j.percent : v.at ? 100 : 0}%"></i></div><div class="s"><span>${run ? esc(j.step || '正在准备') : X.sperr ? esc(X.sperr) : v.at ? `测速完成${v.line ? '，' + esc(v.line) : ''}，消耗 ${Math.round(v.used / 1048576)} MB` : '未检测'}</span></div></div>` + btn('speed', run ? '停止' : v.at ? '重新测速' : '开始', 'fill').replace(' disabled', '')
      + grp(ro('下载', v.down > 0 ? mb(v.down) + ' Mbps' : '--'), ro('上传', v.up > 0 ? mb(v.up) + ' Mbps' : '--'), ro('延迟', v.ping > 0 ? Math.round(v.ping) + ' ms' : '--'), ro('抖动', v.ping > 0 ? Math.round(v.jitter) + ' ms' : '--'), ro('节点', v.node || COLO[v.colo] || v.colo || '--'), sw('x:splite', '省流量', X.splite, X.splite ? '最多消耗 60 MB，高速网络下结果偏低' : '已关闭，最多消耗 240 MB')) + grp(li('go:stsp', '测速记录', { ic: feat('speeds'), sub: '定时测速' })) + note('测试设备自身网速，不含无线局域网。Cloudflare 节点位于境外，适合境外 SIM 卡；全球网测使用境内节点，适合境内 SIM 卡。') + group('其他测速软件') + grp(li('openapp:taier', '全球网测', { sub: '适用于境内 SIM 卡，节点覆盖国内各省', ic: feat('speed') }), li('openapp:speedtest', 'Speedtest', { sub: '适用于境外 SIM 卡，节点覆盖全球', ic: feat('speed') })) + note('使用手机测速时，请连接 TopFlow 的无线局域网并靠近设备。未安装时将打开下载页。');
  },
  nets() {
    const d = X.dev, all = !!d?.selects, c = netSel(), l = c?.list || [], man = c?.manual === 1, rat = { 0: '2G', 2: '3G', 7: '4G', 9: '4G', 11: '5G', 12: '5G', 13: '5G' };
    if (!d) return top_('网络选择') + (X.devOff ? blank('globe', '设备暂不支持此功能', '需要设备版本 6.1 或更高。') : reading());
    return top_('网络选择') + doing() + (all ? `<div style="margin:0 16px 14px">${seg('x:nsim', [[0, '卡 1'], [1, '卡 2'], [2, '卡 3']], X.nsim)}</div>` : '') + grp(pick('net:auto', '自动', !man, '自动选择，建议保持'), ...l.map((n, i) => pick('net:' + i, oper({ operator: n.name }, n.plmn) || n.plmn, man && n.state === 2, [rat[n.rat] || n.rat, n.plmn, n.state === 3 ? '此卡不可用' : n.state === 2 ? '使用中' : ''].filter(Boolean).join('，'), '', opLogo({ operator: n.name }, n.plmn) ? opImg(opLogo({ operator: n.name }, n.plmn), '') : ''))) + btn('netscan', l.length ? '重新搜索' : '搜索网络', l.length ? '' : 'fill') + note(`仅影响${all ? '此卡' : '卡 1'}，搜索和切换时断开 1 至 ${all && X.nsim ? 3 : 2} 分钟。手动选择后无网络时，请恢复自动。`);
  },
  mode() {
    const cur = S.net.net_select === 'WL_AND_5G' ? '4G_AND_5G' : S.net.net_select;
    return top_('网络模式与频段') + doing() + grp(...MODES.map(([v, t, s, g]) => pick('mode:' + v, t, v === cur, s, g))) + note('切换时短暂断网。') + group('仅使用选中的频段') + grp(...Object.keys(BANDS).map(k => li('go:band:' + k, BANDS[k][0], { val: bandText(k) }))) + btn('resetband', '恢复自动选频') + note('选中频段无信号时将断网。恢复自动选频会同时解除小区锁定。') + grp(li('go:tune', '信号优化', { ic: feat('tune'), val: X.dev?.tune?.locked ? '仅使用 ' + tuneName(X.dev.tune.locked) : X.dev?.tune ? '全部频段' : '' }), li('go:cells', '小区锁定', { ic: feat('cells'), val: locked(S.net.lock_nr_cell) || locked(S.net.lock_lte_cell) ? '已锁定' : '未锁定' }));
  },
  band(k) { X.pickb ??= { k, on: new Set(bandNow(k).length ? bandNow(k) : bandAll(k)) }; return top_(BANDS[k][0], act('x:ball', '全选')) + doing() + `<div class="chips">${bandAll(k).map(b => `<button data-a="x:b:${b}" class="${X.pickb.on.has(b) ? 'on' : ''}">${BANDS[k][4]}${b}</button>`).join('')}</div>` + btn('band:' + k, `仅使用这 ${X.pickb.on.size} 个`, 'fill') + note('选中频段无信号时将断网，可通过“恢复自动选频”还原。'); },
  cells() {
    const n = S.net, nr = n0(S.modems?.[0]?.net?.nr_rsrp ?? n.nr_rsrp) && n0(n.nr_channel) && /^n\d+/.test(n.nr_band || ''), lte = n0(n.lte_rsrp) && n0(n.lte_channel), a = locked(n.lock_nr_cell), b = locked(n.lock_lte_cell);
    return top_('小区锁定') + doing() + group('5G 当前小区') + (nr ? card(cells(['频段', n.nr_band], ['频点', n.nr_channel], ['PCI', n.nr_pci])) + btn('locknr', a ? '改为锁定此小区' : '锁定此小区') : reading('当前未连接 5G')) + (a ? note('已锁定：' + esc(n.lock_nr_cell)) : '') + group('4G 当前小区') + (lte ? card(cells(['频点', n.lte_channel], ['PCI', n.lte_pci])) + btn('locklte', b ? '改为锁定此小区' : '锁定此小区') : reading('当前未连接 4G')) + (b ? note('已锁定：' + esc(n.lock_lte_cell)) : '') + (a || b ? btn('unlockcell', '全部解除锁定', 'fill') : '') + note('仅在信号频繁切换时使用。锁定后只连接该小区，更换地点前请先解除。');
  },
  apn() {
    const s = X.aslot, a = X.apn[s];
    return top_('蜂窝数据网络') + doing() + `<div style="margin:0 16px 14px">${seg('aslot', [[1, '卡 1'], [201, '卡 2'], [101, '卡 3']], s)}</div>` + (a ? grp(pick('apn:auto', '自动', a.mode === 0, a.auto || '跟随 SIM 卡'), ...a.list.map((p, i) => pick('apn:' + i, p.profilename || p.wanapn, a.mode === 1 && a.on === p.profileId, p.wanapn))) + (s === 1 || a.card ? btn('apnadd', '添加 APN') : '') + (a.list.length ? group('编辑') + grp(...a.list.map((p, i) => a.card ? ro(p.profilename || p.wanapn, '', { sub: p.user ? '用户名 ' + p.user : p.wanapn, act: `<button class="lnk" data-a="apnedit:${i}">编辑</button><button class="lnk bad" data-a="apndel:${i}">删除</button>` }) : li('apnedit:' + i, p.profilename || p.wanapn, { val: p.wanapn }))) : '') : reading(tried.apn < 0 ? '无法读取此卡的 APN' : '')) + note(a?.card ? '可正常上网时无需更改。切换后无法连接时，自动恢复原 APN。' : '可正常上网时无需更改。如需填写用户名和密码，请使用原厂网页后台。');
  },
  nat() {
    const l = X.nat, r = l && (NAT[l.type] || ['无法判断', '网络不稳定或服务器无响应，请重新检测。']);
    return top_('NAT 类型') + doing() + `<div class="bigv"><div class="k">运营商侧</div><div class="v">${r ? r[0] : '未检测'}</div><div class="s"><span>${r ? r[1] : '轻点下方按钮开始检测。'}</span></div></div>` + grp(ro('设备防火墙后', l?.device?.nat_level ? 'NAT' + l.device.nat_level : '-')) + btn('nat', '检测', 'fill') + note('数字越小，联机越容易。');
  },
  sim() { return top_('SIM 卡') + doing() + [0, 1, 2].map(i => { const h = simCard(i); return h && grp(h); }).join('') + (tried.sim < 0 ? note('无法读取当前使用的 SIM 卡。') : '') + note('停用号码后，此 SIM 卡无法上网，也无法接收短信。关闭蜂窝数据后，仍可接收短信。重新启动后设置保留。') + group('SIM 卡内的 eSIM') + esSeg() + esimPart(); },
  esnote() {
    const e = X.esim, j = e?.job || {}; if (!e) return top_('eSIM 通知') + esSeg() + reading();
    const w = e.notes || [], d = e.sent || [], p = e.profiles?.find(x => x.iccid === j.iccid), nm = ['scan', 'rename'].includes(j.kind) || !(p || j.name) ? '' : ' ' + esc(p ? esName(p) : j.name), idle = !['running', 'confirm', 'failed'].includes(j.state);
    return top_('eSIM 通知') + esSeg() + esJob(j, nm)
      + (w.length ? group('待发送') + grp(...w.map(n => li('go:esmsg:n' + n.seq, NOTE[n.op] || '其他通知', { sub: `${noteName(n)} · ${n.why ? '发送失败' : '等待发送'}` }))) + (e.receipts > w.length ? note(`另有 ${e.receipts - w.length} 条未显示。`) : '') + (idle ? btn('esn:all', '全部发送', 'fill') : '') : '')
      + (d.length ? group('已发送') + grp(...d.map(n => li('go:esmsg:s' + n.id, NOTE[n.op] || '其他通知', { sub: `${noteName(n)} · ${dayAt(n.at)}` }))) : '')
      + (w.length || d.length ? note('下载、切换、删除 eSIM 后自动通知运营商。发送失败的通知保留在 SIM 卡内，联网后自动补发。') : idle ? blank('esim', '暂无通知', e.card === 'euicc' ? '下载、切换、删除 eSIM 后显示。' : '返回上一页读取 eSIM 后显示。') : '');
  },
  esmsg(k) {
    const n = noteOf(k), sent = k[0] === 's'; if (!n) return top_('通知详情') + reading('此通知已不存在');
    return top_('通知详情') + `<div class="who">${pic('esim', sent ? 'sim' : '', 'big' + (sent ? '' : ' idle'))}<div><b>${NOTE[n.op] || '其他通知'}</b><span>${sent ? '已发送' : n.why ? '发送失败' : '等待发送'}</span></div></div>`
      + grp(ro('eSIM', noteName(n)), sent ? ro('发送时间', dayAt(n.at)) : ro('失败原因', n.why || '尚未发送'), ro('运营商服务器', n.host || '-'), ro('ICCID', n.iccid || '-'))
      + (esRun() ? note('正在操作，完成后可更改。') : btn('esn:send', sent ? '重新发送' : '发送', 'fill') + (sent ? '' : btn('esn:forget', '从 SIM 卡移除', 'danger')) + note(sent ? '运营商未更新 eSIM 状态时，可重新发送。' : '移除后无法再发送，运营商无法收到此通知。'));
  },
  esim1(id) {
    const p = X.esim?.profiles?.find(x => x.iccid === id); if (!p) return top_('eSIM 详情') + reading('此 eSIM 已不在卡内');
    return top_('eSIM 详情') + `<div class="who">${pic('esim', p.enabled ? 'sim' : '', 'big' + (p.enabled ? '' : ' idle'))}<div><b>${esc(esName(p))}</b><span>${p.enabled ? '使用中' : '未启用'}</span></div></div>` + grp(ro('名称', p.nickname || p.name || '-', { act: X.esim.writable && !esRun() ? '<button class="lnk" data-a="es:name">编辑</button>' : '' }), ro('运营商', p.provider ? opTag({ operator: p.provider }) : '-', { html: 1 }), ro('ICCID', p.iccid)) + (!X.esim.writable || esRun() ? note(esRun() ? '正在操作，完成后可更改。' : '当前无法更改，请返回上一页重新读取。') : p.enabled ? note('无法删除使用中的 eSIM，请先切换到其他 eSIM。') : btn('es:on', '切换到此 eSIM', 'fill') + btn('es:del', '删除', 'danger') + note(`切换时，${esn()} 将断开约 30 秒。删除后无法撤销，多数激活码只能使用一次。`));
  },
  wifi() {
    const s = apShown(0), a = X.ap?.[s], w = X.wstate, rad = b => (w?.radios || []).find(r => r.band === b), gon = X.ap?.guest_2g?.on || X.ap?.guest_5g?.on;
    return top_('无线局域网', '', 1) + doing() + (!X.ap ? reading(tried.wifi < 0 ? '无法读取无线局域网设置' : '') : `${same(X.ap.main_2g, X.ap.main_5g) ? '' : `<div style="margin:0 16px 14px">${seg('x:wb', [['2g', '2.4 GHz'], ['5g', '5 GHz']], X.band)}</div>`}${a ? `<div class="qr">${qrOf(a)}</div><div class="qrc">使用相机扫描二维码以加入网络</div>${grp(ro('名称', a.ssid, { act: '<button class="lnk" data-a="wname:0">编辑</button>' }), ro('密码', !a.key ? '无密码' : X.reveal ? a.key : '••••••••', { act: `<button class="lnk" data-a="x:reveal">${X.reveal ? '隐藏' : '显示'}</button><button class="lnk" data-a="wkey:0">编辑</button>` }))}` : ''}`)
      + grp(li('go:guest', '访客网络', { val: X.ap ? gon ? '已打开' : '已关闭' : '', ic: feat('guest') }), li('go:devices', '设备', { val: (S.clients?.list?.length || 0) + ' 台', ic: feat('devices') }), li('go:radio', '信道、带宽与功率', { ic: feat('radio') }))
      + (w ? grp(sw('wonoff', '无线局域网', w.module?.user_enabled ?? w.module?.enabled, '关闭后手机也将断开连接'), sw('wband:2g', '2.4 GHz', rad('2g')?.enabled, '最大兼容性'), sw('wband:5g', '5 GHz', rad('5g')?.enabled, '速度快，穿墙能力弱'), S.nfc ? sw('nfc', 'NFC 快速连接', S.nfc.enabled, '手机轻触即可连接') : '') : '') + note('每次更改，无线局域网断开约 30 秒。');
  },
  guest() {
    const on = X.ap?.guest_2g?.on || X.ap?.guest_5g?.on, a = X.ap?.[apShown(1)], g = X.guest, left = Math.max(0, ...(g?.guests || []).map(x => n0(x.left_seconds))), m = g?.active_time_minutes, cnt = (g?.guests || []).reduce((s, x) => s + n0(x.clients), 0);
    return top_('访客网络') + doing() + (!X.ap ? reading() : grp(sw('guest', '访客网络', on, '访客专用，与局域网设备隔离')) + (on && a ? `<div class="qr">${qrOf(a)}</div><div class="qrc">使用相机扫描二维码以加入网络</div>` : '') + (a ? grp(ro('名称', a.ssid, { act: '<button class="lnk" data-a="wname:1">编辑</button>' }), ro('密码', a.key || '无密码', { act: '<button class="lnk" data-a="wkey:1">编辑</button>' })) : '') + card(`<div class="hd"><span>开放时长</span><span class="num">${on && m > 0 && left ? `剩余 ${Math.floor(left / 3600)}:${String(Math.floor(left / 60) % 60).padStart(2, '0')}` : ''}</span></div>${seg('gtime', [[0, '不限'], [120, '2 时'], [240, '4 时'], [480, '8 时'], [720, '12 时']], m)}`) + note('到时自动关闭。' + (cnt ? `当前有 ${cnt} 位访客在线。` : '')));
  },
  radio() {
    const r = X.radio?.[X.band]; const wifi = '正在保存，无线局域网将短暂断开';
    return top_('信道、带宽与功率') + doing() + `<div style="margin:0 16px 14px">${seg('x:wb', [['2g', '2.4 GHz'], ['5g', '5 GHz']], X.band)}</div>` + (!r ? reading(tried.radio < 0 ? '无法读取无线局域网设置' : '') : group('信道') + chips('ch', r.chs.map(c => [c, c || '自动']), r.ch) + card(`<div class="hd"><span>带宽</span><span>MHz</span></div>${r.ws.length > 1 ? seg('bw', r.ws.map(w => [w, w]), r.w) : '<div class="dim" style="margin-top:8px">此频段不支持更改带宽</div>'}`) + card(`<div class="hd"><span>发射功率</span><span>${r.pct >= 0 ? r.pct + '%' : ''}</span></div>${r.pct >= 0 ? seg('pw', [[20, '低'], [50, '中'], [80, '高'], [100, '最大']], r.pct) : '<div class="dim" style="margin-top:8px">无法读取发射功率</div>'}`)) + note('建议使用自动信道。带宽越大速度越快，周边无线局域网较多时窄带宽更稳定。降低功率可省电，但覆盖范围缩小。');
  },
  devices() {
    const l = S.clients?.list || [], b = S.clients?.blocked || [];
    return top_('设备', `<span class="dim">${l.length} 台在线</span>`) + doing() + (l.length ? grp(...l.map(c => li('go:device:' + c.mac, c.name || c.mac, { sub: [bandName(c), c.ip].filter(Boolean).join(' · '), ic: pic(...devIcon(c)) }))) : blank('phone', '暂无设备连接', '')) + (b.length ? group('屏蔽的设备') + grp(...b.map(m => `<div class="li"><span class="tx sel">${esc(m)}</span><button class="lnk" data-a="unblock:${esc(m)}">取消屏蔽</button></div>`)) : '');
  },
  device(mac) {
    const c = S.clients?.list?.find(x => x.mac === mac), me_ = c && c.ip === X.myip;
    return top_('设备详情') + doing() + `<div class="who">${c ? pic(...devIcon(c), 'big') : pic('phone', '', 'big idle')}<div><b>${esc(c?.name || mac)}</b><span>${c ? me_ ? '本机' : bandName(c) : '已断开'}</span></div></div>` + grp(ro('备注', c?.name || '-', { act: '<button class="lnk" data-a="rename">编辑</button>' }), ro('IP 地址', c?.ip || '-'), ro('MAC 地址', mac)) + (X.lan || X.px ? grp(X.lan ? li('go:egress:' + mac, '出口', { vhtml: egHtml(mac) }) : '', X.lan ? li('go:limit:' + mac, '限速', { val: lanOf(mac).down || lanOf(mac).up ? `↓${lanOf(mac).down || '-'} ↑${lanOf(mac).up || '-'} M` : '不限' }) : '') : '') + (c?.band && !me_ ? btn('block', '屏蔽此设备', 'danger') + note('屏蔽后无法连接此无线局域网，可在设备页的“屏蔽的设备”中取消屏蔽。') : '');
  },
  sms() {
    const all = msgs(), l = X.smsv < 0 ? all : all.filter(m => m.c === X.smsv), many = !!X.smsc, bad = many ? X.smsc.filter(c => (X.smsv < 0 || SIMN[X.smsv] === c.card) && !c.ok && c.why !== '正在载入') : [], full = many ? X.smsc.filter(c => c.max && c.total >= c.max - 5) : [], clr = l.length && many && X.smsc.some(c => c.mark != null);
    return top_('信息', act('compose', '新信息'), 1) + doing() + smsFix() + grp(li('go:query', '查询流量与话费', { ic: feat('query') }), clr ? li('smsclear', '清空短信', { ic: feat('smsclear'), val: `${X.smsv < 0 ? '全部' : `卡 ${X.smsv + 1}`} · ${l.length} 条` }) : '') + (many ? `<div style="margin:0 16px 14px">${seg('smsv', [[-1, '全部'], [0, '卡 1'], [1, '卡 2'], [2, '卡 3']], X.smsv)}</div>` : '')
      + bad.map(c => note(/^短信服务/.test(c.why) ? `${wayText(c.card)} 的${c.why}。` : `${wayText(c.card)} 的短信无法读取：${c.why}。`)).join('') + full.map(c => note(`${wayText(c.card)} 容量 ${c.max} 条，已用 ${c.total} 条。存满后无法接收新短信，请清理。`)).join('')
      + (l.length ? `<div class="grp">${l.slice(0, X.smsn).map(m => `<button class="li msg ${m.unread ? 'un' : ''}" style="display:block" data-a="go:sms1:${m.key}"><span class="h"><b>${esc(m.to + m.num)}</b><time>${many && X.smsv < 0 ? `${cardImg(m.c)}卡 ${m.c + 1} · ` : ''}${esc(m.date)}</time></span><p>${esc(m.text)}</p></button>`).join('')}</div>` + (l.length > X.smsn ? btn('smsmore', `显示更多 ${Math.min(50, l.length - X.smsn)} 条`) : '') : blank('mail', X.smsv < 0 ? '无信息' : `卡 ${X.smsv + 1} 无短信`, ''));
  },
  sms1(key) {
    const m = msg(key), can = m && /^\+?\d{3,20}$/.test(m.num);
    return top_(m ? m.to + m.num : '信息') + (m ? `<div class="msgat">${X.smsc ? `${cardImg(m.c)}卡 ${m.c + 1}　` : ''}${esc(m.date)}</div><div class="body sel">${esc(m.text)}</div>` + (can ? btn('reply', '回复') : '') + btn('delsms', '删除', 'danger') : reading('此短信已删除'));
  },
  query() {
    const i = opIdx(X.smsw); return top_('查询流量与话费') + doing() + (X.smsc ? `<div style="margin:0 16px 14px">${seg('smsw', [[0, '卡 1'], [1, '卡 2'], [2, '卡 3']], X.smsw)}</div>` : '')
      + (i >= 0 ? grp(...CMDS[i].map(([t, n, c], k) => li('cmd:' + k, t, { sub: `发送 ${c} 至 ${n}`, ic: feat('sms') }))) : note('查询指令以运营商说明为准。')) + btn('compose', '自定义短信') + note(`使用卡 ${X.smsw + 1} 发送，按资费计费。回复见“信息”。`);
  },
  usage(id) {
    id ||= SIMN[0]; const all = id === 'all', a = acct(id), c = clearDay(a.day), q = a.plan, m = a.used, i = SIMN.indexOf(id), sum = X.sts?.cards?.find(x => x.id === id), d = X.stc?.id === id ? X.stc : null;
    const top = top_('蜂窝数据用量') + doing() + `<div style="margin:0 16px 14px">${seg('uline', [...SIMN.map(x => [x, wayText(x)]), ['all', '月报']], id)}</div>`;
    if (all) return top + monthPart();
    return top + `<div class="bigv"><div class="k">本期用量</div><div class="v num">${gb(m).replace(/ (GB|MB)/, '<i> $1</i>')}</div>${q ? `<div class="bar${m >= q ? ' over' : ''}"><i style="width:${Math.min(100, m * 100 / q)}%"></i></div>` : ''}<div class="s"><span>${!q ? '未设置套餐流量' : m >= q ? '已超出 ' + gb(m - q) : '剩余 ' + gb(q - m)}</span><span class="dim">${c ? c.next : ''}</span></div></div>`
      + (sum ? card(cells(['今天', gb(two(sum.today))], ['昨天', gb(two(sum.yday))], ['本周', gb(two(sum.week))]) + cells(['日均用量', c ? gb(m / c.days) : '-'], ['累计', gb(two(sum.total))], ['统计起始', sum.since ? hm(sum.since).split(' ')[0] : '-'])) : grp(...(i ? [] : [ro('今天', gb(today()))]), ro('日均用量', c ? gb(m / c.days) : '-')))
      + (sum?.plan > 0 && sum.forecast >= 0 ? card(`<div class="hd"><span>按最近 7 天估算，月底预计用量</span><span class="${sum.over ? 'bad' : ''}">${gb(sum.forecast)}</span></div><div class="sub">套餐 ${gb(sum.plan)}${sum.used >= sum.plan ? '，已超出' : sum.over ? '，将超出，请控制用量' : '，充足'}</div>`) : '')
      + (a.known ? group('套餐') + grp(li('quota', '每月流量', { val: q ? gb(q) : '未填写' }), li('go:day:' + id, '清零日', { val: c ? `每月 ${c.d} 日` : '未设置' }), li('used', '校准已用流量', { val: gb(m) }), sw('limit', '流量提醒', a.on, '用量达 80% 和用尽时提醒')) : X.dev ? group('套餐') + note(noCard(S.modems?.[i]?.sim?.state) ? '未安装 SIM 卡。插卡后可设置套餐。' : '暂未读取到此卡流量，请稍后设置套餐。') : '')
      + (d ? group('最近 24 小时') + card(bars(d.hours.map(h => h[1] + h[2]), '24 小时前', '当前', [], id)) + group('最近 30 天') + card(bars(d.days.map(h => h[1] + h[2]), '30 天前', '今天', [], id)) + group('最近 7 天') + grp(...d.days.slice(-7).reverse().map((h, k) => ro(k ? dayName(k) : '今天（至今）', gb(h[1] + h[2])))) + group('最近 12 个月') + card(bars(d.months.map(h => h[1] + h[2]), String(d.months[0]?.[0] % 100) + ' 月', '本月', [], id)) : X.stOff ? '' : reading())
      + note('若要获取最准确的本期用量，请联系运营商。');
  },
  day(id) { return top_('清零日', `<span class="dim">${wayText(id || SIMN[0])}</span>`) + doing() + note('每月清零日期') + chips('day', Array.from({ length: 31 }, (_, i) => [i + 1, i + 1]), acct(id || SIMN[0]).day, 'c6'); },
  cool() {
    const c = S.cooling, z = (S.thermal?.zones || []).filter(x => /^(cpuss-0|battery|sys-therm-4|mdmss-0|pmx75_tz)$/.test(x.name)), N = { 'cpuss-0': '处理器', battery: '电池', 'sys-therm-4': '机身', 'mdmss-0': '基带', pmx75_tz: '电源芯片' };
    return top_('风扇与散热') + doing() + (c ? card(`<div class="hd"><span>风扇</span><span>${c.fan?.speed_percent ?? 0}%</span></div>${seg('fan', devOld() ? [['automatic', '原厂'], ['custom', '曲线'], ['always_on', '常开']] : [['off', '关闭'], ['automatic', '原厂'], ['custom', '曲线'], ['always_on', '常开']], fanMode())}${fanMode() === 'off' ? '<div class="dim" style="margin-top:10px">机身高于 75° 时自动打开</div>' : ''}`) + card(`<div class="hd"><span>液冷</span><span>${c.liquid?.active || c.liquid?.mode !== 'automatic' ? '运行中' : '待机'}</span></div>${seg('liq', [['automatic', '自动'], ['low', '低'], ['high', '高']], c.liquid?.mode)}`) : '') + group('温度') + grp(...z.map(x => ro(N[x.name], Math.round(x.celsius) + '°')));
  },
  power() {
    const b = S.battery || {}, d = S.power?.direct_supply, c = X.charge, w = Math.abs(n0(b.bat_ua) / 1e6 * n0(b.bat_uv) / 1e6);
    return top_('电池', `<span class="dim">${b.percent ?? '-'}%</span>`) + doing() + grp(c?.supported ? sw('charge', '优化电池充电', !c.disabled, c.disabled ? '接通电源时充电至 100%' : c.active ? '电量保持在约 80%' : `充满后继续接通电源 ${Math.round((c.default_threshold_minutes || 960) / 60)} 小时，电量降至 80%`) : ro('优化电池充电', c ? '此设备不支持' : tried.charge < 0 ? '无法读取' : '正在载入'), d?.supported ? sw('dps', '直供电', d.enabled, '接通电源时不经电池供电，以减少电池损耗') : '') + (c?.active && !c.disabled ? btn('chargenow', '充电至 100%') : '') + note('长时间连接电源时，电量保持在约 80%，以减少电池损耗。外出前可选择“充电至 100%”。') + grp(ro(b.charger_connect ? '充电' : '放电', w.toFixed(1) + ' W'), ro('电池温度', b.temp != null ? b.temp + '°' : '-'), ro('电池电压', b.bat_uv ? (b.bat_uv / 1e6).toFixed(2) + ' V' : '-'));
  },
  auto() {
    const c = X.rec?.config, r = S.reboot_schedule || {};
    return top_('自动维护') + doing() + (c ? grp(sw('rec', '断网自动恢复', c.enabled, c.enabled ? REC[X.rec.status] || '已打开' : '已关闭'), sw('recboot', '恢复失败时重新启动', c.reboot_after_failures, '6 小时内最多一次')) : reading(tried.rec < 0 || X.rec === null ? '需更新后端版本' : '')) + note(`自动恢复${!c || c.interval_seconds === 60 ? '每分钟' : `每 ${c.interval_seconds} 秒`}检测一次，连续 ${c?.failure_threshold || 3} 次失败后重新连接卡 1。备用卡在“聚合与断线切换”中设置。`) + grp(sw('rb', '每天定时重新启动', r.enabled, r.oem_conflict ? '原厂定时重新启动已打开' : r.enabled ? `每天 ${r.time}` : '已关闭'), li('rbtime', '重新启动时间', { val: r.time || '-' }));
  },
  tune() {
    const t = X.dev?.tune; if (!t) return top_('信号优化') + (X.devOff || X.dev ? blank('radar', '需要设备版本 7.4 或更高', '安装后重新打开。') : reading());
    return top_('信号优化') + doing() + grp(ro(t.locked ? '已锁定' : '未锁定', t.locked ? '仅使用 ' + tuneName(t.locked) : '全部频段')) + (t.tried?.length ? group('上次测试结果') + grp(...t.tried.map(x => ro(tuneName(x.band) + (x.best ? '　最佳' : ''), x.ok ? `${neg(x.rsrp)} dBm · SINR ${trim0(String(x.snr))}` : '此处无服务'))) : '')
      + btn('tune', t.tried?.length ? '重新查找' : '开始查找', 'fill') + (t.locked ? btn('untune', '恢复全部频段') : '') + note('逐一测试频段并锁定最快频段，期间断网 2 至 3 分钟。锁定频段无信号时自动恢复全部频段。');
  },
  proxy() {
    const x = X.px; if (!x) return top_('代理') + (X.pxOff ? blank('globe', '设备暂不支持代理', '需要设备版本 7.1 或更高。') : reading(tried.px < 0 ? '无法读取代理状态' : ''));
    const on = x.state === 'on', run = pxRun(), cur = x.now || x.chosen, c = x.check || {};
    return top_('代理') + doing() + grp(sw('px:on', '代理', x.on, (PXST[x.state] || x.state) + (on && cur ? '，' + cur : '') + (x.subs?.length ? '' : '，暂无节点'))) + (x.error ? note('<span class="bad">' + esc(x.error) + '</span>') : '')
      + note(x.mode === 'global' ? '均使用节点，可在“分流”中关闭。' : x.rp_on ? '仅分流中指定节点的流量使用代理。' : '国内直连，其他使用代理。') + grp(sw('px:kill', '断线保护', x.kill, x.kill ? '代理中断时断网，防止明文传输' : '代理中断时直连'), li('go:pxout', '节点出站', { sub: '节点流量计入此 SIM 卡', vhtml: outHtml(x.out), ink: 1 }), li('go:split', '分流', { sub: '设置使用节点和 SIM 卡的流量' }))
      + group('节点') + (x.nodes?.length ? grp(pick('px:pick:auto', '自动选择最快节点', !x.chosen || x.chosen === '自动', '定期重新测试'), ...x.nodes.map((n, i) => pick('px:pick:' + i, n.name, x.chosen === n.name, n.ms > 0 ? n.ms + ' ms' : n.ms < 0 ? '不可用' : '未检测'))) + `<div class="pair">${btn('px:test', '测试延迟')}${btn('px:next', '更换节点')}</div>` : note(x.subs?.length ? '打开后显示全部节点。' : '请先添加订阅或节点。'))
      + group('订阅') + (x.subs?.length ? grp(...x.subs.map((b, i) => ro(b.name || b.host, b.count + ' 个节点', { sub: b.host, act: `<button class="lnk" data-a="px:rm:${i}">删除</button>` }))) : '') + btn('px:add', '添加订阅或节点链接', x.subs?.length ? '' : 'fill') + (x.subs?.length ? btn('px:update', '更新订阅') : '')
      + group('纯净度检测') + (c.at > 0 ? card(`<div class="hd"><span>可信分</span><span class="${['lv3', 'lv1', 'lv0'][c.verdict] || ''}">${c.score >= 0 ? `${c.score} 分，${c.score >= 75 ? '可信' : c.score >= 50 ? '一般' : c.score >= 25 ? '有风险' : '高危'}` : VERD[c.verdict] || '-'}</span></div>` + (c.leak ? note('<span class="bad">部分流量绕过代理，见下方 DNS 和 IPv6。</span>') : '')) + grp(...(c.items || []).filter(t => t.k !== '可信分').map(t => ro(t.k, t.v))) : '') + btn('px:check', c.at > 0 ? '重新检测' : '开始检测')
      + note('打开后所有设备均使用代理。可信分综合四个公开数据库，仅供参考。');
  },
  /* 代理节点从哪张卡连出去，它的流量就算哪张卡的 */
  pxout() {
    const x = X.px, o = x?.out; if (!o) return top_('节点出站') + (x ? blank('sim', '需要设备版本 7.22 或更高', '安装后重新打开。') : reading(tried.px < 0 ? '无法读取代理状态' : ''));
    const [a = '', b = ''] = o.via, img = c => cardImg(SIMN.indexOf(c)) || '<i class="nol"></i>';
    const usual = o.usual === 'all' ? '由多张卡分担流量' : o.usual ? '当前为' + wayText(o.usual) : '当前未连接';
    const st = c => o.up[SIMN.indexOf(c)] ? c === SIMN[0] ? '主卡' : '已连接' : c === a && o.now ? '未连接，暂' + (o.now === 'all' ? '由多张卡分担' : '用' + wayText(o.now)) : '未连接';
    return top_('节点出站') + doing() + grp(pick('pxout:', '默认', !a, usual), ...SIMN.map(c => pick('pxout:' + c, wayText(c), a === c, st(c), '', img(c))))
      + (a ? group('此卡未连接时') + grp(pick('pxalt:', '默认', !b, usual), ...SIMN.filter(c => c !== a).map(c => pick('pxalt:' + c, wayText(c), b === c, o.up[SIMN.indexOf(c)] ? c === SIMN[0] ? '主卡' : '已连接' : '未连接', '', img(c)))) : '')
      + note('代理节点经此 SIM 卡连接，流量计入该卡。') + note('境内 SIM 卡连接境外节点易被限速。使用境外 SIM 卡时，请注意漫游费用。');
  },
  egress(mac) {
    const e = egOf(mac), x = X.px, s = X.sp, c = S.clients?.list?.find(q => q.mac.toLowerCase() === mac.toLowerCase());
    if (!X.lan || X.spOff) return top_('出口') + (X.spOff ? blank('split', '需要设备版本 7.14 或更高', '安装后重新打开。') : reading(tried.px < 0 ? '无法读取' : ''));
    return top_('出口') + doing() + `<div class="who">${c ? pic(...devIcon(c), 'big') : pic('phone', '', 'big idle')}<div><b>${esc(nameOf(mac))}</b><span>${c ? bandName(c) : '离线'}</span></div></div>`
      + grp(pick('eg:def', '跟随分流', e === 'def', { kind: '当前按目的地分流', share: '多卡均衡', none: s?.proxy_on ? '未分流，跟随代理' : '未分流，与其他设备相同' }[s?.mode] || ''), pick('eg:direct', '默认', e === 'direct', '不受分流和代理控制'))
      + group('仅使用一张卡') + grp(...[0, 1, 2].map(i => pick('eg:sim:' + i, '卡 ' + (i + 1), e === 'sim:' + i, [i ? '' : '主卡', s?.cards?.[i]?.up === false ? s.strict ? '未连接，将断网' : '未连接，跟随分流' : ''].filter(Boolean).join('，') || '已连接', '', cardImg(i) || '<i class="nol"></i>')))
      + group('固定使用一个节点') + (x?.state === 'on' && x.on && x.nodes?.length ? grp(...x.nodes.map((n, i) => pick('eg:node:' + i, n.name, e === 'node' && pxPin(mac) === n.name, n.ms > 0 ? n.ms + ' ms' : n.ms < 0 ? '未检测' : '无法连接'))) : note('代理打开后可选择节点。'))
      + note(s?.strict ? '指定 SIM 卡后不经代理，仅使用 IPv4。该卡未连接时断网。' : '指定 SIM 卡后不经代理，无断线保护，仅使用 IPv4。该卡未连接时跟随分流。');
  },
  limit(mac) {
    const d = lanOf(mac), l = X.lan; if (!l) return top_('限速') + reading(tried.px < 0 ? '需要设备版本 7.2 或更高' : '');
    const t = v => v ? v + ' M' : '不限';
    return top_('限速') + doing() + group('下载') + chips('lim:d', LIMS.map(v => [v, t(v)]), d.down) + group('上传') + chips('lim:u', LIMS.map(v => [v, t(v)]), d.up) + note(l.tc === false ? '系统缺少 tc，无法限速。' : '单位 Mbps。硬件加速的流量可能不受限速控制，以测速结果为准。');
  },
  data() {
    const s = X.sts; if (!s) return top_('流量') + stWait(s);
    const a = s.all, fo = s.failover || {};
    return top_('流量') + doing() + card(cells(['今天', gb(two(a.today))], ['本月', gb(two(a.month))], ['累计', gb(two(a.total))]))
      + (s.news?.length ? card(`<div class="hd"><span class="bad">新设备已连接</span></div>${s.news.map(n => `<div class="sub">${esc(n.name || n.mac)} · ${esc(n.mac)} · ${hm(n.at)}</div>`).join('')}`) + btn('stack', '好') : '')
      + (fo.line >= 0 ? card(`<div class="hd"><span class="bad">当前使用${esc(wayText(fo.id))} 联网</span></div><div class="sub">${esc(fo.why)}，已自动切换。卡 1 恢复后切回。</div>`) : '')
      + grp(li('go:usage', '蜂窝数据用量', { ic: feat('usage'), sub: '每张卡、套餐、月报' }), li('go:strank', '流量排行', { ic: feat('rank'), sub: '设备、卡、网站和应用' }), li('go:stexp', '导出与清除', { ic: feat('export') }))
      + group('各卡用量') + grp(...s.cards.map(c => li('go:usage:' + c.id, wayText(c.id), { val: '今天 ' + gb(two(c.today)), sub: c.plan > 0 && c.forecast >= 0 ? `月底预计用量 ${gb(c.forecast)}，套餐 ${gb(c.plan)}${c.used >= c.plan ? '，已超出' : c.over ? '，将超出' : ''}` : '本月 ' + gb(two(c.month)) })))
      + note('与运营商数据略有差异。按设备和网站统计时，硬件转发的流量无法计入。');
  },
  strank() {
    const v = X.stv, top = top_('流量排行') + `<div style="margin:0 16px 10px">${seg('stk', KINDS, v.kind)}</div><div style="margin:0 16px 14px">${seg('stp', PERS, v.per)}</div>`;
    if (v.kind === 'site') {
      const x = X.stsite; if (!x) return top + stWait(x); const l = x[v.per === 'week' ? 'month' : v.per] || [];
      return top + (v.per === 'week' ? note('网站按当月统计。') : '') + (l.length ? `<div class="grp">${l.map(t => ro(t.name, gb(t.down + t.up)) + meter(t.share)).join('')}</div>` : reading(x.counting === 0 ? '无法读取连接表，无法统计网站' : '暂无数据，请稍后查看')) + note('仅统计网址和流量，不记录内容。');
    }
    const r = X.str; if (!r || r.per !== v.per) return top + stWait(r);
    if (v.kind === 'card') { const t = r.cards.reduce((n, c) => n + c.down + c.up, 0); return top + card(`<div class="hd"><span>三张卡合计</span><span>${gb(t)}</span></div>`) + `<div class="grp">${r.cards.map(c => ro(wayText(c.id), Math.round(c.share) + '%', { sub: `下行 ${gb(c.down)} · 上行 ${gb(c.up)}` }) + meter(c.share, c.id)).join('')}</div>`; }
    return top + (r.devices.length ? `<div class="grp">${r.devices.slice(0, 30).map((d, i) => li('go:stdev:' + d.mac, `${i + 1}. ${d.name || d.mac}${d.capped ? '（已限速）' : ''}`, { sub: `下行 ${gb(d.down)} · 上行 ${gb(d.up)}`, val: Math.round(d.share) + '%' }) + meter(d.share)).join('')}</div>` : reading('暂无数据，请稍后查看')) + note('硬件转发的流量无法计入，设备合计低于 SIM 卡用量。');
  },
  stdev(mac) {
    const d = X.std, c = S.clients?.list?.find(x => x.mac.toLowerCase() === mac.toLowerCase()); if (!d || d.mac !== mac.toLowerCase()) return top_('设备流量') + (d?.missing ? reading('该设备暂无数据') : stWait(d));
    const cap = d.cap || {};
    return top_('设备流量') + doing() + `<div class="who">${pic(...devIcon(c || d), 'big')}<div><b>${esc(d.name || mac)}</b><span>${d.online ? '在线' : '离线'} · ${esc(d.ip || mac)}</span></div></div>` + card(cells(['今天', gb(two(d.today))], ['本月', gb(two(d.month))], ['累计', gb(two(d.total))]))
      + group('最近 30 天') + card(bars(d.days.map(h => h[1] + h[2]), '30 天前', '今天'))
      + (d.sites_today?.length ? group('今天用量排行') + grp(...d.sites_today.slice(0, 8).map(t => ro(t.name, gb(t.down + t.up)))) : '')
      + group('用量上限') + grp(...CAPS.map(([per, b, t], i) => pick('stcap:' + i, t, (cap.per || '') === per && (!per || cap.bytes === b), i ? '达到后限速至 1 Mbps' : '不限速'))) + (cap.capped ? note('<span class="bad">已达上限，正在限速。</span>提高上限或选择“不限”后恢复。') : cap.per ? note(`${cap.per === 'day' ? '今天' : '本月'}已用 ${gb(cap.used)}。`) : '')
      + (c ? grp(li('go:device:' + c.mac, '设备详情', { sub: '出口、限速、黑名单' })) : '');
  },
  stq() {
    const q = X.stq, s = X.sts; if (!q || !s) return top_('网络质量') + stWait(q);
    return top_('网络质量') + doing()
      + q.cards.map((c, i) => { const m = s.quality[i], v = []; const bad = []; for (let k = 0; k < 48; k++) { const p = c.minutes.slice(k * 6, k * 6 + 6), r = p.filter(x => x[0] > 0), l = p.filter(x => x[1] >= 0); v.push(r.length ? r.reduce((n, x) => n + x[0], 0) / r.length : -1); bad.push(l.length > 0 && l.every(x => x[1] >= 100)); } return group(wayText(c.id)) + card(`<div class="hd"><span>${m?.minutes ? '24 小时可用率 ' + trim0(n0(m.avail).toFixed(1)) + '%' : '已关闭或未检测'}</span><span>${m?.rtt > 0 ? '平均延迟 ' + m.rtt + ' ms' : ''}</span></div>` + bars(v, '延迟 24 小时前', '当前', bad, c.id)); }).join('')
      + group('断网记录') + (q.outages.length ? grp(...q.outages.slice(0, 30).map(o => ro(`${wayText(o.id)} ${hm(o.start)}`, o.going ? '未恢复' : Math.max(1, Math.round((o.end - o.start) / 60)) + ' 分钟', { sub: o.why }))) : note('近期无断网记录。')) + note('每分钟测试各卡延迟，红色表示完全中断。');
  },
  stcells() {
    const c = X.stcl; if (!c) return top_('信号与基站记录') + stWait(c);
    const q = X.stq;
    return top_('信号与基站记录') + doing() + (q ? q.cards.map(k => { const v = k.week.map(x => x[0] ? x[0] + 140 : -1); return v.some(x => x > 0) ? group(wayText(k.id) + ' 信号 7 天') + card(bars(v, '7 天前', '当前', [], k.id)) : ''; }).join('') : '')
      + SIMN.map(id => { const l = c.cells.filter(x => x.id === id).slice(0, 10); return l.length ? group(wayText(id) + ' 已连接基站，按质量排序') + grp(...l.map(x => ro(`${x.nr ? 'n' : 'B'}${x.band} · PCI ${x.pci}${x.now ? '（当前）' : ''}`, `${neg(x.rsrp)} dBm`, { sub: `SINR ${neg(x.sinr)} · ${x.rtt >= 0 ? x.rtt + ' ms' : '未测延迟'} · ${x.minutes} 分钟${x.op && !opLogo({ operator: x.op }) ? ' · ' + oper({ operator: x.op }) : ''}`, img: opLogo({ operator: x.op }) ? opImg(opLogo({ operator: x.op }), oper({ operator: x.op })) : '', act: x.lockable && !x.now ? `<button class="lnk" data-a="stlock:${x.key}">锁定</button>` : '' }))) : ''; }).join('')
      + (c.cells.length ? note('锁定后只连接该基站，更换地点可能无信号。在“网络模式与频段 → 小区锁定”中解除。') : reading('暂无记录'));
  },
  stnbr() {
    const n = X.stn; if (!n) return top_('周边小区') + stWait(n);
    return top_('周边小区') + doing() + grp(sw('stnbr', '扫描周边小区', n.on, '持续扫描周边基站，使用后请关闭')) + (n.cells?.length ? grp(...n.cells.map(x => ro(`${{ NR: '5G', LTE: '4G' }[x.rat] || x.rat} PCI ${x.pci}`, `${x.rsrp} dBm`, { sub: `频点 ${x.arfcn}${x.band ? ' · ' + x.band : ''}${x.rsrq != null ? ' · RSRQ ' + x.rsrq : ''}` }))) : note(n.on ? '正在扫描，约 30 秒。' : '打开上方开关后开始扫描。'));
  },
  stsp() {
    const p = X.stsp; if (!p) return top_('测速记录') + stWait(p);
    const h = p.sched;
    return top_('测速记录') + doing() + grp(sw('stsched', '每天定时测速', h.on, h.on ? `每天 ${h.hour}:00 测试各张已启用的 SIM 卡，省流量模式` : '已关闭')) + (h.on ? group('测速时间') + chips('sthour', [[2, '2:00'], [3, '3:00'], [4, '4:00'], [5, '5:00'], [6, '6:00']], h.hour) : '')
      + group('测速记录') + (p.list.length ? grp(...p.list.slice(0, 40).map(x => ro(`${wayText(x.id)} ${hm(x.at)}${x.sched ? ' 定时' : ''}`, x.down + ' Mbps', { sub: `上行 ${x.up} Mbps · 延迟 ${x.ping} ms${x.used ? ' · 消耗 ' + gb(x.used) : ''}` }))) : note('暂无记录，可在“网络检测 → 测速”中测试。'));
  },
  stexp() {
    return top_('导出与清除') + doing() + group('导出表格') + grp(...EXPS.map(([k, t]) => li('stexp:' + k, t, { ic: feat('export') }))) + note('导出 CSV 表格，支持 Excel、WPS。')
      + group('清除记录') + grp(...RESETS.map(([k, t]) => li('streset:' + k, '清除' + t))) + note('清除后无法恢复。清除 SIM 卡流量时，此前累计值将写入设备记录。');
  },
  care() {
    const c = X.care; if (!c) return top_('上网时间') + careWait();
    const l = c.devices.filter(d => d.name || d.set);
    return top_('上网时间') + doing() + note('为设备设定时间安排和时间额度。到时仅断开外网，之后自动恢复。')
      + (l.length ? grp(...l.map(d => li('go:cared:' + d.mac, (d.name || d.mac) + (d.online ? '' : '（离线）'), { sub: d.off ? d.why : d.set ? (d.why || '已设规则，当前可上网') : d.used ? '今天上网 ' + dur(d.used) : '无限制', val: d.off ? '断网中' : d.set ? '已设置' : '' }))) : reading('暂无设备，请稍后查看'));
  },
  cared(mac) {
    const d = ruleOf(mac); if (!d) return top_('上网时间') + careWait();
    const w = winsOf(d), c = S.clients?.list?.find(x => x.mac.toLowerCase() === mac.toLowerCase()), q = n0(d.quota);
    return top_('上网时间') + doing() + `<div class="who">${pic(...devIcon(c || d), 'big')}<div><b>${esc(d.name || mac)}</b><span class="${d.off ? 'bad' : ''}">${d.off ? '断网中：' + esc(d.why) : esc(d.why || '可上网')}</span></div></div>`
      + card(cells(['今天上网', dur(n0(d.used))], ['每天上网时长', q ? dur(q + n0(d.bonus)) : '不限'], ['状态', d.off ? '断网中' : '可上网']))
      + w.map((x, k) => group(k ? '第二时间安排' : '时间安排') + grp(sw('cwon:' + k, x.on ? `${mm(x.from)} 至 ${mm(x.to)}${x.from > x.to ? '（次日）' : ''}` : '不断网', x.on, x.on ? daysText(x.days) : '打开后默认 22:00 至次日 7:00'), x.on ? li('cwtime:' + k, '更改时间', { val: `${mm(x.from)}–${mm(x.to)}` }) : '') + (x.on ? chips('cwday:' + k, WEEK.map((t, i) => [i, '周' + t]), -1, 'wk').replace(/data-a="cwday:(\d):(\d)" class=""/g, (m0, a, b) => `data-a="cwday:${a}:${b}" class="${x.days >> b & 1 ? 'on' : ''}"`) + `<div style="margin:0 16px 10px">${seg('cwset:' + k, [[127, '每天'], [79, '上学日前一晚'], [96, '周末']], x.days)}</div>` : '')).join('')
      + group('每天上网时长') + chips('cquota', QUOTAS, QUOTAS.some(([v]) => v === q) ? q : 'x') + (q ? note(`按有流量的分钟计时，今天剩余 ${dur(Math.max(0, q + n0(d.bonus) - n0(d.used)))}。`) : '')
      + group('临时') + (d.pause || d.pass ? btn('cpass:0', d.pause ? '取消暂停' : '取消放行，恢复规则') : '') + (!d.off ? btn('cpause:60', '暂停上网 1 小时') + btn('cpause:-1', '暂停至次日 7:00') : btn('cpass:60', '放行 1 小时', 'fill')) + (q ? btn('cbonus:30', '今天延长 30 分钟') : '')
      + note('“上学日前一晚”指周日至周四晚，断网至次日早晨。仅断开外网，无线局域网保持连接。');
  },
  block() {
    const c = X.care; if (!c) return top_('广告拦截') + careWait();
    const b = c.block, md = b.mode, seen = new Set(), rec = (b.recent || []).filter(t => !seen.has(t.name) && seen.add(t.name) && !(b.allow || []).some(n => t.name === n || t.name.endsWith('.' + n)));
    return top_('广告拦截') + doing() + grp(sw('blk:on', '拦截广告和恶意网站', b.on, '对所有设备生效'))
      + (b.on ? (b.error ? card(`<div class="hd"><span class="bad">${esc(b.error)}</span></div>`) : card(cells(['今天拦截', n0(b.today) + ' 次'], ['规则', n0(b.rules).toLocaleString() + ' 条'], ['更新', b.updated ? hm(b.updated).split(' ')[0] : '自带'])))
        + grp(sw('blk:ads', '广告与跟踪', b.ads, '应用和网页中的广告、统计跟踪'), b.ads && b.http !== undefined ? sw('blk:http', '防止 App 绕过拦截', b.http, '停用 App 内置的 DNS，减少开屏广告') : '', sw('blk:bad', '恶意软件和诈骗网站', b.bad, '公开的恶意网址和钓鱼网址名单'), sw('blk:auto', '每周自动更新规则', b.auto, b.updating ? '正在下载…' : b.message || ''))
        + btn('blkup', b.updating ? '正在更新…' : '立即更新规则')
        + (rec.length ? group('最近拦截') + grp(...rec.slice(0, 10).map(t => li('blklet:' + t.name, t.name, { sub: hm(t.t).split(' ').pop() + (t.dev || t.ip ? '，' + (t.dev || t.ip) : ''), val: '放行' }))) + note('App 无法正常使用时，可在此放行。') : '')
        + (b.allow?.length ? group('已放行') + grp(...b.allow.map(n => li('blkunlet:' + n, n, { val: '移除' }))) : '')
        + (b.top?.length ? group('今天拦截最多') + grp(...b.top.slice(0, 8).map(t => ro(t.name, t.n + ' 次'))) : '')
        + (b.devices?.length ? group('今天各设备拦截次数') + grp(...b.devices.sort((x, y) => y.n - x.n).slice(0, 8).map(t => ro(t.name || t.ip, t.n + ' 次'))) : '')
        + group('适用设备') + `<div style="margin:0 16px 10px">${seg('blkmode', [[0, '全部，排除已关闭的设备'], [1, '仅已打开的设备']], md)}</div>`
        + grp(...c.devices.filter(d => d.name).slice(0, 30).map(d => sw('blkdev:' + d.mac, d.name, md ? d.noblock : !d.noblock, d.online ? '在线' : '离线')))
        + note('部分开屏广告与 App 内容使用同一网址，或已存入手机，无法拦截。浏览器的“安全 DNS”会绕过拦截。') : note('按名单拦截广告和恶意网站，关闭后恢复。'));
  },
  split() {
    const s = X.sp; if (!s || X.spOff) return top_('分流') + (X.spOff ? blank('split', '需要设备版本 7.14 或更高', '安装后重新打开。') : reading(tried.sp < 0 ? '无法读取' : ''));
    const main = s.kinds.filter(k => k.main), own = s.kinds.filter(k => !k.main && k.to).length, b = s.share || {}, q = X.stw?.quality || [];
    return top_('分流') + doing() + `<div style="margin:0 16px 14px">${seg('spmode', SPM, s.mode)}</div>` + spCut(s) + spErr(s) + (s.can_all && s.mode !== 'share' ? grp(sw('spall', '临时全部使用节点', s.all, s.all ? s.mode === 'kind' ? '已打开，以下设置暂停生效' : '已打开，国内网站也使用节点' : '国内和国外均使用节点')) : '')
      + (s.mode === 'none' ? note(s.all ? '当前均使用节点。' : s.proxy_on ? '跟随代理：国内直连，国外使用节点。' : '均使用主卡，或聚合后的多张卡。') + note('按目的地：国外、AI、国内分别指定出口。<br>多卡均衡：多张卡同时使用，速度快的卡分配更多流量。')
        : s.mode === 'kind' ? (s.over && s.can_all === undefined ? card(`<div class="hd"><span class="warn">${s.over === 'global' ? '当前全部使用代理节点' : '当前全部直连'}</span></div><div class="sub">以下设置暂停生效。</div>`) + btn('spover', '恢复按目的地分流', 'fill') : '')
          + grp(...main.map(kindRow), li('go:splitk', '按应用分流', { sub: '网银、游戏、视频单独指定出口', val: own ? own + ' 类' : '' })) + strictRows(s)
        : `<div style="margin:0 16px 12px">${seg('spby', [[1, '按连接'], [2, '按设备']], b.mode)}</div>`
          + (b.on ? `<div class="grp">${SIMN.map((id, i) => `<div class="li">${cardImg(i) || '<i class="nol"></i>'}<span class="tx"><span>卡 ${i + 1}</span><span class="sub">${q[i]?.now_rtt > 0 ? `延迟 ${q[i].now_rtt} ms，丢包 ${n0(q[i].now_loss)}%` : '未使用'}</span></span><span class="val">${b.weights[i]}%</span></div>` + meter(b.weights[i])).join('')}</div>` + (b.mode === 2 && b.devices?.length ? group('每台设备使用的 SIM 卡') + grp(...b.devices.map(d => { const c = S.clients?.list?.find(x => x.ip === d.ip); return `<div class="li"><span class="tx"><span>${esc(c?.name || d.ip)}</span></span><span class="val">${wayHtml(SIMN[d.line])}</span></div>`; })) : '')
            : card(`<div class="hd"><span>当前未分流</span></div><div class="sub">${esc(b.why || '正在检测各卡质量')}</div>`))
          + (b.fell ? note('系统不支持按连接分流，当前按设备分流。') : '') + note((b.mode === 2 ? '每台设备固定使用一张卡，稳定性最佳。' : '优先使用速度快、稳定的卡。如网银、游戏频繁要求重新登录，请改为按设备。') + '需先关闭聚合。'))
      + group('单独设置的设备') + grp(...s.devices.map(d => li(d.rule != null ? 'go:rpr:' + d.rule : 'go:egress:' + d.mac, nameOf(d.mac), { sub: devOff(d) || (d.rule != null ? '已在规则中设置' : ''), vhtml: wayHtml(d.to), ink: 1 })), li('go:splitdev', s.devices.length ? '选择其他设备' : '选择设备', { sub: '为设备指定 SIM 卡，或排除分流' })) + (s.mode === 'kind' ? '' : strictRows(s))
      + (s.made ? group('高级') + grp(li('go:rp', '规则与策略组', { val: s.rules + ' 条' }), s.mode === 'kind' ? li('go:rpconns', '连接记录', { val: '今天 ' + s.hits + ' 次' }) : '', s.mode === 'kind' ? li('go:rptest', '网址测试', { sub: '输入网址，查询其出口' }) : '') : '')
      + (s.mode === 'kind' ? note('按网址和 IP 识别，无法识别 App。分流时仅使用 IPv4，最高网速可能降低。') : '');
  },
  splitk() {
    const s = X.sp; if (!s) return top_('按应用分流') + reading(tried.sp < 0 ? '无法读取' : '');
    return top_('按应用分流') + doing() + note('未设置的应用跟随国内和国外。') + spErr(s) + grp(...s.kinds.filter(k => !k.main).map(kindRow));
  },
  splitto(id) {
    const s = X.sp, k = s?.kinds.find(k => k.id === id); if (!k) return top_('出口') + reading(tried.sp < 0 ? '无法读取' : '');
    const ai = id === 'ai', whole = k.main && !ai, sub = kindSub(k), now = k.now ? '当前出口 ' + wayHtml(k.now) : '';
    const what = t => { const i = SIMN.indexOf(t); return i >= 0 ? [i ? '' : '主卡', s.cards[i]?.up ? '' : '当前未连接'].filter(Boolean).join('，') || '已连接' : { '': whole ? '不单独分流，使用默认出口' : '不单独分流', proxy: s.proxy_on ? nodeCard(s.node_card) : '代理未打开', block: '无法打开' }[t]; };
    return top_(k.name) + doing() + spErr(s) + (now || sub ? card(`<div class="hd"><span>${now || esc(sub)}</span></div>${now && sub ? `<div class="sub">${esc(sub)}</div>` : ''}`) : '')
      + grp(...['', ...SIMN, ...(s.nodes ? ['proxy'] : []), ...(whole ? [] : ['block'])].map(t => pick('spto:' + id + ':' + t, t ? wayText(t) : ai ? '跟随国外' : whole ? '默认' : '跟随国内和国外', k.to === t, what(t), '', SIMN.includes(t) ? cardImg(SIMN.indexOf(t)) || '<i class="nol"></i>' : '')))
      + (k.to === 'own' ? note(`当前使用自定义设置“${esc(k.text)}”，选择上方选项将替换。`) : '')
      + note({ cn: '国内：中国的网址和 IP，DNS 经同一出口查询。', intl: '国外：国内以外的全部流量，DNS 经同一出口查询。' + (s.strict ? '' : '指定 SIM 卡时，断线后先切换至国内出口，再切换至默认出口。'), ai: 'AI：ChatGPT、Claude、Gemini 等。指定 SIM 卡或节点后，断线时停用，不切换出口，地址保持不变。' }[id] || (s.strict ? '此卡未连接时停用。' : '此卡未连接时，跟随国内和国外。'));
  },
  splitdev() {
    const s = X.sp, on = S.clients?.list || [], off = (X.care?.devices || []).filter(d => !d.online && !on.some(c => c.mac.toLowerCase() === d.mac.toLowerCase()) && d.name);
    if (!s) return top_('选择设备') + reading(tried.sp < 0 ? '无法读取' : '');
    const val = mac => { const d = s.devices.find(d => d.mac.toLowerCase() === mac.toLowerCase()); return d ? { vhtml: wayHtml(d.to), ink: 1 } : { val: '跟随分流' }; };
    return top_('选择设备') + note('单独设置的设备不经分流，始终使用指定出口。') + (on.length ? grp(...on.map(c => li('go:egress:' + c.mac, c.name || c.mac, { ic: pic(...devIcon(c)), ...val(c.mac) }))) : note('暂无已连接设备。'))
      + (off.length ? group('离线') + grp(...off.slice(0, 30).map(d => li('go:egress:' + d.mac, d.name, val(d.mac)))) : '');
  },
  rp() {
    const r = X.rp; if (!r) return top_('规则与策略组') + (X.rpOff ? blank('globe', '需要设备版本 7.14 或更高', '') : reading(tried.rp < 0 ? '无法读取' : ''));
    const err = r.job?.error || (r.on ? r.error : ''), hits = r.rules.reduce((a, x) => a + n0(x.hits), 0);
    return top_('规则与策略组') + doing() + (r.on ? '' : note('当前未按目的地分流，规则不生效。'))
      + (err ? card(`<div class="hd"><span class="bad">操作失败</span></div><div class="sub">${esc(err)}</div>`) : '')
      + (r.made ? group('策略组') + grp(...r.groups.map(g => li('go:rpg:' + g.name, g.name, { sub: GTN[g.type] + '，' + gMembers(g), val: r.on ? viaText(g.now_text) : '' })), li('rpgnew', '新建策略组'))
        + group('规则和规则集') + grp(li('go:rules', '规则', { val: r.rules.length + ' 条', sub: r.on ? '今天命中 ' + hits + ' 次' : '自上而下匹配，首条命中的规则生效' }), li('go:rpsets', '规则集', { val: (r.sets.length + r.builtin.length) + ' 个', sub: '每天自动更新' }))
        + group('状态') + grp(li('go:rpconns', '连接记录', { sub: '每条连接的出口和命中规则' }), li('go:rptest', '网址测试', { sub: '输入网址，查询其出口' }))
        + group('配置') + grp(li('go:rpio', '导入与导出', { sub: 'Shadowrocket .conf、Clash 配置' }), X.sp?.old ? li('rpold', '恢复历史规则', { sub: '与当前规则互换' }) : '', li('rpreset', '恢复默认规则', { sub: '清除自定义规则，国外、AI、国内设置不变' })) : note('在“分流”中选择“按目的地”后，自动生成规则。'))
      + note('SIM 卡未连接时，跳过对应规则。单独设置的设备不适用此处规则。');
  },
  rules() {
    const r = X.rp; if (!r) return top_('规则') + reading('');
    return top_('规则') + doing() + note('自上而下匹配，首条命中的规则生效。轻点规则可更改、停用、移动。')
      + grp(...r.rules.map((x, i) => li('go:rpr:' + i, (i + 1) + '. ' + ruleTitle(x), { sub: '→ ' + TOT(x.to) + (x.off ? ' · 已停用' : ''), val: r.on && !x.off ? n0(x.hits) + ' 次' : '' })))
      + btn('rpradd', '添加规则', 'fill');
  },
  rpr(a) {
    const r = X.rp; if (!r) return top_('规则') + reading('');
    if (!X.rpd || X.rpd._for !== a) { const x = r.rules[+a]; if (!x) return top_('规则') + reading(''); X.rpd = { ...x, _for: a }; }
    const d = X.rpd, isNew = a === 'new', fin = d.type === 'FINAL', nr = /^(IP-CIDR6?|GEOIP|RULE-SET)$/.test(d.type);
    return top_(isNew ? '添加规则' : fin ? '其余流量' : '第 ' + (+a + 1) + ' 条') + doing()
      + grp(fin ? ro('条件', '未命中以上规则的流量') : li('go:rppick:type', '条件', { val: TYPEN[d.type] || d.type }), fin ? '' : li('rpval', '内容', { val: valText(d) || '未填写', sub: HINT[d.type] || '' }), li('go:rppick:to', '出口', { val: d.to ? TOT(d.to) : '未选择' }))
      + (nr && !fin ? grp(sw('rpnr', '不解析 IP', d.opt === 'no-resolve', '仅匹配 IP 直连的连接，速度更快')) : '')
      + btn('rpsave', '保存', 'fill')
      + (!isNew && !fin ? btn('rpoff', d.off ? '启用此规则' : '停用此规则') + btn('rpmv:-1', '上移') + btn('rpmv:1', '下移') + btn('rpdel', '删除此规则', 'danger') : '')
      + note(fin ? '“其余流量”仅可更改出口。' : TNOTE[d.type] || '');
  },
  rppick(w) {
    const r = X.rp, d = X.rpd; if (!r || !d) return top_('选择') + reading('');
    if (w === 'type') return top_('条件') + grp(...(r.types || []).filter(t => t !== 'FINAL').map(t => pick('rpset:type:' + t, TYPEN[t] || t, d.type === t, HINT[t] || '')));
    if (w === 'to') return top_('出口') + grp(...r.policies.map(p => pick('rpset:to:' + p, TOT(p), d.to === p, polSub(p))));
    if (w === 'set') return top_('规则集') + group('内置') + grp(...r.builtin.map(b => pick('rpset:value:' + b.name, b.name, d.value === b.name, ''))) + (r.sets.length ? group('自定义') + grp(...r.sets.map(s => pick('rpset:value:' + s.name, s.name, d.value === s.name, s.url))) : '');
    if (w === 'dev') return top_('设备') + grp(...(S.clients?.list || []).map(c => pick('rpset:value:' + c.mac.toLowerCase(), c.name || c.mac, d.value === c.mac.toLowerCase(), c.mac)));
    if (w === 'net') return top_('协议') + grp(...['TCP', 'UDP'].map(t => pick('rpset:value:' + t, t, d.value === t, t === 'UDP' ? '游戏、视频通话、QUIC 多使用 UDP' : '')));
    return top_('选择');
  },
  rpg(a) {
    const r = X.rp; if (!r) return top_('策略组') + reading('');
    const g = r.groups.find(x => x.name === a);
    if (!X.rpgd || X.rpgd._for !== a) { if (!g && a !== 'new') return top_('策略组') + reading(''); X.rpgd = g ? { name: g.name, type: g.type, use: [...g.use], nodes: g.nodes, stop: g.stop, _for: a } : { name: '', type: 'select', use: [], nodes: '', stop: false, _for: a }; }
    const d = X.rpgd, isNew = a === 'new', cand = [...SIMN, 'DIRECT', 'REJECT', ...(r.nodes ? ['节点'] : []), ...r.groups.map(x => x.name).filter(n => n !== a)];
    return top_(isNew ? '新建策略组' : a) + doing()
      + (g && g.type === 'select' && r.on && g.options?.length ? group('当前使用') + grp(...g.options.map(o => pick('rpnow:' + a + ':' + o, wayName(o), g.now === o, ''))) : '')
      + grp(li('rpgname', '名称', { val: d.name || '未填写' }))
      + group('选择方式') + grp(...GTYPES.map(([t, n, s]) => pick('rpgt:' + t, n, d.type === t, s)))
      + group('成员（按选择顺序）') + grp(...cand.map(m => pick('rpgm:' + m, TOT(m), d.use.includes(m), d.use.includes(m) ? '第 ' + (d.use.indexOf(m) + 1) + ' 个' + (polSub(m) ? ' · ' + polSub(m) : '') : polSub(m))))
      + (r.nodes ? grp(li('rpgnodes', '代理节点', { val: d.nodes ? d.nodes === '*' ? '全部' : '筛选：' + d.nodes : '不使用', sub: '按名称筛选节点，例如 日本|JP' })) : '')
      + grp(sw('rpgstop', '均无法连接时停用', d.stop, '不切换出口，适用于对 IP 变化敏感的 AI 服务'))
      + btn('rpgsave', '保存', 'fill') + (!isNew ? btn('rpgdel', '删除此策略组', 'danger') : '')
      + note('未连接的 SIM 卡自动移出策略组。全部未连接时使用默认出口；打开“停用”或严格模式后则无法上网。');
  },
  rpsets() {
    const r = X.rp; if (!r) return top_('规则集') + reading('');
    return top_('规则集') + doing() + group('内置（社区维护，每天自动更新）') + grp(...r.builtin.map(b => ro(b.name, b.at ? hm(b.at) : '未下载')))
      + group('自定义') + (r.sets.length ? grp(...r.sets.map(s => li('rpsetedit:' + s.name, s.name, { sub: s.url, val: s.at ? hm(s.at) : '未下载' }))) : note('暂无规则集。支持 Shadowrocket、Clash、mihomo 的规则集网址。'))
      + btn('rpsetadd', '添加规则集', 'fill') + (r.on ? btn('rpup', '全部更新') : '');
  },
  rpconns() {
    const c = X.rpc; if (!c) return top_('连接记录') + reading(tried.rpc < 0 ? '无法读取' : '');
    if (!c.on) return top_('连接记录') + blank('split', '当前未按目的地分流', '在“分流”中选择“按目的地”后，显示每条连接的出口。');
    return top_('连接记录') + note(`当前 ${c.active} 条连接。轻点连接可添加规则。`)
      + (c.conns.length ? grp(...c.conns.slice(0, 100).map((x, i) => li('rpfrom:' + i, hostOf(x.dst), { sub: `${connDev(x)} · ${x.rule}${x.ok ? '' : ' · 未连接'}`, val: viaText(x.via) }))) : blank('globe', '暂无连接', ''));
  },
  rptest() {
    const t = X.rp?.test;
    return top_('网址测试') + doing() + btn('rptest', '测试网址', 'fill')
      + (t?.at ? card(`<div class="hd"><span>${esc(t.url)}</span></div><div class="sub">命中：${esc(t.rule || '-')}<br>出口：${esc(viaText(t.via) || '-')}${t.error ? '<br>连接：' + esc(t.error) : ''}</div>`) : '')
      + note('访问一次该网址并显示命中的规则。不含按设备设置的规则。');
  },
  rpio() {
    return top_('导入与导出') + doing() + grp(li('rpimp:url', '从网址导入', { sub: 'Shadowrocket 或 Clash 配置的网址' }), li('rpimp:text', '粘贴配置导入', { sub: '完整的 .conf 或 YAML' }), li('rpexp', '导出', { sub: 'Shadowrocket 格式，可重新导入' }))
      + note('将替换当前的规则、策略组和规则集。导入前可预览，确认后生效。按 App 名称、网页内容匹配的规则将跳过。');
  },
  backup() {
    const c = X.care, p = X.bk || [];
    return top_('备份与恢复') + doing() + note('包含 TopFlow 全部设置，不含流量记录和原厂无线局域网设置。')
      + btn('bksave', '备份到手机', 'fill') + (p.length ? group('手机中的备份') + grp(...p.map((x, i) => ro(x.when, x.files + ' 个文件', { act: `<button class="lnk" data-a="bkload:${i}">恢复</button><button class="lnk" data-a="bkshare:${i}">导出</button><button class="lnk" data-a="bkdel:${i}">删除</button>` }))) : '')
      + group('设备备份') + btn('snap', '在设备上备份') + (!c ? careWait() : c.backups?.length ? grp(...c.backups.map(x => ro(hm(x.at), x.auto ? '自动' : '手动', { act: `<button class="lnk" data-a="snapload:${x.name}">恢复</button><button class="lnk" data-a="snapdel:${x.name}">删除</button>` }))) : note('暂无备份。每周自动备份，最多保留 6 份。'))
      + note('恢复后服务重新启动，约 30 秒生效。更换设备或重刷前，请先备份到手机并导出。');
  },
  remote() {
    const r = X.remote; if (!r) return top_('远程访问') + (X.rmOff ? blank('link', '需要设备版本 7.15 或更高', '安装后重新打开。') : reading(tried.remote < 0 ? '无法读取远程访问设置' : ''));
    const a = r.alert, soon = r.expires && r.expires - Date.now() / 1000 < 14 * 86400, d = t => { const x = new Date(t * 1000); return `${x.getFullYear()} 年 ${x.getMonth() + 1} 月 ${x.getDate()} 日`; };
    return top_('远程访问') + doing() + grp(sw('rmsw', '允许远程访问', r.on, away() ? '当前为远程连接' : r.on ? { login: '等待登录 Tailscale', on: '已连接', starting: '正在连接', approve: '等待在 Tailscale 网站批准', down: r.why || '未连接' }[r.state] || '' : '通过 Tailscale 加密通道'), ...(r.on && r.state === 'on' ? [ro('远程访问地址', r.ip, { sub: '已自动保存，无需填写' }), ro('账号', r.user || '-'), ...(r.expires ? [ro('需重新登录', d(r.expires), { sub: soon ? '即将到期，可在 Tailscale 网站设为永不过期' : '可在 Tailscale 网站设为永不过期' })] : [])] : []))
      + (r.on && r.state === 'login' ? RMURL.test(r.url) ? btn('rmgo', '登录 Tailscale', 'fill') + note('在浏览器中登录手机 Tailscale 所用的账号，添加 topflow，然后返回此处。') : note('正在获取登录网址，请稍候。') : '')
      + (r.on && r.state === 'on' ? btn('rmout', '退出 Tailscale 账号') : '')
      + note('手机安装 Tailscale 并登录同一账号，外出时打开即可。手机仅支持同时运行一个 VPN，请先关闭其他代理 App。')
      + group('新短信') + grp(sw('almsw', '新短信推送提醒', a.on, a.on ? (a.kind === 'ntfy' ? '通过 ntfy 推送' : '通过 Bark 推送') + '，仅注明 SIM 卡' : '仅注明 SIM 卡，不含内容和号码'), ...(a.to ? [li('almto', '推送地址', { val: a.kind === 'ntfy' ? 'ntfy' : 'Bark' }), li('almtest', '发送测试消息')] : []))
      + (a.error ? note(esc(a.error) + '。') : '') + note('提醒经由 Bark（iPhone）或 ntfy（安卓）服务器，对方仅可见“卡 2 有新短信”。');
  },
  /* 设置：全部功能的总目录，上面可以搜索 */
  more() {
    const q = (X.q || '').trim(), hit = q ? finds(q) : null;
    return top_('设置', '', 1) + `<label class="find">${ic('search')}<input id="q" type="search" placeholder="搜索" aria-label="搜索设置" autocomplete="off" autocapitalize="off" enterkeyhint="search"></label>`
      + (hit ? hit.length ? grp(...hit.map(([a, t, i, up]) => li(a, t, { ic: feat(i), sub: up }))) : blank('search', '无结果', '请尝试其他关键词。')
        : MENU.map(([t, l]) => group(t) + grp(...l.map(([p, n, i, , v]) => li(doOf(p), n, { ic: feat(i), val: v?.() || '' })))).join('') + grp(li('logout', '退出登录', { ic: feat('logout') })) + note('屏幕亮度、熄屏和锁屏密码请在设备上设置。'));
  },
  look() { return top_('外观') + card(`<div class="hd" style="margin-bottom:12px"><span>颜色</span></div><div class="sws">${THEMES.map((t, i) => `<button data-a="theme:${i}" class="${me.theme === i ? 'on' : ''}"><i style="background:${t.page}"><u style="background:${t.acc}"></u><u style="background:${t.card2}"></u></i>${t.name}</button>`).join('')}</div><div class="hd" style="margin:16px 0 12px"><span>风格</span><span>${me.look === 'flat' ? '经典' : 'iOS 27 玻璃效果'}</span></div>${seg('look', [['glass', '玻璃'], ['flat', '经典']], me.look === 'flat' ? 'flat' : 'glass')}`) + note('仅更改此 App。设备屏幕的外观请在设备上设置。'); },
  about() { const y = S.system || {}, d = S.device || {}, t = n0(y.uptime); return top_('关于本机') + grp(ro('型号名称', d.market_name || d.model_name || '-'), ro('软件版本', y.sw_version || '-'), ro('TopFlow 版本', X.devv || '-', devOld() ? { sub: '可更新至 ' + BUILT_FOR } : {}), ro('后端版本', S.datad?.version || '-'), ro('已运行', `${Math.floor(t / 86400)} 天 ${Math.floor(t / 3600) % 24} 小时`), ro('处理器', `${y.cpu_usage ?? '-'}%，${y.cpu_temp ?? '-'}°`), ro('内存', `已用 ${y.mem_used_pct ?? '-'}%`), ro('地址', away() ? me.far : me.ip, away() ? { sub: '正在远程连接' } : {}), ro('IMEI', X.imei ? y.imei : '••••••••', { act: `<button class="lnk" data-a="x:imei">${X.imei ? '隐藏' : '显示'}</button>` })) + (X.dev?.fota ? grp(sw('fota', '阻止系统更新', X.dev.fota.block, X.dev.fota.installing ? '正在安装系统更新，请勿断电' : !X.dev.fota.block ? '系统更新可能移除 TopFlow' : X.dev.fota.ok ? 'TopFlow 更新不受影响' : '部分未生效，稍后自动重试')) : '') + grp(ro('App 版本', X.ver || '-', appOld() ? { sub: '可更新至 ' + X.appv } : {})) + note((devOld() ? `此 App 的部分功能需要设备版本 ${BUILT_FOR}。更新方式：在浏览器打开网页后台，前往“通用”>“软件更新”。` : appOld() ? '安装新版 App 后可使用全部功能。' : '') + '自制 App，非中兴官方软件。仅连接此设备，不连接其他服务器。'); },
};
const TABS = [['home', '首页', 'speed'], ['net', '蜂窝网络', 'bars'], ['wifi', '无线局域网', 'wifi'], ['sms', '信息', 'mail'], ['more', '设置', 'sliders']];
const RPST = { off: '已关闭', starting: '正在启动', on: '运行中', down: '已中断，正在重新启动' };
const GTN = { select: '手动选择', 'url-test': '自动选择最快', fallback: '故障切换', 'load-balance': '负载均衡' };
const GTYPES = [['select', '手动选择', '使用手动选定的成员'], ['fallback', '故障切换', '按顺序使用首个可用成员'], ['url-test', '自动选择最快', '定时测试延迟，使用最快成员'], ['load-balance', '负载均衡', '将连接分配到多个成员']];
const TYPEN = { DOMAIN: '网址（完整）', 'DOMAIN-SUFFIX': '网址后缀', 'DOMAIN-KEYWORD': '网址关键词', 'DOMAIN-WILDCARD': '网址通配', 'DOMAIN-REGEX': '网址正则', GEOSITE: '网站分类', 'IP-CIDR': 'IP 段', 'IP-CIDR6': 'IPv6 段', GEOIP: 'IP 所在国家', 'SRC-IP-CIDR': '来源 IP 段', DEVICE: '局域网设备', 'DST-PORT': '目标端口', 'SRC-PORT': '来源端口', NETWORK: 'TCP 或 UDP', 'RULE-SET': '规则集', AND: '同时满足（AND）', OR: '满足一个（OR）', NOT: '不满足（NOT）', FINAL: '其余流量' };
const TSHORT = { DOMAIN: '网址', 'DOMAIN-SUFFIX': '后缀', 'DOMAIN-KEYWORD': '关键词', 'DOMAIN-WILDCARD': '通配', 'DOMAIN-REGEX': '正则', GEOSITE: '分类', 'IP-CIDR': 'IP', 'IP-CIDR6': 'IPv6', GEOIP: '国家', 'SRC-IP-CIDR': '来源', 'DST-PORT': '端口', 'SRC-PORT': '来源端口', NETWORK: '协议', AND: 'AND', OR: 'OR', NOT: 'NOT' };
const HINT = { DOMAIN: '例如 www.google.com', 'DOMAIN-SUFFIX': '例如 google.com，包含所有子域名', 'DOMAIN-KEYWORD': '例如 google', 'DOMAIN-WILDCARD': '例如 *.google.*', 'DOMAIN-REGEX': '例如 ^.+\\.google\\.com$', GEOSITE: '例如 netflix、openai、cn', 'IP-CIDR': '例如 8.8.8.0/24', 'IP-CIDR6': '例如 2001:db8::/32', GEOIP: '国家代码，例如 CN、US、JP', 'SRC-IP-CIDR': '例如 192.168.0.100/32', DEVICE: '选择已连接的设备', 'DST-PORT': '例如 443、3478-3481、80/443', 'SRC-PORT': '例如 5000', NETWORK: '选择 TCP 或 UDP', 'RULE-SET': '选择规则集', AND: '例如 ((DOMAIN-SUFFIX,qq.com),(NETWORK,UDP))', OR: '例如 ((DOMAIN,a.com),(DOMAIN,b.com))', NOT: '例如 ((GEOIP,CN))' };
const TNOTE = { GEOSITE: '社区维护的网站分类（MetaCubeX 规则库），每天更新。', GEOIP: '按 IP 所在国家匹配，建议置于网址规则之后。', DEVICE: '该设备的全部连接均使用此规则。', 'RULE-SET': '将一组条件作为一条规则使用。', 'DST-PORT': '游戏和语音通常使用固定端口。' };
const TOT = p => ({ DIRECT: '默认', REJECT: '拒绝', '5G': '卡 1', '4G1': '卡 2', '4G2': '卡 3', '节点': '代理节点' }[p] || p || '');
const wayName = o => TOT(o.startsWith('走') ? o.slice(1) : o);
const polSub = p => { const c = X.rp?.cards?.find(x => x.id === p); return c ? c.up ? '' : '当前未连接' : p === '节点' ? X.rp?.proxy_on ? '' : '代理关闭时跳过' : p === 'DIRECT' ? '使用默认出口' : p === 'REJECT' ? '拒绝连接' : X.rp?.groups?.some(g => g.name === p) ? '策略组' : ''; };
const gMembers = g => [...g.use.map(TOT), ...(g.nodes ? [g.nodes === '*' ? '全部节点' : '节点：' + g.nodes] : [])].join('、') + (g.stop ? ' · 中断时停用' : '');
const devOf = mac => S.clients?.list?.find(c => c.mac.toLowerCase() === String(mac).toLowerCase());
const valText = d => d.type === 'DEVICE' ? devOf(d.value)?.name || d.value : d.value;
const ruleTitle = x => x.type === 'FINAL' ? '其余流量' : x.type === 'RULE-SET' ? '规则集：' + x.value : x.type === 'DEVICE' ? '设备：' + valText(x) : (TSHORT[x.type] || x.type) + '：' + x.value;
const hostOf = d => String(d || '').replace(/:\d+$/, '');
const connDev = x => x.device || devOf(x.mac)?.name || x.ip;
const siteOf = h => { if (/^[\d.]+$/.test(h) || h.includes(':')) return h; const p = h.split('.'); return p.length > 2 && /^(com|net|org|gov|edu|co|ac)$/.test(p[p.length - 2]) && p[p.length - 1].length === 2 ? p.slice(-3).join('.') : p.slice(-2).join('.'); };
async function rpDo(path, body) {
  const r = await ask(9470, 'POST', '/proxy/rp/' + path, body || {}, { timeout: 45000 });
  if (r.status !== 200) throw new Fail(r.j?.error || '操作失败，请重试');
  X.rp = r.j; return r.j;
}
const rpJob = (what, path, body, ok) => job(what, async () => {
  await rpDo(path, body); const end = Date.now() + 120000;
  while (X.rp?.job?.kind) { busy = X.rp.job.step || what; paint(); await wait(T.poll / 2); if (Date.now() > end) throw new Fail('设备仍在处理，请稍后查看'); await load.rp().catch(e => { if (e.kind === 'login') throw e; }); }
  if (X.rp?.job?.error) { const e = X.rp.job.error; px('dismiss').catch(() => { }); throw new Fail(e); }
}, ok);
const RMURL = /^https:\/\/login\.tailscale\.com\/a\/[0-9A-Za-z]+$/;
const rmDo = async (p, b) => { const r = await ask(9470, 'POST', '/remote/' + p, b || {}, { timeout: 30000 }); if (r.status !== 200) throw new Fail(r.j?.error || '操作失败，请重试'); X.remote = r.j; };
const NEED = { home: ['dev', 'px', 'ver'], about: ['ver', 'dev'], remote: ['remote'], rp: ['rp', 'sp'], rules: ['rp'], rpr: ['rp'], rppick: ['rp'], rpg: ['rp'], rpsets: ['rp'], rpconns: ['rpc'], rptest: ['rp'], rpio: ['rp'], split: ['sp', 'care', 'lan'], splitk: ['sp'], splitto: ['sp'], splitdev: ['sp', 'care'], tune: ['dev'], mode: ['dev'], proxy: ['px', 'dev'], pxout: ['px'], egress: ['px', 'sp', 'care'], limit: ['px'], device: ['px'], devices: ['px'], net: ['dev', 'st'], mobile: ['dev'], multi: ['st'], check: ['st'], speed: ['dev'], nets: ['dev'], sms: ['sms', 'dev'], sms1: ['sms'], query: ['sms'], usage: ['dev', 'uc'], plan: ['dev'], sim: ['dev', 'sim', 'esim'], esim1: ['esim'], esnote: ['esim'], esmsg: ['esim'], wifi: ['wifi'], guest: ['wifi'], radio: ['radio'], apn: ['apn'], nat: ['nat'], power: ['charge'], auto: ['rec'], data: ['st'], strank: ['strank'], stdev: ['stdev'], stq: ['stq'], stcells: ['stcells', 'stq'], stnbr: ['stnbr'], stsp: ['stsp'], care: ['care'], cared: ['care'], block: ['care'], backup: ['care', 'bk'], more: ['care', 'sp', 'px', 'remote'] };
const EVERY = { home: 20000, remote: 4000, rp: 6000, rules: 8000, rpg: 8000, rpsets: 15000, rpconns: 3000, split: 6000, splitk: 8000, splitto: 8000, splitdev: 15000, egress: 8000, proxy: 6000, pxout: 6000, device: 10000, net: 10000, mobile: 10000, multi: 15000, check: 15000, sms: 6000, sms1: 10000, sim: 8000, esim1: 8000, esnote: 5000, esmsg: 8000, wifi: 12000, guest: 12000, auto: 10000, data: 15000, strank: 15000, usage: 15000, stdev: 15000, stq: 15000, stcells: 30000, stnbr: 5000, stsp: 20000, care: 20000, cared: 10000, block: 15000 };

/* ------------------------------------------------------------ 导航和重画 */
let stack = [], tab = 'home', lastHtml = '', held = false, dirty = false, scrolls = [];
const cur = () => stack[stack.length - 1] || ['home', ''];
function open(p, arg = '') {
  const root = TABS.some(t => t[0] === p); if (cur()[0] === p && cur()[1] === arg && stack.length) return;
  scrolls[stack.length - 1] = view.scrollTop;
  if (root) { X.q = ''; tab = p; stack = [[p, '']]; } else stack.push([p, arg]);
  shownPage(0);
}
function back() { if (stack.length < 2) return; stack.pop(); shownPage(scrolls[stack.length - 1] || 0); }
function shownPage(y) {
  const [p] = cur(); X.pickb = null; X.reveal = X.eid = X.imei = false; lastHtml = ''; if (p === 'find') X.find = [];
  paint(); view.scrollTop = y; view.classList.remove('in'); void view.offsetWidth; view.classList.add('in');
  const m = p === 'sms1' && S && msg(cur()[1]); if (m?.unread) (m.c ? smsDo('read', { card: m.card, ids: [m.id] }) : control('sms.mark_read', { ids: m.id + ';' })).catch(() => { }).then(paint);
  if (p === 'more' && $('#q')) $('#q').value = X.q || '';
  (NEED[p] || []).forEach(need); at = Date.now(); host('awake', { on: p === 'find' || esRun() });
}
function patch(a, b) {                                      /* 只改变了的地方，开关的动画和滚动位置都留着 */
  const A = [...a.childNodes], B = [...b.childNodes];
  B.forEach((y, i) => {
    const x = A[i];
    if (!x) a.append(y); else if (x.nodeType !== y.nodeType || x.nodeName !== y.nodeName) x.replaceWith(y);
    else if (x.nodeType === 3) { if (x.data !== y.data) x.data = y.data; }
    else { for (const t of [...x.attributes]) if (!y.hasAttribute(t.name)) x.removeAttribute(t.name); for (const t of y.attributes) if (x.getAttribute(t.name) !== t.value) x.setAttribute(t.name, t.value); patch(x, y); }
  });
  A.slice(B.length).forEach(x => x.remove());
}
function paint() {
  if (held) { dirty = true; return; }
  dress();
  document.body.classList.toggle('out', !me.token);
  if (!me.token) { if (lastHtml !== 'login') { lastHtml = 'login'; view.innerHTML = loginPage(); bindLogin(); } return; }
  const [p, arg] = cur(), html = !S ? (fails > 1 ? `<div style="height:8vh"></div>${blank('noseek', stranger ? '非已登录的 TopFlow' : '无法连接设备', stranger ? `此无线局域网下的 ${esc(me.ip)} 不是已登录的设备，未发送登录信息。${me.far ? '打开 Tailscale 后可远程连接。' : ''}如 TopFlow 曾恢复旧版本或清除设置，请重新登录。` : (me.far ? '外出时请先打开 Tailscale，在家请连接 TopFlow 的无线局域网。' : '请检查手机是否已连接 TopFlow 的无线局域网。') + (X.ios ? '并在系统“设置 → 隐私与安全性 → 本地网络”中允许 TopFlow。' : ''))}${btn('retry', '重试', 'fill')}${btn('logout', '更换地址或重新登录')}` : reading('正在连接 ' + esc(me.ip))) : PAGES[p](arg);
  if (html !== lastHtml) { lastHtml = html; const t = document.createElement('template'); t.innerHTML = html; patch(view, t.content); }
  const u = unread(), tb = TABS.map(([k, t, i]) => `<button data-a="tab:${k}" class="${k === tab ? 'on' : ''}"${k === tab ? ' aria-current="page"' : ''}>${ic(i)}${t}${k === 'sms' && u ? `<em>${u > 99 ? 99 : u}</em>` : ''}</button>`).join('');
  if ($('#tabs').dataset.h !== tb) { $('#tabs').innerHTML = tb; $('#tabs').dataset.h = tb; }
}
let at = 0, polling = false, seenJob = -1;
async function tick(now) {
  if (!me.token || !shown || polling) return; polling = true;
  try {
    const r = await ask(9461, 'GET', '/state', undefined, { timeout: 6000 }); if (r.status !== 200 || !r.j?.net) throw new Fail('', 'off');
    const own = X.noNets > Date.now() ? null : await ask(9470, 'GET', '/dev/nets', undefined, { timeout: 4000 }).catch(() => null); if (own?.status === 404) X.noNets = Date.now() + 600000;       /* 旧版设备没有 */
    S = tidy(r.j, own?.status === 200 ? own.j?.cards : null); fails = 0; X.rx.push(n0(S.traffic?.rx_speed)); X.tx.push(n0(S.traffic?.tx_speed)); while (X.rx.length > 60) { X.rx.shift(); X.tx.shift(); }
    if (cur()[0] === 'find' && mainV() < 0) { X.find.push(mainV()); if (X.find.length > 60) X.find.shift(); }
    if (!busy && Date.now() - n0(X.smsAt) > 30000 && !['sms', 'sms1'].includes(cur()[0])) {       /* 有没有新短信：只问条数，有变化才读内容 */
      X.smsAt = Date.now(); const c = await ask(9470, 'GET', '/sms/state?modules=1', undefined, { timeout: 6000 }).catch(() => null);
      if (c?.status === 200 && JSON.stringify(c.j.cards) !== JSON.stringify(X.smsc)) await load.sms().catch(() => { });
    }
    const [p] = cur(); if (esRun()) await load.esim(); else if (!busy && (now === true || (EVERY[p] && Date.now() - at > EVERY[p]))) { at = Date.now(); for (const k of NEED[p] || []) await load[k]().catch(() => { }); }
    jobEnd();
  } catch (e) { if (e.kind !== 'login') fails++; } finally { polling = false; paint(); }
}
function jobEnd() {                                         /* 看着它做的 eSIM 操作，做完说一声 */
  const j = X.esim?.job; if (!j) return; if (esRun()) { seenJob = j.id; return; } if (j.id !== seenJob) return; seenJob = -1;
  const p = esMine() && X.esim.profiles?.find(x => x.iccid === j.iccid), nm = p ? esName(p) : j.name; host('awake', { on: false });
  if (j.state === 'done') { if (j.kind === 'download' && p) sure('安装完成 ' + nm, `立即切换？卡 ${esjl() + 1} 将断开约 30 秒。`, '立即切换').then(r => r && esDo('enable', { iccid: p.iccid })); else toast({ enable: `${j.line ? `卡 ${esjl() + 1} ` : ''}已切换到 ${nm}`, download: `已安装 ${nm}，尚未启用`, delete: '已删除 ' + nm, rename: '名称已保存', notify: '通知已发送', forget: '通知已移除' }[j.kind]); }
  else if (j.state === 'failed') { const p = ['notify', 'forget'].includes(j.kind) ? 'esnote' : 'sim'; if (cur()[0] !== p) open(p); }
}
(function loop() { setTimeout(async () => { await tick(); loop(); }, esRun() ? T.poll / 2 : T.poll); })();

/* ------------------------------------------------------------ 登录 */
const loginPage = () => `<div class="hello">${feat('wifi')}<h1>连接 TopFlow</h1><p>请先将手机连接设备的无线局域网，再使用网页后台的密码登录。</p></div><form id="login"><label class="field"><span>设备地址</span><input name="ip" inputmode="decimal" autocomplete="off" value="${esc(me.ip)}"></label><label class="field"><span>网页后台密码</span><input name="pw" type="password" autocomplete="off"></label><button type="button" class="check" role="switch" aria-checked="true" id="keep"><span class="sw on"></span>记住密码</button><div class="sheet" style="all:unset"><div class="err" style="margin:0 22px 14px;color:var(--bad);font-weight:700;font-size:14px;line-height:22px" hidden></div></div><button class="btn fill" type="submit">登录</button></form><div class="note" style="margin-top:6px">密码加密保存在手机中，仅发送至此设备。设备仅支持未加密的 HTTP，请勿在公共无线局域网下登录。</div>`;
function bindLogin() {
  const f = $('#login'), k = $('#keep'), e = f.querySelector('.err'); k.onclick = () => { const on = k.getAttribute('aria-checked') !== 'true'; k.setAttribute('aria-checked', on); k.firstChild.classList.toggle('on', on); };
  f.onsubmit = async ev => {
    ev.preventDefault(); const ip = f.ip.value.trim(), pw = f.pw.value, b = f.querySelector('[type=submit]'); let bad = '';
    if (!/^(10|172|192|169|100)(\.\d{1,3}){3}$/.test(ip)) bad = '地址无效，通常为 192.168.0.1'; else if (!pw) bad = '请输入密码'; e.hidden = !bad; e.textContent = bad; if (bad) return;
    b.disabled = true; b.textContent = '正在登录'; document.activeElement?.blur();
    try { await login(ip, pw); await host('save', { k: 'password', v: k.getAttribute('aria-checked') === 'true' ? pw : '', secret: true }); begin(); } catch (x) { e.textContent = x.message; e.hidden = false; b.disabled = false; b.textContent = '登录'; }
  };
}
function out(why) { me.token = ''; S = null; fails = 0; X.esim = X.dev = null; X.looked = 0; X.esl = 0; stack = []; host('save', { k: 'token', v: '', secret: true }); if (sheetClose) sheetClose(null); paint(); toast(why); }
function begin() { lastHtml = ''; stack = []; open('home'); tick(true); load.esim().catch(() => { }); load.dev().catch(() => { }); learn().catch(() => { }); host('net').then(r => X.myip = r.ip); if (pending) { const t = pending; pending = ''; got(t); } }

/* ------------------------------------------------------------ 装 eSIM */
/* 从二维码、链接或一段文字里找出激活码 */
function lpaOf(text) {
  let t = String(text || '').trim(); try { if (/%[0-9a-f]{2}/i.test(t)) t = decodeURIComponent(t); } catch (e) { /* 照原样 */ }
  const m = t.match(/LPA:\s?(1\$[A-Za-z0-9.:-]+\$?[^\s"'<>&，。；]*)/i) || t.match(/^(1\$[A-Za-z0-9.-]+\.[A-Za-z0-9.-]+\$[^\s"'<>&]*)$/);
  return m ? 'LPA:' + m[1] : '';
}
let pending = '';
async function got(text, from) {
  const code = lpaOf(text);
  if (!text) { if (from) toast({ album: '图片中未识别到二维码', camera: '' }[from]); return; }
  if (!code) { toast('非 eSIM 二维码'); return; }
  if (!me.token) { pending = text; toast('请先登录，再继续安装此 eSIM'); return; }
  const here = cur()[0] === 'sim'; if (!X.esim) await load.esim();
  if (!here && X.esim?.lines && !esRun()) { const r = await sheet({ title: '安装 eSIM', text: '所选的卡须为支持 eSIM 的实体卡。', fields: [{ k: 'l', label: '安装到', value: X.esl || 0, opts: [[0, '卡 1'], [1, '卡 2'], [2, '卡 3']] }], yes: '继续' }); if (!r) return; esLine(+r.l); }
  open('sim'); install(code);
}
function esLine(i) { if (i === (X.esl || 0)) return; X.esl = i; X.esim = null; X.esimOff = 0; }
async function install(code) {
  const part = code.split('$'), o = { code };
  if (!X.esim || X.esim.card !== 'euicc') { await load.esim(); if (X.esim && X.esim.card !== 'euicc' && !esRun()) { await esDo('scan'); for (let i = 0; i < 60 && esRun(); i++) await wait(700); } if (X.esim?.card !== 'euicc') { toast(X.esim ? esn() + ' 卡槽内没有支持 eSIM 的 SIM 卡' : '设备暂不支持 eSIM 功能'); return; } }
  if (part[4] === '1') { const r = await sheet({ title: '需要确认码', text: '由运营商提供。', fields: [{ k: 'c', label: '确认码', max: 40 }], yes: '继续', check: v => v.c ? '' : '请填写确认码' }); if (!r) return; o.confirm = r.c; }
  await esDo('download', o); view.scrollTo({ top: 1e5 }); const g = [...document.querySelectorAll('.group')].pop(); g?.scrollIntoView();
}
async function esDo(path, body) { try { await esim(path, body); host('awake', { on: esRun() }); if (esRun()) seenJob = X.esim.job.id; } catch (e) { if (e.kind !== 'login') toast(e.message); } paint(); }

/* ------------------------------------------------------------ 点了什么 */
const WIFI = '正在保存，无线局域网将短暂断开';
async function wifiSave(guest, key) {
  const a = X.ap[apShown(guest)], field = key ? 'key' : 'ssid', t = (guest ? '访客网络' : '无线局域网') + (key ? '密码' : '名称');
  const r = await sheet({ title: t, text: '保存后无线局域网重新启动，所有设备需重新连接' + (key ? '密码' : '名称') + '重新连。', fields: [{ k: 'v', label: t, value: key ? a.key : a.ssid, max: key ? 63 : 32 }], yes: '保存', check: v => key && bytes(v.v) < 8 ? '密码至少 8 位' : !v.v ? '名称不能为空' : '' });
  if (!r) return; if (r.v === a[key ? 'key' : 'ssid']) { toast('未作更改'); return; }
  const [l, h] = ends(guest); let to = same(X.ap[l], X.ap[h]) ? [l, h].filter(s => X.ap[s]) : [apShown(guest)];
  const mine = S.clients?.list?.find(c => c.ip === X.myip)?.band; if (mine) to.sort((x, y) => x.endsWith(mine) - y.endsWith(mine));   /* 手机自己连着的频段放最后 */
  await job(WIFI, async () => {
    for (let i = 0; i < to.length; i++) {
      if (i) { if (!await settle()) throw new Fail(`仅更改了 ${i} 个频段，重新连接后再次更改`); }
      busy = to.length > 1 ? `正在保存 ${i + 1}/${to.length}，手机将短暂断开，请勿离开此页` : WIFI; paint();
      const p = { section: to[i], [field]: r.v }; if (key && (!X.ap[to[i]].enc || X.ap[to[i]].enc === 'none')) p.encryption = 'psk2+ccmp';
      await cut(() => control('wifi.configure', p, { timeout: 40000 }));
    }
  }, `${t}已保存，请重新连接无线局域网`);
  need('wifi');
}
const gibField = (title, text, value) => sheet({ title, text, fields: [{ k: 'v', label: '流量（GB）', value, mode: 'decimal' }], yes: '保存', check: v => !(parseFloat(v.v) >= 0) || parseFloat(v.v) > 99999 ? '请填写数字' : '' });
function sendSms(num, text, c = 0) {
  if (c) return job('正在发送', () => smsDo('send', { card: SIMN[c], to: num, text }), '已发送，回复见“信息”');
  const d = new Date(), p = v => String(v).padStart(2, '0'); let hex = ''; for (let i = 0; i < text.length; i++) hex += text.charCodeAt(i).toString(16).toUpperCase().padStart(4, '0');
  return job('正在发送', () => control('sms.send_raw', { sender: 'host', number: num, message_hex: hex, sms_time: [p(d.getFullYear() % 100), p(d.getMonth() + 1), p(d.getDate()), p(d.getHours()), p(d.getMinutes()), '00', '+', '0'].join(';') }, { timeout: 60000 }), '已发送，回复见“信息”');
}
async function compose(num = '', c = 0) {
  const r = await sheet({ title: num ? '回复' : '新信息', text: '按资费计费。', fields: [...(X.smsc ? [{ k: 'c', label: '发送使用的 SIM 卡', value: c, opts: [[0, '卡 1'], [1, '卡 2'], [2, '卡 3']] }] : []), { k: 'n', label: '号码', value: num, mode: 'tel' }, { k: 't', label: '内容', rows: 4 }], yes: '发送', check: v => !/^\+?\d{3,20}$/.test(v.n.trim()) ? '号码无效' : !v.t ? '内容不能为空' : v.t.length > 280 ? '内容过长' : '' });
  if (r) sendSms(r.n.trim(), r.t, +(r.c || 0));
}
document.addEventListener('input', e => { if (e.target.id === 'q') { X.q = e.target.value; paint(); view.scrollTop = 0; } });
const recSave = (o, ok) => job('正在保存', async () => { const c = X.rec.config, r = await ask(9461, 'POST', '/network/recovery', { enabled: c.enabled, interval_seconds: c.interval_seconds, failure_threshold: c.failure_threshold, cooldown_seconds: c.cooldown_seconds, max_redials: c.max_redials, reboot_after_failures: c.reboot_after_failures, probe_urls: c.probe_urls, ...o }); if (r.status !== 200) throw new Fail('保存失败，请重试'); X.rec = r.j; }, ok);
const radio = (act_, key, v, ok) => job(WIFI, async () => { await cut(() => control(act_, { band: X.band, [key]: v }, { timeout: 40000 })); await settle(90000); await load.radio(); }, ok);
const apnSave = (action, p, ok) => job('正在保存', async () => { await control(action, { slot_id: X.aslot, ...p }); await load.apn(); }, ok);

const DO = {
  back, tab: k => { if (k === tab && stack.length > 1) { stack = [[k, '']]; shownPage(0); } else if (k === tab) view.scrollTo({ top: 0, behavior: 'smooth' }); else open(k); }, go: (p, ...a) => open(p, a.join(':')), retry: () => tick(true),
  x(k, v) { if (k === 'find') X.find = []; if (k === 'reveal') X.reveal = !X.reveal; if (k === 'imei') X.imei = !X.imei; if (k === 'wb') X.band = v; if (k === 'spl') X.spl = v; if (k === 'nsim') X.nsim = +v; if (k === 'splite') X.splite = !X.splite; if (k === 'spsrv') X.spsrv = +v; if (k === 'b') { const s = X.pickb.on, b = +v; s.has(b) ? s.delete(b) : s.add(b); } if (k === 'ball') X.pickb.on = new Set(bandAll(X.pickb.k)); paint(); },
  eid() { X.eid = !X.eid; paint(); },
  theme(i) { me.theme = +i; host('save', { k: 'theme', v: String(i) }); paint(); },
  look(v) { me.look = v === 'flat' ? 'flat' : ''; host('save', { k: 'look', v: me.look }); paint(); },
  async logout() { if (S && !await sure('退出登录', '手机中保存的密码将删除。', '退出')) return; await host('save', { k: 'password', v: '', secret: true }); out(); },
  web: () => away() ? toast('原厂后台仅可在局域网内打开') : host('web', { url: `http://${me.ip}/` }),
  async reboot() { if (await sure('重新启动设备', `${S.clients?.list?.length || 0} 台设备将断网，约 2 分钟后恢复。`, '重新启动')) job('正在重新启动', () => cut(() => control('device.reboot')), '设备正在重新启动'); },
  async poweroff() { if (await sure('关机', '关机后仅可通过电源键开机。', '关机', true)) job('正在关机', () => cut(() => control('device.poweroff')), '设备正在关机'); },
  /* 网络 */
  async data() {                                             /* 开着的卡一起管：5G 关着时就是两张 4G 卡 */
    const on = dataOn(), d = X.dev?.lines, five = !d || use(d[0]); if (on && !await sure('关闭蜂窝数据', '所有设备将断网。' + (d ? '已启用的 SIM 卡（' + dataCards() + '）均停用流量。' : ''), '关闭')) return;
    job('正在切换', async () => { if (d) await dev('data', { on: !on }).catch(e => { if (e.kind === 'login' || five === false) throw e; }); if (five) await control(on ? 'cellular.disconnect' : 'cellular.connect'); }, on ? '蜂窝数据已关闭' : '正在连接网络');
  },
  async roam() { const on = S.net.roaming_allowed === 1; if (!on && !await sure('打开数据漫游', '漫游可能会产生额外费用，请先咨询运营商。', '打开')) return; job('正在保存', () => control('cellular.set', { roaming: on ? 0 : 1 }), on ? '数据漫游已关闭' : '数据漫游已打开'); },
  async agg() { const on = !!aggOn(); if (noDev() || (on && !await sure('关闭链路聚合', '将短暂断网，之后每个连接仅使用一张卡。', '关闭'))) return; devJob(on ? '正在关闭聚合' : '正在打开聚合', 'agg', { on: !on }, on ? '聚合已关闭' : '聚合已打开'); },
  async line(i) { const l = line(+i); if (!l || (l.on && !await sure('关闭' + wayText(l.id) + ' 蜂窝数据', '停用该卡流量，短信正常接收。仅剩一张卡时聚合同时关闭。重新启动后保持。', '关闭'))) return; devJob((l.on ? '正在关闭' : '正在打开') + wayText(l.id) + ' 蜂窝数据', 'line', { id: l.id, on: !l.on }, wayText(l.id) + (l.on ? ' 蜂窝数据已关闭' : ' 蜂窝数据已打开')); },
  async card(i) { const l = line(+i); if (!l) return; const on = l.card !== false; if (on && !await sure('关闭' + wayText(l.id), '断网，且无法接收短信' + (+i ? '' : '，不显示信号，无法搜索网络') + '。重新启动后保持。', '关闭')) return; devJob((on ? '正在关闭' : '正在打开') + wayText(l.id), 'card', { id: l.id, on: !on }, wayText(l.id) + (on ? ' 已关闭' : ' 已打开')); },
  async fota() { const f = X.dev.fota; if (f.installing) return toast('正在安装系统更新，请勿断电'); if (f.block && !await sure('允许系统更新', '中兴可能自动更新系统，更新后 TopFlow 可能被移除。', '允许', true)) return; job('正在保存', () => dev('fota', { on: !f.block }), f.block ? '已允许系统更新' : '已阻止系统更新'); },
  guard: () => job('正在保存', () => dev('guard', { on: !X.dev.sms.guard }), X.dev.sms.guard ? '已关闭' : '已打开，漫游时停用 SA'),
  smsnow: () => devJob('正在切换', 'sms', { on: !(X.dev.sms.left > 0) }, X.dev.sms.left > 0 ? '已恢复原网络' : '可接收短信，5 分钟后自动恢复'),
  async netscan() { const all = !!X.dev.selects, i = all ? X.nsim : 0; if (await sure('搜索网络', `卡 ${i + 1} 将断开 1 至 ${i ? 3 : 2} 分钟。`, '搜索')) devJob(`正在搜索，约 1 至 ${i ? 3 : 2} 分钟`, 'scan', all ? { id: SIMN[i] } : {}, '搜索完成', 420000); },
  async net(i) { const s = netSel(), n = s.list[i], id = X.dev.selects ? { id: SIMN[X.nsim] } : {}; if (i === 'auto') { if (s.manual === 1) devJob('正在恢复自动选网', 'pick', id, '已恢复自动选网'); return; } if (n.state === 3 || (s.manual === 1 && n.state === 2) || !await sure('切换到 ' + (oper({ operator: n.name }, n.plmn) || n.plmn), '将短暂断网。注册失败时自动恢复。', '切换')) return; devJob('正在注册到此网络', 'pick', { ...id, plmn: n.plmn, rat: n.rat }, '已注册到所选网络', 420000); },
  openapp: a => host('openapp', { app: a }),
  async tune() { if (noDev() || !await sure('信号优化', '逐一测试频段，期间断网 2 至 3 分钟，无线局域网连接不受影响。', '开始')) return; devJob('正在查找最佳频段', 'tune', {}, () => X.dev?.tune?.locked ? '已锁定 ' + tuneName(X.dev.tune.locked) : '查找完成', 480000); },
  untune: () => job('正在恢复', () => dev('untune'), '已恢复全部频段'),
  /* 代理 */
  async px(k, v) {
    const x = X.px; if (!x) return;
    if (k === 'on') { if (!x.on && !x.subs?.length) { toast('请先添加订阅链接或节点链接'); return; } if (x.on && !await sure('关闭代理', '所有设备改为直连。', '关闭')) return; return pxJob(x.on ? '正在关闭代理' : '正在打开代理', 'on', { on: !x.on }, x.on ? '代理已关闭' : '代理已打开'); }
    if (k === 'kill') { if (x.kill && !await sure('关闭断线保护', '代理中断后设备将直连，流量明文传输。', '关闭')) return; return pxJob('正在保存', 'kill', { on: !x.kill }, x.kill ? '断线保护已关闭' : '断线保护已打开'); }
    if (k === 'pick') { const n = v === 'auto' ? '自动' : x.nodes[+v]?.name; if (n) pxJob('正在切换节点', 'pick', { name: n }, '已切换'); return; }
    if (k === 'test' || k === 'update' || k === 'check' || k === 'next') return pxJob({ test: '正在测试延迟', update: '正在更新订阅', check: '正在检测，最长 30 秒', next: '正在切换节点' }[k], k, {}, { test: '测速完成', update: '订阅已更新', check: '检测完成', next: '已切换到其他节点' }[k]);
    if (k === 'rm') { const b = x.subs[+v]; if (b && await sure('删除订阅', `${b.name || b.host} 的 ${b.count} 个节点将全部删除。`, '删除', true)) pxJob('正在删除', 'remove', { index: +v }, '已删除'); return; }
    if (k === 'add') { const r = await sheet({ title: '添加订阅', text: '粘贴订阅链接，或 ss://、vmess://、trojan:// 等节点链接，每行一个。', fields: [{ k: 't', label: '链接', rows: 4 }], yes: '保存', check: v => /^\s*(https?|ss|ssr|vmess|vless|trojan|hysteria2?|hy2|tuic|anytls):\/\//im.test(v.t) ? '' : '未识别到链接' }); if (r) pxJob('正在保存', 'add', { text: r.t.trim() }, '已保存'); }
  },
  pxout(c) { if (c !== (X.px?.out?.via[0] || '')) pxJob('正在保存', 'out', { via: c ? [c, ...X.px.out.via.slice(1).filter(x => x !== c)] : [] }, c ? '节点出站已改为' + wayText(c) : '节点出站已恢复默认'); },
  pxalt(c) { const a = X.px?.out?.via[0]; if (a) pxJob('正在保存', 'out', { via: c ? [a, c] : [a] }, '已保存'); },
  async rpreset() { if (await sure('恢复默认规则', '将清除自定义规则与策略组。国外、AI、国内设置不变。', '恢复', true)) rpJob('正在恢复', 'reset', {}, '已恢复默认规则'); },
  async rpold() { if (await sure('恢复历史规则', '与当前规则互换，之后可再次换回。', '互换')) rpJob('正在切换', 'old', {}, '已恢复历史规则'); },
  spmode(v) { if (v !== X.sp?.mode) spJob(v === 'none' ? '正在关闭分流' : '正在打开分流', 'mode', { mode: v }, { none: '分流已关闭', kind: '当前按目的地分流', share: '多卡均衡' }[v]); },
  spstrict() { const on = !X.sp.strict; spJob('正在应用设置', 'strict', { on }, on ? '严格模式已打开' : '严格模式已关闭'); },
  spall() { const on = !X.sp.all; spJob('正在应用设置', 'all', { on }, on ? '当前全部使用节点' : '已恢复原分流方式'); },
  spover() { spJob('正在应用设置', 'mode', { mode: 'kind' }, '当前按目的地分流'); },
  spby(v) { if (+v !== X.sp?.share?.mode) spJob('正在保存', 'mode', { mode: 'share', by: +v }, +v === 2 ? '按设备分' : '按连接分'); },
  async spto(id, to = '') {
    const k = X.sp?.kinds.find(k => k.id === id); if (!k) return; if (k.to === to) return back();
    if (await spJob('正在应用设置', 'to', { id, to }, '已保存') && cur()[0] === 'splitto') back();
  },
  rpradd() { X.rpd = { type: 'DOMAIN-SUFFIX', value: '', to: '', opt: '', off: false, _for: 'new' }; open('rpr', 'new'); },
  async rpval() {
    const d = X.rpd; if (!d) return;
    const w = { 'RULE-SET': 'set', DEVICE: 'dev', NETWORK: 'net' }[d.type]; if (w) return open('rppick', w);
    const v = await sheet({ title: TYPEN[d.type] || '内容', fields: [{ k: 'v', label: '内容', value: d.value, hint: HINT[d.type] || '' }], yes: '确定', check: v => v.v.trim() ? v.v.includes(',') && !/^(AND|OR|NOT)$/.test(d.type) ? '不能包含逗号' : '' : '未填写' });
    if (v) { d.value = v.v.trim(); paint(); }
  },
  rpset(k, ...v) { const d = X.rpd; if (!d) return; const val = v.join(':'); if (k === 'type' && d.type !== val) { d.value = val === 'NETWORK' ? 'UDP' : ''; d.opt = ''; } d[k] = val; back(); },
  rpnr() { const d = X.rpd; if (d) { d.opt = d.opt ? '' : 'no-resolve'; paint(); } },
  async rpsave() {
    const d = X.rpd, a = cur()[1]; if (!d) return;
    if (!d.to) return toast('请选择出口'); if (d.type !== 'FINAL' && !d.value) return toast('请填写内容');
    if (await rpJob('正在保存', 'rule', { index: a === 'new' ? -1 : +a, rule: { type: d.type, value: d.value, to: d.to, opt: d.opt, off: d.off } }, '已保存')) { X.rpd = null; back(); }
  },
  async rpoff() { const d = X.rpd, a = +cur()[1]; if (d && await rpJob('正在保存', 'rule', { index: a, off: !d.off }, d.off ? '已启用' : '已停用')) d.off = !d.off; },
  async rpmv(v) { const a = +cur()[1]; if (await rpJob('正在移动', 'rule', { index: a, move: +v }, '已移动')) { X.rpd = null; back(); } },
  async rpdel() { const a = +cur()[1]; if (await sure('删除此规则', ruleTitle(X.rpd), '删除', true) && await rpJob('正在删除', 'rule', { index: a, del: true }, '已删除')) { X.rpd = null; back(); } },
  rpgnew() { X.rpgd = null; open('rpg', 'new'); },
  async rpgname() { const d = X.rpgd; const v = d && await sheet({ title: '策略组名称', fields: [{ k: 'n', label: '名称', value: d.name, hint: '例如 AI、国外、游戏' }], yes: '确定', check: v => !v.n.trim() ? '未填写' : /[,#"\\=[\]{}:]/.test(v.n) ? '不能包含逗号、冒号等符号' : '' }); if (v) { d.name = v.n.trim(); paint(); } },
  rpgt(t) { if (X.rpgd) { X.rpgd.type = t; paint(); } },
  rpgm(...m) { const d = X.rpgd, n = m.join(':'); if (!d) return; d.use = d.use.includes(n) ? d.use.filter(x => x !== n) : [...d.use, n]; paint(); },
  async rpgnodes() { const d = X.rpgd; const v = d && await sheet({ title: '代理节点', text: '* 表示全部节点；按名称筛选时用 | 分隔，例如 日本|JP；留空则不使用节点。', fields: [{ k: 'n', label: '筛选', value: d.nodes, hint: '日本|JP' }], yes: '确定' }); if (v) { d.nodes = v.n.trim(); paint(); } },
  rpgstop() { if (X.rpgd) { X.rpgd.stop = !X.rpgd.stop; paint(); } },
  async rpgsave() {
    const d = X.rpgd, a = cur()[1]; if (!d) return; if (!d.name) return toast('请填写名称'); if (!d.use.length && !d.nodes) return toast('至少选择一个成员');
    if (await rpJob('正在保存', 'group', { name: a === 'new' ? '' : a, group: { name: d.name, type: d.type, use: d.use, nodes: d.nodes, stop: d.stop } }, '已保存')) { X.rpgd = null; back(); }
  },
  async rpgdel() { const a = cur()[1]; if (await sure('删除策略组', a, '删除', true) && await rpJob('正在删除', 'group', { name: a, del: true }, '已删除')) { X.rpgd = null; back(); } },
  rpnow(g, ...o) { job('正在切换', () => rpDo('pick', { group: g, name: o.join(':') }), '已切换'); },
  async rpsetadd() { const v = await sheet({ title: '添加规则集', text: '支持 Shadowrocket .list、Clash .yaml/.txt、mihomo .mrs。', fields: [{ k: 'n', label: '名称', hint: '例如 我的名单' }, { k: 'u', label: '网址', hint: 'https://…' }], yes: '添加', check: v => !v.n.trim() ? '请填写名称' : !/^https?:\/\//.test(v.u.trim()) ? '网址须以 http:// 或 https:// 开头' : '' }); if (v) rpJob('正在添加', 'set', { name: '', set: { name: v.n.trim(), url: v.u.trim() } }, '已添加'); },
  async rpsetedit(...n) {
    const name = n.join(':'), s = X.rp?.sets?.find(x => x.name === name); if (!s) return;
    const v = await sheet({ title: name, text: '清除网址即可删除。', fields: [{ k: 'n', label: '名称', value: s.name }, { k: 'u', label: '网址', value: s.url }], yes: '保存', check: v => !v.n.trim() ? '请填写名称' : v.u.trim() && !/^https?:\/\//.test(v.u.trim()) ? '网址须以 http:// 或 https:// 开头' : '' });
    if (!v) return; if (!v.u.trim()) { if (await sure('删除规则集', name, '删除', true)) rpJob('正在删除', 'set', { name, del: true }, '已删除'); return; }
    rpJob('正在保存', 'set', { name, set: { name: v.n.trim(), url: v.u.trim(), every: s.every } }, '已保存');
  },
  rpup() { rpJob('正在更新规则集', 'update', {}, '规则集更新完成'); },
  rpfrom(i) { const x = X.rpc?.conns?.[+i]; if (!x) return; const h = hostOf(x.dst), ip = /^[\d.]+$/.test(h); X.rpd = { type: ip ? 'IP-CIDR' : 'DOMAIN-SUFFIX', value: ip ? h + '/32' : siteOf(h), to: '', opt: '', off: false, _for: 'new' }; open('rpr', 'new'); },
  async rptest() { const v = await sheet({ title: '网址测试', fields: [{ k: 'u', label: '网址', value: X.rp?.test?.url?.replace(/:443$/, '') || '', hint: '例如 chatgpt.com' }], yes: '测试', check: v => v.u.trim() ? '' : '未填写' }); if (v) rpJob('正在测试', 'test', { url: v.u.trim() }, () => X.rp?.test?.via ? '走 ' + viaText(X.rp.test.via) : '测速完成'); },
  async rpimp(kind) {
    const v = await sheet(kind === 'url' ? { title: '从网址导入', fields: [{ k: 'u', label: '网址', hint: 'https://…/xxx.conf' }], yes: '预览', check: v => /^https?:\/\//.test(v.u.trim()) ? '' : '网址须以 http:// 或 https:// 开头' } : { title: '粘贴配置', fields: [{ k: 't', label: '配置', rows: 8, hint: '[Rule]\nDOMAIN-SUFFIX,google.com,PROXY\n…' }], yes: '预览', check: v => v.t.trim() ? '' : '请先粘贴内容' });
    if (!v) return; const body = v.u ? { url: v.u.trim() } : { text: v.t };
    let p = null; if (!await job('正在载入', async () => { p = (await rpDo('import', body)).preview; }, '解析完成') || !p) return;
    const sk = (p.skipped || []).slice(0, 6).map(s => `“${s.line.slice(0, 30)}”${s.why}`).join('；');
    if (await sure('导入预览', `${p.rules} 条规则、${p.groups} 个策略组、${p.sets} 个规则集，其余流量出口： ${TOT(p.final)}。` + (p.skipped_n ? ` 已跳过 ${p.skipped_n} 行：${sk}。` : '') + ' 当前规则将被替换。', '导入'))
      rpJob('正在导入', 'import', { ...body, apply: true }, '已导入');
  },
  async rpexp() { const r = await ask(9470, 'GET', '/proxy/rp/export', undefined, { timeout: 9000 }); if (r.status !== 200) return toast('无法读取'); host('share', { name: 'topflow-rules.conf', text: r.j.text }); },
  eg(k, v) {
    const mac = cur()[1], to = { def: '', direct: 'direct', sim: SIMN[+v], node: 'node:' + X.px?.nodes?.[+v]?.name }[k]; if ((egWay(mac) === 'def' ? '' : egWay(mac)) === to) return;
    job('正在保存', async () => { await spDo('device', { mac, to }); await load.px(); }, { def: '该设备跟随分流', direct: '该设备使用默认出口', sim: '该设备仅使用卡 ' + (+v + 1), node: '已固定使用该节点' }[k]);
  },
  lim(k, v) { const mac = cur()[1], l = lanOf(mac), d = k === 'd' ? +v : l.down || 0, u = k === 'u' ? +v : l.up || 0; job('正在保存', () => px('lan/limit', { mac, down: d, up: u }), d || u ? '限速已设置' : '已取消限速'); },
  async speed() {
    const on = () => X.dev?.job.kind === 'speed' && X.dev.job.state === 'running'; if (on()) { dev('stop').catch(() => { }); return; }
    X.sperr = ''; try { await dev('speed', { ...(X.spl ? { id: X.spl } : {}), on: !!X.splite, server: X.spsrv ? 'taier' : 'cloudflare' }); } catch (e) { if (e.kind !== 'login') toast(e.message); return; }
    host('awake', { on: true }); paint(); while (on()) { await wait(T.poll / 5); await dev().catch(() => { }); paint(); }
    host('awake', { on: false }); if (X.dev?.job.state === 'failed') { X.sperr = X.dev.job.error; dev('dismiss').catch(() => { }); } paint();
  },
  async mode(v) { const m = MODES.find(x => x[0] === v); if (S.net.net_select === v || !await sure('切换为' + m[1], m[2] + '。切换时短暂断网。', '切换')) return; job('正在切换', () => control('network.set_mode', { mode: v }), '已切换为' + m[1]); },
  async band(k) { const on = [...X.pickb.on].sort((a, b) => a - b); if (!on.length) { toast('至少选择一个频段'); return; } if (!await sure(`仅使用这 ${on.length} 个频段`, '选中频段无信号时将断网。', '保存')) return; if (await job('正在保存', () => control(BANDS[k][3], { bands: on.join(',') }), '频段已保存')) back(); },
  async resetband() { if (await sure('恢复自动选频', '三组频段均恢复为不限，同时解除小区锁定。', '恢复')) job('正在恢复', () => ubus('zte_nwinfo_api', 'nwinfo_reset_band_cell_setting'), '已恢复自动选频'); },
  async locknr() { const n = S.net; if (await sure('锁定 5G 小区', '更换地点后可能无网络。', '锁定')) job('正在锁定', () => control('cell.lock_nr', { pci: String(n.nr_pci), arfcn: String(n.nr_channel), band: n.nr_band.slice(1) }), '已锁定 5G 小区'); },
  async locklte() { const n = S.net; if (await sure('锁定 4G 小区', '更换地点后可能无网络。', '锁定')) job('正在锁定', () => control('cell.lock_lte', { pci: String(n.lte_pci), earfcn: String(n.lte_channel) }), '已锁定 4G 小区'); },
  unlockcell: () => job('正在解除锁定', () => control('cell.unlock_all'), '已解除锁定'),
  aslot(s) { X.aslot = +s; tried.apn = 0; paint(); need('apn'); },
  async apn(i) { const a = X.apn[X.aslot], p = a.list[i]; if (i === 'auto' ? a.mode === 0 : a.mode === 1 && a.on === p.profileId) return; if (!await sure('切换 APN', a.card ? `${SLOTN[X.aslot]} 将短暂断网。无法连接时自动恢复。` : '将短暂断网。', '切换')) return; if (a.card) { await devJob('正在切换 APN', 'apn/use', { card: a.card, id: p?.profileId || '' }, 'APN 已切换'); return void need('apn'); } job('正在切换 APN', async () => { if (p) await control('apn.enable', { slot_id: X.aslot, profile_id: p.profileId }); await control('apn.set_mode', { slot_id: X.aslot, mode: p ? 1 : 0 }); await load.apn(); }, 'APN 已切换'); },
  async apnadd() { const c = X.apn[X.aslot].card; if (c) { const r = await apnAsk4('添加 APN', {}); if (r) await apnPut(c, r, 'APN 已添加，轻点启用'); return; } const r = await apnAsk('添加 APN', '', ''); if (r) apnSave('apn.add', { name: r.n || r.a, apn: r.a, auth_mode: 0, pdp_type: 3 }, 'APN 已添加，轻点启用'); },
  async apndel(i) { const a = X.apn[X.aslot], p = a.list[i]; if (a.mode === 1 && a.on === p.profileId) return toast('正在使用，请先切换到其他 APN'); if (await sure('删除“' + (p.profilename || p.wanapn) + '”', '此操作无法撤销。', '删除', true)) job('正在删除', async () => { await dev('apn/delete', { card: a.card, id: p.profileId }); await load.apn(); }, 'APN 已删除'); },
  async apnedit(i) { const c = X.apn[X.aslot].card, p = X.apn[X.aslot].list[i]; if (c) { const r = await apnAsk4('更改 APN', p); if (r) await apnPut(c, { id: p.profileId, ...r }, 'APN 已保存'); return; } const r = await apnAsk('更改 APN', p.profilename, p.wanapn); if (r) apnSave('apn.modify', { profile_id: p.profileId, name: r.n || r.a, apn: r.a }, 'APN 已保存'); },
  nat: () => job('正在检测，最长 20 秒', async () => { X.nat = await control('nat.detect', {}, { timeout: 30000 }); }, '测速完成'),
  /* SIM 卡、eSIM */
  async sim(i, w) { i = +i; w = +w; if (X.sim?.[i] === w) return; if (i === esjl() && esRun()) { toast('正在操作 eSIM，完成后再切换'); return; } if (!await sure(`卡 ${i + 1} 切换为${SRC[w]}`, i ? '此卡将短暂断开。' : '将短暂断网，无线局域网连接不受影响。', '切换')) return; job(`正在将 卡 ${i + 1} 切换为${SRC[w]}`, async () => { let err = null; try { await ubus('zwrt_zte_mdm.api', i ? 'sub_modem_switch_slot' : 'sim_switch_slot', i ? { sub_modem_num: i === 1 ? 1 : 0, sub_modem_slot: w } : { slot: w }); } catch (e) { err = e; } for (let k = 0; k < (err ? 4 : 12); k++) { await wait(T.again / 2); await load.sim().catch(() => { }); if (X.sim?.[i] === w) return; } throw new Fail(err ? `卡 ${i + 1} 切换失败，设备拒绝该设置` : `卡 ${i + 1} 切换未完成，请稍后查看`); }, `卡 ${i + 1} 已切换为${SRC[w]}`); },
  esl(i) { esLine(+i); paint(); need('esim').finally(paint); },
  scan: () => host('scan'), album: () => host('album'),
  async code() { const r = await sheet({ title: '手动输入详细信息', text: '由运营商提供，以 LPA:1$ 开头。', fields: [{ k: 'c', label: '激活码', rows: 3, hint: 'LPA:1$…' }], yes: '继续', check: v => lpaOf(v.c) ? '' : '激活码无效，须以 LPA:1$ 开头' }); if (r) install(lpaOf(r.c)); },
  async es(k) {
    const id = cur()[1], p = X.esim?.profiles?.find(x => x.iccid === id);
    if (k === 'yes' && X.esim.job.need_code) { const r = await sheet({ title: '确认码', text: '由运营商提供。', fields: [{ k: 'c', label: '确认码', max: 40 }], yes: '安装', check: v => v.c ? '' : '请填写确认码' }); return r && esDo('answer', { accept: true, confirm: r.c }); }
    if (k === 'yes' || k === 'no') return esDo('answer', { accept: k === 'yes' });
    if (k === 'power') { if (await sure('SIM 卡重新上电', esn() + ' 将断开约 30 秒。', '重新上电')) esDo('scan', { power: true }); return; }
    if (k === 'name') { const r = await sheet({ title: 'eSIM 名称', fields: [{ k: 'n', label: '名称', value: p.nickname, max: 63, hint: p.name || '' }], yes: '保存' }); if (r) { await esDo('rename', { iccid: id, name: r.n.trim() }); } return; }
    if (k === 'on') { if (await sure('切换到 ' + esName(p), esn() + ' 将断开约 30 秒。', '切换')) { back(); esDo('enable', { iccid: id }); } return; }
    if (k === 'del') { if (await sure('删除 ' + esName(p), '删除后无法恢复，多数激活码仅限使用一次。', '删除', true)) { back(); esDo('delete', { iccid: id }); } return; }
    esDo(k);
  },
  async esn(k) {
    const id = cur()[1], n = noteOf(id); if (k === 'all') return esDo('notify', {}); if (!n) return;
    if (k === 'forget' && !await sure('移除此通知', '移除后无法再发送，运营商无法收到此通知。', '移除', true)) return;
    back(); esDo(k === 'forget' ? 'forget' : 'notify', id[0] === 's' ? { sent: n.id } : { seq: n.seq });
  },
  /* 无线局域网、设备 */
  wname: g => wifiSave(+g, false), wkey: g => wifiSave(+g, true),
  async wonoff() { const on = X.wstate.module?.user_enabled ?? X.wstate.module?.enabled; if (on && !await sure('关闭无线局域网', '手机将断开连接，仅可在设备屏幕上重新打开。', '关闭', true)) return; job(WIFI, async () => { await cut(() => control('wifi.set_module', { enabled: !on })); if (!on) await settle(); }, on ? '无线局域网正在关闭' : '无线局域网已打开'); },
  async wband(b) { const on = X.wstate.radios.find(r => r.band === b)?.enabled, n = b === '2g' ? '2.4 GHz' : '5 GHz'; if (!await sure((on ? '关闭 ' : '打开 ') + n, '无线局域网将断开约 30 秒。' + (on ? '仅支持此频段的设备将无法连接。' : ''), on ? '关闭' : '打开')) return; job(WIFI, async () => { await cut(() => control('wifi.radio.set', { band: b, enabled: !on }, { timeout: 40000 })); await settle(); }, n + (on ? ' 已关闭' : ' 已打开')); },
  nfc: () => job('正在保存', () => control('nfc.set', { enabled: !S.nfc.enabled }), S.nfc.enabled ? 'NFC 已关闭' : 'NFC 已打开'),
  async guest() { const on = X.ap.guest_2g?.on || X.ap.guest_5g?.on; if (!await sure(on ? '关闭访客网络' : '打开访客网络', '无线局域网将断开约 30 秒。', on ? '关闭' : '打开')) return; job(WIFI, async () => { await cut(() => control('wifi.guest.set', { enabled: !on }, { timeout: 40000 })); await settle(); await load.wifi(); }, on ? '访客网络已关闭' : '访客网络已打开'); },
  gtime: m => +m === X.guest?.active_time_minutes ? 0 : job(WIFI, async () => { await cut(() => control('wifi.guest.set', { active_time: +m }, { timeout: 40000 })); await settle(); await load.wifi(); }, '时限已保存'),
  async ch(c) { if (+c !== X.radio[X.band].ch && await sure('更改信道', '无线局域网将断开约 30 秒。', '保存')) radio('wireless.config', 'channel', +c, '信道已保存'); },
  async bw(w) { if (+w !== X.radio[X.band].w && await sure('更改带宽', '无线局域网将断开约 30 秒。', '保存')) radio('wifi.bandwidth.set', 'width', +w, '带宽已保存'); },
  async pw(p) { if (+p !== X.radio[X.band].pct && await sure('更改发射功率', '无线局域网将断开约 30 秒。', '保存')) radio('wifi.txpower.apply', 'percent', +p, '发射功率已保存'); },
  async rename() { const mac = cur()[1], c = S.clients.list.find(x => x.mac === mac), r = await sheet({ title: '更改备注', fields: [{ k: 'n', label: '备注', value: c?.name || '', max: 30 }], yes: '保存', check: v => v.n.trim() ? '' : '备注不能为空' }); if (r) job('正在保存', () => control('client.rename', { mac, hostname: r.n.trim() }), '备注已保存'); },
  async block() { const mac = cur()[1]; if (await sure('屏蔽此设备', '立即断开，且之后无法连接。无线局域网将短暂断开。', '屏蔽此设备', true) && await job('正在屏蔽', () => cut(() => control('client.block', { mac })), '已屏蔽')) back(); },
  async unblock(...m) { if (await sure('取消屏蔽', '无线局域网将短暂重新启动。', '取消屏蔽')) job('正在保存', () => cut(() => control('client.unblock', { mac: m.join(':') })), '已取消屏蔽'); },
  /* 短信、流量 */
  compose: () => compose('', cur()[0] === 'query' ? X.smsw : Math.max(0, X.smsv)), reply: () => { const m = msg(cur()[1]); if (m) compose(m.num, m.c); },
  smsv(v) { X.smsv = +v; X.smsn = 50; if (+v >= 0) X.smsw = +v; }, smsw(v) { X.smsw = +v; }, smsmore() { X.smsn += 50; },
  /* 先问设备现在有多少条，确认的就是这些。之后才到的不删 */
  async smsclear() {
    if (busy) { toast('上一操作尚未完成'); return; }
    const r = await ask(9470, 'GET', '/sms/state', undefined, { timeout: 9000 }).catch(() => null); if (r?.status !== 200) { toast('设备无响应，请重试'); return; }
    const v = X.smsv, c = r.j.cards.filter(x => x.mark && (v < 0 || SIMN[v] === x.card)), n = c.reduce((a, x) => a + x.total, 0), nm = x => `卡 ${SIMN.indexOf(x.card) + 1}`;
    if (!n) { toast('无短信'); return; }
    if (!await sure(v < 0 ? '清空全部短信' : `清空卡 ${v + 1} 的短信`, `${c.length > 1 ? c.map(x => `${nm(x)}：${x.total} 条`).join('，') + `，共 ${n} 条，` : `${nm(c[0])} 的 ${n} 条短信`}将全部删除。此操作无法撤销。`, '清空', true)) return;
    job('正在清空短信', async () => {
      try {
        const s = await ask(9470, 'POST', '/sms/clear', { cards: Object.fromEntries(c.map(x => [x.card, x.mark])) }, { timeout: 15000 }); if (s.status !== 200) throw new Fail(s.j?.error || '操作失败，请重试');
        let k = s.j.clear; const no = k.no, end = Date.now() + 300000;
        while (k.run) {
          busy = k.step || busy; paint(); await wait(T.poll / 2); if (Date.now() > end) throw new Fail('设备仍在处理，请稍后查看');
          const g = await ask(9470, 'GET', '/sms/state', undefined, { timeout: 9000 }).catch(e => { if (e.kind === 'login') throw e; }); if (g?.status !== 200) continue;
          k = g.j.clear; if (k?.no !== no) throw new Fail('结果未知，请查看短信列表');
        }
        if (!k.ok) throw new Fail(k.text); return k.text;
      } finally { await load.sms().catch(() => { }); }
    }, t => t);
  },
  async delsms() { const m = msg(cur()[1]); if (m && await sure('删除此短信', '此操作无法撤销。', '删除', true) && await job('正在删除', () => m.c ? smsDo('delete', { card: m.card, ids: [m.id] }) : control('sms.delete', { ids: m.id + ';' }), '短信已删除')) back(); },
  async cmd(i) { const w = X.smsw, [t, n, c] = CMDS[opIdx(w)][i]; if (await sure(t, `使用卡 ${w + 1} 发送 ${c} 至 ${n}，按资费计费。`, '发送')) sendSms(n, c, w); },
  async quota() { const id = usageCard(), a = acct(id), r = await gibField(wayText(id) + ' 每月流量', '套餐内通用流量。', a.plan ? trim0((a.plan / GIB).toFixed(1)) : ''); if (r) { const v = parseFloat(r.v); v > 0 ? job('正在保存', () => dev('plan', { id, bytes: Math.round(v * GIB), on: true }), '每月流量已保存') : toast('须大于 0'); } },
  async used() { const id = usageCard(), r = await gibField('校准' + wayText(id) + ' 已用流量', '参照运营商短信填写。', trim0((acct(id).used / GIB).toFixed(1))); if (r) job('正在保存', () => dev('used', { id, bytes: Math.round(parseFloat(r.v) * GIB) }), '已用流量已校准'); },
  limit() { const id = usageCard(), a = acct(id); return !a.plan ? DO.quota() : job('正在保存', () => dev('plan', { id, bytes: a.plan, on: !a.on }), a.on ? '已关闭流量提醒' : '已打开流量提醒'); },
  async day(d) { if (await job('正在保存', () => dev('day', { id: usageCard(), day: +d }), `每月 ${d} 日清零`)) back(); },
  /* 散热、供电、维护 */
  fan: m => job('正在保存', () => devOld() ? control('cooling.fan.set_mode', { mode: m }) : dev('fan', { mode: m }), m === 'off' ? '风扇已关闭' : '风扇已设置'), liq: m => job('正在保存', () => control('cooling.liquid.set_mode', { mode: m }), '液冷已设置'),
  charge: () => job('正在保存', async () => { X.charge = { ...X.charge, ...await control('battery.charge_protection.set', { disabled: !X.charge.disabled }) }; }, X.charge.disabled ? '优化电池充电已打开' : '优化电池充电已关闭'), chargenow: () => job('正在保存', async () => { X.charge = { ...X.charge, ...await control('battery.charge_protection.release') }; }, '本次充电至 100%'),
  dps: () => job('正在保存', () => control('power.direct_supply.set', { enabled: !S.power.direct_supply.enabled }), S.power.direct_supply.enabled ? '直供电已关闭' : '直供电已打开'),
  rec: () => recSave({ enabled: !X.rec.config.enabled }, X.rec.config.enabled ? '自动恢复已关闭' : '自动恢复已打开'),
  async recboot() { const on = X.rec.config.reboot_after_failures; if (on || await sure('恢复失败时重新启动', '长时间断网时自动重新启动，6 小时内最多一次。', '打开')) recSave({ reboot_after_failures: !on }, on ? '自动重新启动已关闭' : '自动重新启动已打开'); },
  rb: () => job('正在保存', () => control('schedule.reboot.set', { enabled: !S.reboot_schedule.enabled, time: S.reboot_schedule.time || '04:00' }), S.reboot_schedule.enabled ? '定时重新启动已关闭' : `每天 ${S.reboot_schedule.time} 重新启动`),
  async rbtime() { const r = await sheet({ title: '重新启动时间', fields: [{ k: 't', label: '时间', value: S.reboot_schedule?.time || '04:00', type: 'time' }], yes: '保存', check: v => /^([01]\d|2[0-3]):[0-5]\d$/.test(v.t) ? '' : '时间无效' }); if (r) job('正在保存', () => control('schedule.reboot.set', { enabled: !!S.reboot_schedule?.enabled, time: r.t }), '时间已改为 ' + r.t); },
  /* 网络数据 */
  stk(k) { X.stv.kind = k; paint(); need('strank'); }, stp(p) { X.stv.per = p; paint(); need('strank'); },
  uline(id) { stack[stack.length - 1] = ['usage', id]; lastHtml = ''; paint(); need('uc'); },
  stcap(i) { const mac = cur()[1], [per, bytes, t] = CAPS[+i]; job('正在保存', async () => { await stDo('cap', { mac, per, bytes }); await load.stdev(); }, per ? '上限已改为' + t : '已改为不限'); },
  async stfo() { const on = X.sts?.failover?.on; if (on && !await sure('关闭断线切换', '卡 1 异常时不再自动切换。', '关闭')) return; job('正在保存', async () => { await stDo('failover', { on: !on }); await load.stq(); }, on ? '断线切换已关闭' : '断线切换已打开'); },
  async stsub(id) { const c = X.sts.failover.cards.find(x => x.id === id), use = !c.use; if (use && c.ai && !await sure(`将${wayText(id)} 作为备用卡`, '此卡为 AI 专用。卡 1 断线时，其他流量也将使用此卡。', '打开')) return; job('正在保存', async () => { await stDo('failover', { card: id, use }); await load.stq(); }, wayText(id) + (use ? ' 已设为备用卡' : ' 已取消备用卡')); },
  async stlock(k) { if (await sure('锁定此基站', '将短暂断网。锁定后只连接该基站，更换地点可能无信号。在“网络模式与频段 → 小区锁定”中解除。', '锁定')) job('正在锁定', async () => { await stDo('lock', { key: +k }); await load.stcells(); }, '已锁定，正在重新连接'); },
  stnbr() { const on = X.stn?.on; job('正在保存', async () => { await stDo('nbr', { on: !on }); await load.stnbr(); }, on ? '已停止扫描' : '开始扫描'); },
  stsched() { const on = X.stsp?.sched?.on; job('正在保存', async () => { await stDo('sched', { on: !on }); await load.stsp(); }, on ? '定时测速已关闭' : `每天 ${X.stsp?.sched?.hour ?? 4}:00 测速`); },
  sthour(h) { job('正在保存', async () => { await stDo('sched', { hour: +h }); await load.stsp(); }, `已改为每天 ${h}:00`); },
  stack() { job('正在保存', async () => { await stDo('ack'); await load.st(); }); },
  async stexp(w) {
    const e = EXPS.find(x => x[0] === w); let r;
    try { r = await ask(9470, 'GET', '/stats/export?what=' + w, undefined, { timeout: 20000 }); } catch (x) { if (x.kind !== 'login') toast(x.message); return; }
    if (r.status !== 200 || !r.j?.ok) { toast(r.status === 404 ? '需要设备版本 7.6 或更高' : '导出失败，请重试'); return; }
    if (r.j.csv.split('\n').filter(Boolean).length < 2) { toast('暂无' + e[1] + '数据'); return; }
    const d = new Date(), name = `topflow-${e[2]}-${d.getFullYear()}${String(d.getMonth() + 1).padStart(2, '0')}${String(d.getDate()).padStart(2, '0')}.csv`;
    let t = r.j.csv; if (t.length > 380000) { const l = t.split('\n'); t = l[0] + '\n' + l.slice(1).join('\n').slice(-370000).replace(/^[^\n]*\n/, ''); toast('表格过长，仅导出最近部分'); }
    host('share', { name, text: '\ufeff' + t });
  },
  async cwon(k) {
    const mac = cur()[1], w = winsOf(ruleOf(mac)); w[+k].on = !w[+k].on; if (w[+k].on && w[+k].from === w[+k].to) { w[+k].from = 1320; w[+k].to = 420; }
    job('正在保存', () => careDo('time', { mac, win: w }), w[+k].on ? `每天 ${mm(w[+k].from)} 至 ${mm(w[+k].to)} 断网` : '该时间安排已取消');
  },
  async cwtime(k) {
    const mac = cur()[1], w = winsOf(ruleOf(mac)), x = w[+k];
    const r = await sheet({ title: '时间安排', text: '结束时间早于开始时间时，断网至次日。', fields: [{ k: 'f', label: '开始', value: mm(x.from), type: 'time' }, { k: 't', label: '结束', value: mm(x.to), type: 'time' }], yes: '保存', check: v => !/^\d\d:\d\d/.test(v.f) || !/^\d\d:\d\d/.test(v.t) ? '时间无效' : v.f.slice(0, 5) === v.t.slice(0, 5) ? '开始和结束时间不能相同' : '' });
    if (!r) return; const p = t => +t.slice(0, 2) * 60 + +t.slice(3, 5); x.from = p(r.f); x.to = p(r.t); x.on = true;
    job('正在保存', () => careDo('time', { mac, win: w }), `已改为 ${mm(x.from)} 至 ${mm(x.to)}`);
  },
  cwday(k, b) { const mac = cur()[1], w = winsOf(ruleOf(mac)), d = w[+k].days ^ (1 << +b); if (!d) { toast('至少保留一天'); return; } w[+k].days = d; job('正在保存', () => careDo('time', { mac, win: w }), daysText(d)); },
  cwset(k, d) { const mac = cur()[1], w = winsOf(ruleOf(mac)); w[+k].days = +d; job('正在保存', () => careDo('time', { mac, win: w }), daysText(+d)); },
  async cquota(v) {
    const mac = cur()[1]; let m = +v;
    if (v === 'x') { const r = await sheet({ title: '每天上网时长', fields: [{ k: 'm', label: '分钟', value: String(n0(ruleOf(mac)?.quota) || 150), mode: 'numeric' }], yes: '保存', check: x => !(+x.m >= 1 && +x.m <= 1440) ? '请填写 1 至 1440 分钟' : '' }); if (!r) return; m = Math.round(+r.m); }
    job('正在保存', () => careDo('time', { mac, quota: m }), m ? '每天上网时长 ' + dur(m) : '已取消时长限制');
  },
  cpause(m) { job('正在保存', () => careDo('pause', { mac: cur()[1], min: +m }), +m < 0 ? '暂停至次日 7:00' : '暂停 ' + dur(+m)); },
  cpass(m) { job('正在保存', () => careDo('pass', { mac: cur()[1], min: +m }), +m ? '放行 ' + dur(+m) : '恢复规则'); },
  cbonus(m) { job('正在保存', () => careDo('bonus', { mac: cur()[1], min: +m }), '今天延长 ' + dur(+m)); },
  async blk(k) {
    const b = X.care?.block || {}; if (k === 'on' && b.on && !await sure('关闭广告拦截', '广告和恶意网站将不再拦截。', '关闭')) return;
    job('正在保存', () => careDo('block', { [k]: !b[k] }), k === 'on' ? (b.on ? '拦截已关闭' : '拦截已打开，正在下载规则') : '已保存');
  },
  async blklet(n) { if (await sure('放行此网址', n + ' 及其子域名将不再拦截，对所有设备生效。', '放行')) job('正在保存', () => careDo('allow', { name: n, on: true }), '已放行，请重新打开 App'); },
  async blkunlet(n) { if (await sure('移除放行', n + ' 将恢复拦截。', '移除')) job('正在保存', () => careDo('allow', { name: n, on: false }), '已移除'); },
  blkmode(v) { job('正在保存', () => careDo('block', { mode: +v }), +v ? '仅拦截已打开的设备' : '拦截全部设备'); },
  blkdev(...a) { const mac = a.join(':'), d = ruleOf(mac), md = X.care.block.mode, inn = md ? d?.noblock : !d?.noblock; job('正在保存', () => careDo('blockdev', { mac, on: !inn }), inn ? '该设备已停止拦截' : '该设备已开始拦截'); },
  blkup() { job('正在更新', async () => { await careDo('update'); for (let i = 0; i < 40 && X.care.block.updating; i++) { await wait(3000); await load.care(); } }, () => X.care.block.message || '更新完成'); },

  bksave() {
    job('正在备份', async () => {
      const r = await ask(9470, 'GET', '/care/backup', undefined, { timeout: 15000 }); if (r.status !== 200 || !r.j?.files) throw new Fail(r.status === 404 ? '需要设备版本 7.8 或更高' : '备份失败');
      await load.bk(); X.bk.unshift({ when: r.j.when, files: Object.keys(r.j.files).length, data: r.j }); X.bk = X.bk.slice(0, 5);
      await host('save', { k: 'backups', v: JSON.stringify(X.bk) });
    }, '已备份到手机');
  },
  async bkload(i) {
    const b = X.bk?.[+i]; if (!b || !await sure('恢复此备份', `${b.when} 的备份将替换当前设置，服务将重新启动。`, '恢复', true)) return;
    job('正在恢复', async () => { const r = await ask(9470, 'POST', '/care/restore', { backup: b.data }, { timeout: 30000 }); if (r.status !== 200) throw new Fail(r.j?.error || '恢复失败'); await backAgain(); }, '恢复完成');
  },
  bkshare(i) { const b = X.bk?.[+i]; if (b) host('share', { name: `topflow-backup-${b.when.replace(/[^0-9]/g, '').slice(0, 12)}.json`, text: JSON.stringify(b.data, null, 1) }); },
  async bkdel(i) { if (!await sure('删除此备份', '仅删除手机中的备份。', '删除', true)) return; X.bk.splice(+i, 1); await host('save', { k: 'backups', v: JSON.stringify(X.bk) }); paint(); },
  async rmsw() {
    const on = X.remote.on; if (on && !await sure('关闭远程访问', away() ? '当前为远程连接，关闭后立即断开，需连接设备的无线局域网才能重新打开。' : '关闭后无法远程连接 TopFlow。重新打开时无需再次登录。', '关闭', true)) return;
    if (await job('正在保存', () => rmDo('set', { on: !on }), on ? '远程访问已关闭' : '已打开')) learn().then(paint, () => { });
  },
  rmgo() { host('web', { url: X.remote.url }); },
  async rmout() { if (await sure('退出 Tailscale 账号', '将从 Tailscale 账号中移除 TopFlow，之后无法远程连接。', '退出', true)) job('正在退出', () => rmDo('logout'), '已退出'); },
  almsw() { const a = X.remote.alert; if (!a.on && !a.to) return DO.almto(); job('正在保存', () => rmDo('alert', { on: !a.on }), a.on ? '提醒已关闭' : '新短信提醒已打开'); },
  async almto() {
    const a = X.remote.alert, r = await sheet({ title: '推送地址', text: X.ios ? '安装 Bark，复制首页显示的地址并粘贴至此。' : '安装 ntfy 并订阅一个不易猜测的名称，此处填写 https://ntfy.sh/ 加该名称。知道该名称的人均可收到提醒。', fields: [{ k: 't', label: '地址', value: a.to || (X.ios ? '' : 'https://ntfy.sh/topflow-' + hexOf(crypto.getRandomValues(new Uint8Array(5)))), hint: 'https://…' }, { k: 'k', label: '推送服务', value: a.kind || (X.ios ? 'bark' : 'ntfy'), opts: [['bark', 'Bark'], ['ntfy', 'ntfy']] }], yes: '打开提醒', check: v => /^https:\/\/[^\s/]+\/\S{4,}$/.test(v.t.trim()) ? '' : '须填写以 https:// 开头的完整地址' });
    if (!r) return; const m = r.t.trim(), bark = /^https:\/\/api\.day\.app\//.test(m), t = bark ? m.split('/').slice(0, 4).join('/') : m;
    if (await job('正在保存', () => rmDo('alert', { on: true, to: t, kind: bark ? 'bark' : /^https:\/\/ntfy\.sh\//.test(t) ? 'ntfy' : r.k }))) DO.almtest();
  },
  almtest() { job('正在发送测试消息', async () => { try { await rmDo('test'); } finally { await learn().catch(() => { }); } }, '测试消息已发送，请查看通知'); },
  snap() { job('正在备份', () => careDo('snap'), '设备备份已保存'); },
  async snapload(n) { if (await sure('恢复设备上的此备份', '将替换当前设置，服务将重新启动。', '恢复', true)) job('正在恢复', async () => { await careDo('restore', { name: n }).catch(e => { if (e.kind !== 'lost') throw e; }); await backAgain(); }, '恢复完成'); },
  async snapdel(n) { if (await sure('删除此备份', '此操作无法撤销。', '删除', true)) job('正在删除', () => careDo('snapdel', { name: n }), '已删除'); },
  stmo(m) { X.stm = m; X.stmo = null; paint(); need('stmo'); },
  async streset(w) { const t = RESETS.find(x => x[0] === w)[1]; if (await sure('清除' + t, '此操作无法撤销。', '清除', true)) job('正在清除', async () => { await stDo('reset', { what: w }); await load.st(); }, t + '已清除'); }
};
const apnAsk = (title, n, a) => sheet({ title, text: '参照运营商参数填写。', fields: [{ k: 'n', label: '名称', value: n, hint: '选填' }, { k: 'a', label: '蜂窝数据网络', value: a }], yes: '保存', check: v => !/^[A-Za-z0-9._-]{1,64}$/.test(v.a) ? 'APN 仅支持字母、数字' : '' });
/* 卡 2、卡 3：设备上的服务自己存，可以有用户名和密码。密码不会读回来 */
const SLOTN = { 1: '卡 1', 201: '卡 2', 101: '卡 3' };
const apnAsk4 = async (title, p) => {
  const r = await sheet({ title, text: '参照运营商参数填写。', fields: [{ k: 'n', label: '名称', value: p.profilename, hint: '选填', max: 47 }, { k: 'a', label: '蜂窝数据网络', value: p.wanapn }, { k: 'u', label: '用户名', value: p.user, hint: '选填', max: 64 }, { k: 'p', label: '密码', type: 'password', hint: p.pass ? '留空则不更改' : '选填', max: 64 }, { k: 'h', label: '认证方式', value: p.auth || 1, opts: [[1, 'PAP'], [2, 'CHAP']] }], yes: '保存', check: v => !/^[A-Za-z0-9._-]{1,64}$/.test(v.a) ? 'APN 仅支持字母、数字' : v.p && !v.u ? '请填写用户名' : '' });
  return r && { name: r.n || r.a, apn: r.a, user: r.u, auth: +r.h, ...(r.p ? { pass: r.p } : {}) };
};
/* 改的是正在用的那条时，设备会换上新的内容再连一次；没有连上就恢复 */
const apnPut = async (card, o, ok) => { const a = X.apn[X.aslot], live = a.mode === 1 && a.on === o.id; await devJob(live ? '正在切换 APN' : '正在保存', 'apn/save', { card, ...o }, ok); await need('apn'); };
const netSel = () => X.dev?.selects ? X.dev.selects[X.nsim] : X.dev?.select;
const DEV = {}; for (const k in DO) DEV[k] = DO[k];
document.addEventListener('click', e => { const b = e.target.closest('[data-a]'); if (!b || b.disabled) return; const [k, ...a] = b.dataset.a.split(':'); if (busy && !['back', 'tab', 'go', 'x', 'eid', 'openapp'].includes(k)) { toast('上一操作尚未完成'); return; } DEV[k]?.(...a); });
const hold = on => { held = on; if (!on && dirty) { dirty = false; setTimeout(paint, 60); } };
addEventListener('pointerdown', () => hold(true)); for (const e of ['pointerup', 'pointercancel']) addEventListener(e, () => hold(false));

/* ------------------------------------------------------------ 二维码、颜色、开始 */
const qrs = {};
function qrOf(a) { const q = s => s.replace(/([\\;,:"])/g, '\\$1'), t = `WIFI:T:${a.key ? 'WPA' : 'nopass'};S:${q(a.ssid)}${a.key ? ';P:' + q(a.key) : ''}${a.hidden ? ';H:true' : ''};;`; if (!(t in qrs)) { qrs[t] = ''; host('qr', { text: t }).then(r => { const n = r.size; let d = ''; for (let y = 0; y < n; y++) for (let x = 0; x < n; x++) if (r.bits[y * n + x] === '1') d += `M${x} ${y}h1v1h-1z`; qrs[t] = `<svg viewBox="0 0 ${n} ${n}" role="img" aria-label="无线局域网二维码" shape-rendering="crispEdges"><path d="${d}" fill="#000"/></svg>`; paint(); }); } return qrs[t]; }
/* 手机状态栏跟着页面上沿的颜色走 */
let dressed = '';
function dress() {
  const t = THEMES[me.theme], o = { page: t.page, top: t.page, bar: t.page, dark: me.theme !== 1, topdark: me.theme !== 1 }, k = JSON.stringify(o);
  document.documentElement.className = 't' + me.theme + (me.look === 'flat' ? '' : ' g'); if (k !== dressed) { dressed = k; host('color', o); }
}
(async () => {
  const r = await host('start'); X.ver = r.version; X.ios = r.os === 'ios'; me.ip = r.ip || r.gateway || me.ip; me.far = (await host('load', { k: 'far' })).v || ''; me.key = (await host('load', { k: 'key', secret: true })).v || ''; if (!/^[0-9a-f]{64}$/.test(me.key)) me.key = ''; me.token = r.token || ''; me.theme = THEMES[n0(r.theme)] ? n0(r.theme) : 0; if (r.test) Object.assign(T, r.test);
  me.look = (await host('load', { k: 'look' })).v === 'flat' ? 'flat' : '';
  if (me.token) begin(); else paint(); if (r.text) got(r.text, r.from);
})();
