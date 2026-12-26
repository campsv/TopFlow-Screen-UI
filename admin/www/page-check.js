'use strict';
/* 检测。让设备从每个出口去问外面的公开服务，再把答案放在一起比。SPDX-License-Identifier: MIT */

const COLO = { HKG: '香港', SIN: '新加坡', NRT: '东京', HND: '东京', KIX: '大阪', FUK: '福冈', OKA: '冲绳', ICN: '首尔', TPE: '台北', KHH: '高雄', MFM: '澳门', BKK: '曼谷', KUL: '吉隆坡', JHB: '新山', MNL: '马尼拉', CGK: '雅加达', SGN: '胡志明市', HAN: '河内', DAD: '岘港', PNH: '金边', ULN: '乌兰巴托', SYD: '悉尼', MEL: '墨尔本', AKL: '奥克兰', LAX: '洛杉矶', SJC: '圣何塞', SFO: '旧金山', SEA: '西雅图', PDX: '波特兰', PHX: '凤凰城', LAS: '拉斯维加斯', DEN: '丹佛', DFW: '达拉斯', IAH: '休斯敦', ORD: '芝加哥', MSP: '明尼阿波利斯', DTW: '底特律', ATL: '亚特兰大', MIA: '迈阿密', IAD: '华盛顿', EWR: '纽约', JFK: '纽约', BOS: '波士顿', YYZ: '多伦多', YVR: '温哥华', YUL: '蒙特利尔', YYC: '卡尔加里', LHR: '伦敦', FRA: '法兰克福', AMS: '阿姆斯特丹', CDG: '巴黎', MAD: '马德里', MXP: '米兰', ZRH: '苏黎世', VIE: '维也纳', WAW: '华沙', ARN: '斯德哥尔摩', HEL: '赫尔辛基', IST: '伊斯坦布尔', DME: '莫斯科', DXB: '迪拜', DOH: '多哈', BOM: '孟买', DEL: '德里', JNB: '约翰内斯堡', GRU: '圣保罗', SCL: '圣地亚哥', MEX: '墨西哥城' };
let REGION; try { REGION = new Intl.DisplayNames(['zh-CN'], { type: 'region' }); } catch (e) { /* 旧浏览器显示代码 */ }
const ccName = c => { if (!/^[A-Za-z]{2}$/.test(c || '')) return '-'; try { return REGION.of(c.toUpperCase()).replace('特别行政区', ''); } catch (e) { return c; } };
const colo = c => c ? `${esc(COLO[c] || c)}${COLO[c] ? ` <span class="dim xs">${esc(c)}</span>` : ''}` : '-';
const IPRE = /^(\d{1,3}(\.\d{1,3}){3}|[0-9a-f:]+:[0-9a-f:]+)$/i;
const hid = ip => !ip ? '-' : X.v.hide ? ip.includes(':') ? ip.split(':').slice(0, 2).join(':') + ':••••' : ip.split('.').slice(0, 1) + '.•••.•••.•••' : ip;
const ipHtml = ip => `<span class="mono">${esc(hid(ip))}</span>`;
const hideBtn = () => btn('hide', X.v.hide ? '显示 IP' : '隐藏 IP', { ic: 'eye', free: 1 });
DO.hide = () => { X.v.hide = !X.v.hide; paint(); }; DO.hide.free = 1;
X.ck = { geo: {}, tr: {}, st: {} };
const CK = X.ck, ways = () => [0, 1, 2].filter(i => sim(i).on).concat(node() ? [3] : []);
/* 一次最多同时 n 件 */
const pool = async (list, n, f) => { const q = [...list]; await Promise.all(Array.from({ length: n }, async () => { while (q.length) { try { await f(q.shift()); } catch (e) { if (e.kind === 'login') throw e; } } })); };
const trace = async (way, host = 'www.cloudflare.com') => { const r = await web(way, `https://${host}/cdn-cgi/trace`), o = {}; for (const l of (r.body || '').split('\n')) { const i = l.indexOf('='); if (i > 0) o[l.slice(0, i)] = l.slice(i + 1).trim(); } return { ok: IPRE.test(o.ip || ''), ip: o.ip || '', loc: o.loc, colo: o.colo, http: o.http, tls: o.tls, warp: o.warp, kex: o.kex, sni: o.sni, ms: r.first, connect: r.connect, why: r.why, via: r.via, rule: r.rule, code: r.http, at: Date.now() / 1000 }; };
/* 第一次打开时自己测一遍 */
const auto = (k, f) => { if (!CK.st[k]) { CK.st[k] = 1; setTimeout(f, 60); } };     /* f 自己会记“正在测” */
const runCk = async (k, f) => { if (CK.st[k] === 2) return; CK.st[k] = 2; paint(); try { await f(); } catch (e) { if (e.kind !== 'login') toast(e.message); } CK.st[k] = 3; CK['at_' + k] = Date.now() / 1000; paint(); };
const ing = k => CK.st[k] === 2, atOf = k => ing(k) ? '正在测试' : CK['at_' + k] ? when(CK['at_' + k]) + ' 检测时间' : '';

/* ------------------------------------------------------------ 一个 IP 的底细 */
const yes = v => v === true || v === 'yes' || v === 1;
async function lookIp(ip, way = 4) {
  if (CK.geo[ip]?.src?.length) return CK.geo[ip];
  const g = { ip, src: [], at: Date.now() / 1000 };
  const T = [
    async () => { const r = await webJ(way, 'https://api.ipapi.is/?q=' + encodeURIComponent(ip)); if (r.error) throw 0; const l = r.location || {}, a = r.asn || {}, c = r.company || {}; g.a = r; g.src.push({ n: 'ipapi.is', o: 0, city: [ccName(l.country_code), l.city].filter(x => x && x !== '-').join(' '), type: yes(r.is_mobile) ? '移动网络' : yes(r.is_datacenter) ? '机房' : { isp: '家庭宽带', business: '企业', education: '学校', hosting: '机房' }[c.type] || '', px: yes(r.is_proxy) || yes(r.is_vpn) || yes(r.is_tor), risk: parseFloat(c.abuser_score) || 0, riskT: /\((.+)\)/.exec(c.abuser_score || '')?.[1] }); g.cc = l.country_code; g.city = l.city; g.state = l.state; g.lat = l.latitude; g.lon = l.longitude; g.tz = l.timezone; g.asn = a.asn; g.org = a.org || c.name; g.net = a.route || c.network; g.asncc = a.country; g.abuse = r.abuse?.email; },
    async () => { const r = await webJ(way, `http://ip-api.com/json/${encodeURIComponent(ip)}?fields=66846719`); if (r.status !== 'success') throw 0; g.b = r; g.src.push({ n: 'ip-api.com', o: 1, city: [ccName(r.countryCode), r.city].filter(x => x && x !== '-').join(' '), type: r.mobile ? '移动网络' : r.hosting ? '机房' : '家庭宽带或公司', px: r.proxy }); g.rev = r.reverse; g.b_ = r; },
    async () => { const r = await webJ(way, 'https://ipwho.is/' + encodeURIComponent(ip)); if (r.success === false) throw 0; g.c = r; g.src.push({ n: 'ipwho.is', o: 2, city: [ccName(r.country_code), r.city].filter(x => x && x !== '-').join(' '), type: '', px: null }); },
    async () => { const r = await webJ(way, `https://proxycheck.io/v2/${encodeURIComponent(ip)}?vpn=3&asn=1&risk=1`), x = r[ip]; if (!x) throw 0; g.d = x; const t = String(x.type || ''); g.src.push({ n: 'proxycheck.io', o: 3, city: '', type: { Wireless: '移动网络', Residential: '家庭宽带', Business: '企业', Hosting: '机房', VPN: 'VPN', TOR: 'Tor' }[t] || t, px: yes(x.proxy) || yes(x.vpn), pr: +x.risk || 0 }); },
  ];
  await Promise.all(T.map(f => f().catch(e => { if (e?.kind === 'login') throw e; })));
  g.src.sort((a, b) => a.o - b.o);
  if (!g.cc) { g.cc = g.b?.countryCode || g.c?.country_code; g.city = g.b?.city || g.c?.city; g.state = g.b?.regionName; g.tz = g.b?.timezone || g.c?.timezone?.id; g.lat = g.b?.lat ?? g.c?.latitude; g.lon = g.b?.lon ?? g.c?.longitude; }
  if (!g.asn) { g.asn = +(/^AS(\d+)/.exec(g.b?.as || '')?.[1] || g.c?.connection?.asn || 0) || 0; g.org = g.b?.isp || g.c?.connection?.isp; }
  const vote = (...l) => { const v = l.filter(x => x !== undefined && x !== null); return v.length ? v.filter(Boolean).length : -1; }, A = g.a, B = g.b, P = g.d;
  g.mobile = vote(A?.is_mobile, B?.mobile, P && P.type === 'Wireless'); g.dc = vote(A?.is_datacenter, B?.hosting, P && P.type === 'Hosting'); g.vpn = vote(A?.is_vpn, P && P.vpn !== undefined ? yes(P.vpn) || P.type === 'VPN' : undefined); g.proxy = vote(A?.is_proxy, B?.proxy, P && yes(P.proxy)); g.tor = vote(A?.is_tor, P && P.type === 'TOR'); g.abuser = vote(A?.is_abuser); g.crawler = vote(A?.is_crawler && A.is_crawler !== 'false');
  g.type = g.mobile > 0 ? '移动网络' : g.dc > 0 ? '机房' : g.src.find(s => s.type)?.type || '-';
  const w = (n, one, two_) => n > 1 ? two_ : n > 0 ? one : 0;
  g.score = !g.src.length ? -1 : Math.max(0, Math.min(100, Math.round(98 - w(g.tor, 50, 60) - w(g.vpn, 18, 28) - w(g.proxy, 14, 26) - (g.mobile > 0 ? 0 : w(g.dc, 12, 18)) - w(g.abuser, 15, 15) - w(g.crawler, 6, 6) - Math.min(10, (g.src[0].risk || 0) * 200) - (P ? Math.min(20, (+P.risk || 0) * .2) : 0) - (g.a && g.b && g.a.location?.country_code !== g.b.countryCode ? 4 : 0))));
  g.word = g.score < 0 ? '未查询到' : g.score >= 75 ? '可信' : g.score >= 50 ? '一般' : g.score >= 25 ? '有风险' : '高危'; g.cls = g.score >= 75 ? 'ok' : g.score >= 50 ? 'warn' : 'bad';
  if (g.src.length) CK.geo[ip] = g; return g;
}
const place = g => g ? [ccName(g.cc), g.city].filter(x => x && x !== '-').join(' ') || '-' : '-';
const scoreCard = (g, sub) => card('可信分', g ? `<div>${num(g.score < 0 ? '--' : g.score, '/ 100')} <b class="${g.cls}">${g.word}</b></div><div class="gauge" style="margin:12px 0 5px" role="img" aria-label="${g.score} 分"><i style="width:${Math.max(0, g.score)}%;background:var(--${g.cls})"></i></div><div class="r sb xs dim"><span>0 高危</span><span>50</span><span>100 可信</span></div><div class="note" style="margin-top:10px">${g.src.length} 个来源综合得出，采用自有算法，仅供参考。</div>` : reading(), { sub });
const flagRow = (t, n, y = '是', x = '否') => kv(t, n < 0 ? '<span class="dim">未查询到</span>' : n ? `<b class="bad">${y}</b>` : `<span class="ok">${x}</span>`);

/* ------------------------------------------------------------ 我的 IP */
const SITES = [
  ['cn', '百度', 'https://www.baidu.com/'], ['cn', '微信', 'https://weixin.qq.com/'], ['cn', '抖音', 'https://www.douyin.com/'], ['cn', '哔哩哔哩', 'https://www.bilibili.com/'], ['cn', '淘宝', 'https://www.taobao.com/'], ['cn', '京东', 'https://www.jd.com/'], ['cn', '微博', 'https://weibo.com/'], ['cn', '知乎', 'https://www.zhihu.com/'], ['cn', '小红书', 'https://www.xiaohongshu.com/'], ['cn', '网易云音乐', 'https://music.163.com/'],
  ['ai', 'Claude', 'https://claude.ai/cdn-cgi/trace'], ['ai', 'Claude 接口', 'https://api.anthropic.com/'], ['ai', 'ChatGPT', 'https://chatgpt.com/cdn-cgi/trace'], ['ai', 'OpenAI 接口', 'https://api.openai.com/v1/models'], ['ai', 'Gemini', 'https://gemini.google.com/'], ['ai', 'Grok', 'https://grok.com/'], ['ai', 'Perplexity', 'https://www.perplexity.ai/'],
  ['intl', 'Google', 'https://www.google.com/generate_204'], ['intl', 'YouTube', 'https://www.youtube.com/generate_204'], ['intl', 'GitHub', 'https://github.com/'], ['intl', 'X', 'https://x.com/'], ['intl', 'Facebook', 'https://www.facebook.com/'], ['intl', 'Instagram', 'https://www.instagram.com/'], ['intl', 'WhatsApp', 'https://www.whatsapp.com/'], ['intl', 'Telegram', 'https://telegram.org/'], ['intl', 'TikTok', 'https://www.tiktok.com/'], ['intl', 'Netflix', 'https://www.netflix.com/'], ['intl', 'Disney+', 'https://www.disneyplus.com/'], ['intl', 'Spotify', 'https://open.spotify.com/'], ['intl', 'Reddit', 'https://www.reddit.com/'], ['intl', 'Wikipedia', 'https://www.wikipedia.org/'], ['intl', 'Discord', 'https://discord.com/'], ['intl', 'Steam', 'https://store.steampowered.com/'], ['intl', 'PlayStation', 'https://www.playstation.com/'], ['intl', 'Amazon', 'https://www.amazon.com/'], ['intl', 'Cloudflare', 'https://www.cloudflare.com/cdn-cgi/trace'],
  ['asia', 'Yahoo Japan', 'https://www.yahoo.co.jp/'], ['asia', 'Naver', 'https://www.naver.com/'], ['asia', 'LINE', 'https://line.me/'],
  ['eu', 'BBC', 'https://www.bbc.com/'], ['eu', 'Booking', 'https://www.booking.com/'], ['eu', 'Yandex', 'https://yandex.com/'],
];
const KN = { cn: '国内', ai: 'AI', intl: '国外', asia: '日本和韩国', eu: '欧洲', own: '自定义' };
const siteList = () => [...SITES, ...(X.prefs.sites || []).map(s => ['own', s.n, s.u])];
const batchRun = async (w, urls, onStep) => { await post('/admin/batch', { ways: w, urls }); for (;;) { await wait(900); const b = await get('/admin/batch'); onStep(b); if (!b.running) return b; } };
const batchOne = (key, w, l) => runCk(key, async () => { if (ing('reach') && ing('split')) throw new Fail('另一项测试尚未完成'); const from = Date.now() / 1000; await batchRun(w, l.map(s => s[2]), b => { CK[key] = b; CK[key].from = from; paint(); }); });
const openOk = x => !x.err && x.http > 0 && x.http < 500;
const checkIps = () => runCk('ips', async () => { const w = ways(); await pool(w, 4, async i => { CK.tr[i] = await trace(i); paint(); }); await post('/admin/ips', {}).catch(() => { }); await pool(w.filter(i => CK.tr[i]?.ok), 2, async i => { await lookIp(CK.tr[i].ip); paint(); }); await pool([0], 1, async () => { CK.cn = await domestic(); }); load.ips().catch(() => { }); });
const domestic = async () => { const r = await webJ(4, 'https://myip.ipip.net/json'); return { ip: r.data?.ip || '', loc: (r.data?.location || []).filter((x, i) => x && i < 3).join(' ') }; };
PART.myip = {
  need: ['ips', 'rp', 'px', 'dev'], every: 30000, open() { auto('ips', checkIps); },
  show() {
    const w = ways(), sp = CK.split, l = siteList().filter(s => ['cn', 'ai', 'intl', 'own'].includes(s[0])), f = X.v.sf || '', C = (i) => CK.tr[i]?.loc || lastIps()[i]?.loc;
    const res = l.map(s => { const x = sp?.list.find(q => q.u === s[2] && q.w === 4), i = x ? viaIdx(x.via) : -1, loc = i >= 0 ? C(i) : ''; let k = ''; if (x) k = x.via && /拒绝$/.test(x.via) ? 'no' : !openOk(x) ? 'down' : i < 0 || !loc ? '?' : s[0] === 'cn' ? loc === 'CN' ? 'ok' : 'odd' : s[0] === 'own' ? 'ok' : loc === 'CN' ? 'odd' : 'ok'; return { s, x, i, loc, k }; });
    const n = k => res.filter(r => !k || r.k === k).length, ok = n('ok'), tested = res.filter(r => r.x).length;
    return page('我的 IP', '各出口的地址，各网站的出口', hideBtn() + btn('ipsgo', ing('ips') ? '正在测试' : '重新检测', { ic: 'refresh', off: ing('ips') }),
      parts('myip', [['ip', '出口地址', `${card('各出口的公网地址', table(['出口', 'IPv4', '地区', '运营商', '类型', { t: '可信分', n: 1 }, { t: '所在机房', n: 1 }], w.map(i => { const t = CK.tr[i], g = t && CK.geo[t.ip]; return [ex(i), t ? t.ok ? ipHtml(t.ip) : `<span class="bad">${esc(t.why || '无法判断')}</span>` : '<span class="dim">…</span>', esc(g ? place(g) : t?.ok ? ccName(t.loc) : '-'), opOrg(g?.org), esc(g?.type || '-'), g && g.score >= 0 ? `<b class="${g.cls}">${g.score}</b>` : '-', t?.ok ? colo(t.colo) : '-']; }), { min: 760, none: '暂无已连接的出口' }), { sub: `外部网站识别的地址${atOf('ips') ? '。' + atOf('ips') : ''}` })}
      <div class="g g2">${card('不同网站识别的地址不同', kvs(kv('国内网站识别为', CK.cn?.ip ? ipHtml(CK.cn.ip) : '<span class="dim">-</span>', esc(CK.cn?.loc || '')), ...w.map(i => kv(`经${EXN[i]} 出口的网站识别为`, CK.tr[i]?.ok ? ipHtml(CK.tr[i].ip) : '-', esc(roleOf(i) || '')))), { sub: '由分流产生，属正常现象' })}
      ${card('地址变更次数', table(['时间', '出口', 'IP', '地区'], [...(X.ips?.list || [])].reverse().map(x => [when(x.t), ex(x.way), ipHtml(x.ip), esc(ccName(x.loc))]), { min: 420 }), { sub: '每天检查，变更时记录', r: btn('ipsclr', '清除', { cls: 's' }) })}</div>`], ['split', '网站分流测试', `${card('网站分流测试', (sp ? `<div class="r wrap" style="margin-bottom:12px">${seg('v:sf', [['', `全部 ${res.length}`], ['cn', '国内'], ['intl', '国外'], ['ai', 'AI'], ['bad', `选择 ${res.filter(r => r.x && r.k !== 'ok').length}`]], f)}${ing('split') ? `<span class="dim sm">${sp.done} / ${sp.total}</span>` : ''}</div>` : '') + (sp ? table(['网站', '实际出口', '识别的 IP', '地区', '命中规则', '结果'], res.filter(r => !f || (f === 'bad' ? r.x && r.k !== 'ok' : r.s[0] === f)).map(r => [`<b>${esc(r.s[1])}</b><span class="sub">${esc(new URL(r.s[2]).host)}</span>`, !r.x ? '…' : r.i >= 0 ? ex(r.i) : X.rp?.on ? '<span class="dim">检测失败</span>' : '按当前线路', r.i >= 0 && (CK.tr[r.i]?.ip || lastIps()[r.i]?.ip) ? ipHtml(CK.tr[r.i]?.ip || lastIps()[r.i].ip) : '-', esc(ccName(r.loc)), `<span class="sm">${esc(r.x?.rule || '-')}</span>`, !r.x ? '' : { ok: tag('正常', 'ok'), odd: tag('与预期不符', 'warn'), down: tag('无法打开：' + (r.x.why || r.x.http), 'bad'), no: tag('被规则拒绝'), '?': tag('检测失败') }[r.k]]), { min: 760 }) : `<div class="note">由设备访问 ${l.length} 个网站，显示出口和命中的规则。</div>`) + (sp ? '<div class="note">国内网站应使用国内地址，国外和 AI 应使用境外地址，否则标为“与预期不符”。自行设置的可忽略。</div>' : ''), { sub: X.rp?.on ? `${tested ? `${ok} / ${tested} 正常。` : ''}逐个访问，并与规则对照` : '未按目的地分流，无规则信息', r: btn('splitgo', sp ? '重新测试' : '开始测试', { cls: 's', off: ing('split') }) })}`]]));
  }
};
Object.assign(DO, {
  ipsgo: checkIps, async ipsclr() { if (await sure('清除出口历史', '清除后无法查看历史地址。', '清除', true)) job('正在清除', () => post('/admin/ips', { clear: true }).then(load.ips), '已清除'); },
  splitgo: () => batchOne('split', [4], siteList().filter(s => ['cn', 'ai', 'intl', 'own'].includes(s[0]))),
});

/* ------------------------------------------------------------ Claude 和 ChatGPT */
const BOTS = {
  claude: { t: 'Claude', host: 'claude.ai', l: [['claude.ai', '网页和 App', 'https://claude.ai/login'], ['api.anthropic.com', 'Claude Code 和 API', 'https://api.anthropic.com/v1/models', 1], ['www.anthropic.com', '官网', 'https://www.anthropic.com/']], st: 'https://status.claude.com', cli: 'Claude Code', clih: 'api.anthropic.com' },
  gpt: { t: 'ChatGPT', host: 'chatgpt.com', l: [['chatgpt.com', '网页和登录', 'https://chatgpt.com/'], ['api.openai.com', 'Codex 和 API', 'https://api.openai.com/v1/models', 1], ['openai.com', '官网', 'https://openai.com/']], st: 'https://status.openai.com', cli: 'Codex', clih: 'api.openai.com' },
};
const reachWord = r => { const b = low(r.body).slice(0, 60000), reg = /unsupported_country|not available in your (country|region)|unavailable-in-region|unsupported.{0,20}(country|region|location)|request not allowed/.test(b); return r.err ? ['bad', '无法连接，' + r.why] : reg ? ['bad', '此地区不支持'] : r.http === 403 && /just a moment|challenge|cf-chl/.test(b) ? ['ok', '可连接，需先完成真人验证'] : r.http >= 500 ? ['warn', '对方服务器错误 ' + r.http] : r.http === 403 ? ['warn', '被拒绝 403'] : ['ok', '可用']; };
const botRun = k => runCk('bot_' + k, async () => {
  const b = BOTS[k], w = X.v['bw_' + k] ?? '4', o = { w, t: null, r: [] }; CK['b_' + k] = o;
  await Promise.all([
    (async () => { o.t = await trace(+w, b.host); o.via = +w === 4 ? viaIdx(o.t.via) : +w; if (o.t.ok) { if (o.via < 0) o.via = [0, 1, 2, 3].find(i => (CK.tr[i]?.ip || lastIps()[i]?.ip) === o.t.ip) ?? -1; paint(); o.g = await lookIp(o.t.ip); } paint(); })(),
    ...b.l.map(async (x, i) => { const r = await web(+w, x[2]); o.r[i] = { ms: r.first, w: reachWord(r), via: r.via, rule: r.rule }; paint(); }),
    (async () => { o.cf = await trace(+w); paint(); })(), (async () => { o.cn = await domestic(); paint(); })(),
    (async () => { o.st = await stOne(b.st); paint(); })(),
  ].map(p => p.catch(e => { if (e.kind === 'login') throw e; })));
});
const tzOff = z => { try { const p = new Intl.DateTimeFormat('en-US', { timeZone: z, timeZoneName: 'longOffset' }).formatToParts(new Date()); return p.find(x => x.type === 'timeZoneName').value; } catch (e) { return ''; } };
const uaName = () => { const u = navigator.userAgent; return `${/iPhone|iPad/.test(u) ? 'iPhone 或 iPad' : /Mac/.test(u) ? 'macOS' : /Windows/.test(u) ? 'Windows' : /Android/.test(u) ? 'Android' : 'Linux'}，${/Edg\//.test(u) ? 'Edge' : /Firefox/.test(u) ? 'Firefox' : /Chrome/.test(u) ? 'Chrome' : 'Safari'}`; };
const botPage = k => ({
  need: ['ips', 'rp', 'px', 'dev'], every: 30000, open() { auto('bot_' + k, () => botRun(k)); }, pick(q) { if (q === 'bw_' + k) botRun(k); },
  show() {
    const b = BOTS[k], o = CK['b_' + k] || { r: [] }, w = X.v['bw_' + k] ?? '4', g = o.g, busy_ = ing('bot_' + k), ch = (X.ips?.list || []).filter(x => x.way === o.via), last = ch[ch.length - 1], cr = o.via >= 0 ? o.via : -1, gr = X.rp?.on ? X.rp.groups.find(q => /AI/i.test(q.name)) : null;
    const api = o.r[1]?.w, sup = !api ? null : /不支持/.test(api[1] + (o.r[0]?.w[1] || '')) ? 0 : api[0] === 'ok' ? 1 : null, tz = Intl.DateTimeFormat().resolvedOptions().timeZone, tzOk = g?.tz ? tzOff(tz) === tzOff(g.tz) : null, lang = navigator.language || '';
    return page(b.t + ' 检测', `${b.t} 识别的地址与可用性`, hideBtn() + btn('botgo:' + k, busy_ ? '正在测试' : '重新检测', { ic: 'refresh', off: busy_ }),
      `<div class="r wrap"><span class="dim">测试出口</span>${seg('v:bw_' + k, [['4', '跟随分流'], ...ways().map(i => [i, EXN[i]])], w)}${o.via >= 0 && +w === 4 ? `<span class="dim sm">${b.t} 使用${EXN[o.via]}</span>` : ''}</div>
      ${parts('bot', [['sum', '概况', `<div class="g g35"><div class="col">${o.t && !o.t.ok ? card('可信分', blank('warn', '检测失败', esc(o.t.why || '对方未返回结果'))) : scoreCard(g, g ? `${ipHtml(g.ip)}` : '')}
      ${card(b.t + ' 地区支持', `<div class="r">${sup === null ? busy_ ? '<span class="dim">正在查询</span>' : '<b>检测失败</b>' : sup ? `<b class="ok">支持，${esc(ccName(o.t?.loc))}</b>` : `<b class="bad">不支持，${esc(ccName(o.t?.loc))}</b>`}</div><div class="note">直接请求 ${esc(b.clih)}，根据响应判断此地址是否可用。</div>`)}</div>
      ${card('三类地址说明', table(['识别方', '识别的 IP', '地区', '出口'], [['国内网站', o.cn?.ip, o.cn?.loc, null], ['Cloudflare', o.cf?.ip, ccName(o.cf?.loc), o.cf?.via], [b.t, o.t?.ip, ccName(o.t?.loc), o.t?.via]].map(x => [`<b>${esc(x[0])}</b>`, x[1] ? ipHtml(x[1]) : '<span class="dim">…</span>', esc(x[2] || '-'), x[3] ? viaHtml(x[3]) : ipOwner(x[1]) >= 0 ? ex(ipOwner(x[1])) : '-']), { min: 440 }) + kv('此出口的地址变更', last ? Date.now() / 1000 - last.t > 86400 ? `${long(Date.now() / 1000 - last.t)}无变更` : `${when(last.t)} 变更` : '暂无记录', '地址保持不变，账号安全性最高'))}</div>
      ${card('可用性', b.l.map((x, i) => { const r = o.r[i]; return kv(`<b>${x[0]}</b>`, r ? `${r.w[0] === 'ok' ? tag('可用', 'ok') : tag(r.w[0] === 'warn' ? '不确定' : '不可用', r.w[0])}` : '<span class="dim">…</span>', `${x[1]}${r ? `，${r.ms > 0 ? r.ms + ' ms' : ''}${r.w[1] !== '可用' ? (r.ms > 0 ? '，' : '') + esc(r.w[1]) : ''}` : ''}`); }).join('') + '<div class="note">服务器多位于美国，从亚洲访问延迟数百毫秒属正常。</div>')}`], ['ip', '出口详情', `<div class="g g2">${card('出口属性', kvs(kv('地区', esc(g ? [ccName(g.cc), g.state].filter(x => x && x !== '-').join('，') : '-')), kv('城市', esc(g?.city || '-')), kv('类型', esc(g?.type || '-')), kv('ASN', g?.asn ? 'AS' + g.asn : '-'), kv('运营商', opOrg(g?.org)), kv('Cloudflare 机房', colo(o.t?.colo))))}
      ${card('安全检查', g ? kvs(flagRow('VPN', g.vpn), flagRow('代理', g.proxy), flagRow('Tor', g.tor), flagRow('机房地址', g.mobile > 0 ? 0 : g.dc), flagRow('爬虫、机器人', g.crawler), flagRow('滥用记录', g.abuser, '有', '无')) : reading(), { r: g ? lnk('scoreip:' + g.ip.replace(/:/g, '_'), '各数据源结果') : '' })}</div>`], ['pc', '此电脑', `<div class="g g2">${card('此电脑暴露的信息', table(['项目', '读取值', '与出口是否匹配'], [['时区', esc(tz), tzOk === null ? '-' : tzOk ? tag('一致', 'ok') : tag(`出口为 ${g.tz}`, 'warn')], ['语言', esc(lang), !g ? '-' : /^zh/i.test(lang) && !/^(CN|HK|TW|MO|SG)$/.test(g.cc || '') ? tag('非当地语言', 'warn') : tag('常见', 'ok')], ['系统和浏览器', esc(uaName()), '-'], ['屏幕', `${screen.width} × ${screen.height}`, '-']], { min: 380 }) + '<div class="note">网页可读取以上信息，不会上传。时区不一致不代表存在问题。</div>')}
      ${card('暴露风险', kvs(kv('DNS', leakWord(), 'DNS 服务器位置'), kv('WebRTC / UDP', rtcWord(), 'WebRTC 通道'), kv('IPv6', '已关闭', '指定 SIM 卡的设备仅使用 IPv4'), kv(`${b.cli}`, o.r[1]?.via ? viaHtml(o.r[1].via) : '-', o.r[1]?.rule ? `${b.clih} 匹配 ${esc(o.r[1].rule)}` : ''), gr ? kv('AI 出口断线时', gr.stop ? '停用，不切换出口' : '<span class="warn">切换到其他出口</span>', '切换出口后账号将识别到新地址') : '', kv('官方服务状态', o.st ? tag(o.st.w, o.st.c) : '-')) + `<div class="acts" style="margin-top:14px">${btn('go:leak', '检测 DNS', { cls: 's', free: 1 })}${btn('go:webrtc', '检测 WebRTC', { cls: 's', free: 1 })}</div>`)}</div>`], ['old', '出口历史', card('出口历史', table(['时间', '出口', 'IP', '地区', 'Cloudflare 机房'], [...ch].reverse().map(x => [when(x.t), ex(x.way), ipHtml(x.ip), esc(ccName(x.loc)), colo(x.colo)]), { min: 480 }), { sub: '保存在设备上，每天检查，变更时记录' })]])}`);
  }
});
PART.claude = botPage('claude'); PART.gpt = botPage('gpt');
DO.botgo = k => botRun(k);
DO.scoreip = ip => { X.v.sip = ip.replace(/_/g, ':'); open('score'); scoreRun(); }; DO.scoreip.free = 1;

/* ------------------------------------------------------------ IP 评分 */
const BL = [['zen.spamhaus.org', 'Spamhaus'], ['bl.spamcop.net', 'SpamCop'], ['b.barracudacentral.org', 'Barracuda'], ['dnsbl.dronebl.org', 'DroneBL'], ['psbl.surriel.com', 'PSBL'], ['dnsbl-1.uceprotect.net', 'UCEPROTECT 1'], ['all.s5h.net', 's5h'], ['bl.blocklist.de', 'blocklist.de'], ['spam.dnsbl.sorbs.net', 'SORBS'], ['ix.dnsbl.manitu.net', 'NiX Spam'], ['torexit.dan.me.uk', 'Tor 出口名单'], ['dnsbl.tornevall.org', 'Tornevall']];
const scoreRun = () => runCk('score', async () => {
  let q = (X.v.sip || '').trim(); if (!q) throw new Fail('请填写 IP');
  if (/^AS\d+$/i.test(q)) { X.v.wq = q.toUpperCase(); open('whois'); return whoisRun(); }
  if (/^[\d.]+\/\d+$/.test(q)) q = q.split('/')[0];
  if (!IPRE.test(q)) { const r = await post('/admin/dns', { name: q, type: 'A' }, 9000); q = r.a?.find(x => IPRE.test(x)); if (!q) throw new Fail('非有效 IP，且域名无法解析'); }
  X.v.sip = q; CK.sg = null; CK.bl = null; paint(); CK.sg = await lookIp(q); if (!CK.sg.src.length) throw new Fail('数据源均无响应，请稍后再试'); paint();
  if (!q.includes(':')) { const rv = q.split('.').reverse().join('.'), o = {}; CK.bl = o; await pool(BL, 5, async b => { const r = await post('/admin/dns', { name: `${rv}.${b[0]}`, type: 'A' }, 9000), a = r.a?.find(x => /^127\./.test(x)); o[b[0]] = r.ms < 0 ? -1 : a ? /^127\.255\.255\./.test(a) ? -1 : 1 : 0; paint(); }); }
});
PART.score = {
  need: ['ips', 'px', 'dev'], every: 60000, open() { auto('ips', checkIps); if (!X.v.sip) { const i = ways().find(k => lastIps()[k]); if (i !== undefined) { X.v.sip = lastIps()[i].ip; auto('score', () => scoreRun()); } } },
  show() {
    const g = CK.sg, bl = CK.bl || {}, hit = Object.values(bl).filter(x => x === 1).length, asked = Object.values(bl).filter(x => x >= 0).length, w = ways();
    return page('IP 评分', '查询任意 IP 的归属和风险', hideBtn() + btn('scoresave', '导出报告', { ic: 'save', off: !g }),
      `${card('', `<form data-s="scoreq" class="r wrap"><input type="text" name="q" data-keep value="${esc(X.v.sip || '')}" placeholder="IP、网址或 ASN" aria-label="IP、网址或 ASN" style="flex:1;min-width:200px"><button class="btn fill"${ing('score') ? ' disabled' : ''}>查询</button></form><div class="r wrap" style="margin-top:12px"><span class="dim sm">或直接查询当前出口</span>${w.filter(i => CK.tr[i]?.ip || lastIps()[i]).map(i => `<button type="button" class="btn s" data-a="scoreip:${esc((CK.tr[i]?.ip || lastIps()[i].ip).replace(/:/g, '_'))}">${EXN[i]}</button>`).join('')}</div>`)}
      ${!g ? card('', ing('score') ? '<div class="blank">正在查询</div>' : blank('score', '查询 IP', '同时查询四个公开 IP 数据库。')) : parts('score', [['ip', 'IP 详情', `<div class="g g3">${scoreCard(g, ipHtml(g.ip))}
      ${card('IP 类型', kvs(kv('类型', esc(g.type)), kv('原生或广播', g.asncc && g.cc ? low(g.asncc) === low(g.cc) ? '原生' : `广播，注册地${esc(ccName(g.asncc))}` : '-', '注册地与所在国家一致即为原生'), kv('地区', esc(place(g))), kv('坐标', g.lat != null ? `${(+g.lat).toFixed(1)}, ${(+g.lon).toFixed(1)}` : '-'), kv('时区', esc(g.tz || '-'))))}
      ${card('归属', kvs(kv('ASN', g.asn ? 'AS' + g.asn : '-'), kv('组织', opOrg(g.org, 1)), kv('网段', `<span class="mono">${esc(X.v.hide ? '••••' : g.net || '-')}</span>`), kv('反向域名', `<span class="mono" style="overflow-wrap:anywhere">${esc(X.v.hide && g.rev ? '••••' : g.rev || '无')}</span>`), kv('滥用投诉', esc(g.abuse || '-'))), { r: lnk('towhois:' + g.ip.replace(/:/g, '_'), '查看 Whois') })}</div>`], ['src', '来源与风险', `<div class="g g53">${card('各数据源结果', table(['来源', '地区', '类型', '代理或 VPN', '风险'], g.src.map(s => [`<b>${s.n}</b>`, esc(s.city || '-'), esc(s.type || '-'), s.px === null ? '-' : s.px ? tag('是', 'bad') : tag('否', 'ok'), s.pr != null ? s.pr + ' / 100' : s.riskT ? esc({ 'Very Low': '很低', Low: '低', Elevated: '偏高', High: '高', 'Very High': '很高' }[s.riskT] || s.riskT) : '-']), { min: 480 }) + `<div class="note">各数据源结果可能不一致，以多数为准。${g.src.length < 4 ? `本次有 ${4 - g.src.length} 个未响应。` : ''}</div>`)}
      ${card('风险', kvs(flagRow('公开代理', g.proxy), flagRow('VPN 出口', g.vpn), flagRow('Tor 出口', g.tor), flagRow('机房或云服务器', g.mobile > 0 ? 0 : g.dc), flagRow('滥用记录', g.abuser, '有', '无'), flagRow('爬虫', g.crawler)))}</div>`], ['bl', '黑名单与对比', `<div class="g g53">${card('黑名单', g.ip.includes(':') ? '<div class="note">以上名单仅收录 IPv4。</div>' : `<div class="chips">${BL.map(b => { const v = bl[b[0]]; return `<span class="tag ${v === 1 ? 'bad' : v === 0 ? 'ok' : ''}">${v === 1 ? ic('warn', 13) : v === 0 ? ic('check', 13) : ''}${esc(b[1])}${v === -1 ? ' 无响应' : v === undefined ? ' …' : ''}</span>`; }).join('')}</div><div class="note" style="margin-top:12px">移动网络和家庭宽带常被邮件黑名单整段收录，不影响上网。</div>`, { sub: asked ? `${asked} 份名单中 ${hit} 份收录此 IP` : '' })}
      ${card('出口对比', w.map(i => { const q = CK.geo[CK.tr[i]?.ip]; return kv(ex(i), q && q.score >= 0 ? `<b class="${q.cls}">${q.score}</b>` : '-') + bar(q ? q.score : 0, i); }).join('') + `<div class="acts" style="margin-top:14px">${btn('pingip:' + g.ip.replace(/:/g, '_'), '全球 Ping 此地址', { cls: 's', free: 1 })}</div>`)}</div>`]])}`);
  }
};
Object.assign(DO, {
  scoreq() { X.v.sip = X.form.q; scoreRun(); }, towhois(ip) { X.v.wq = ip.replace(/_/g, ':'); open('whois'); whoisRun(); }, pingip(ip) { X.v.pq = ip.replace(/_/g, ':'); open('ping'); },
  scoresave() { const g = CK.sg; save(`ip-${g.ip.replace(/:/g, '_')}.json`, JSON.stringify({ ip: g.ip, score: g.score, word: g.word, type: g.type, country: g.cc, city: g.city, asn: g.asn, org: g.org, network: g.net, reverse: g.rev, abuse: g.abuse, sources: g.src, blacklists: CK.bl, at: new Date(g.at * 1000).toISOString() }, null, 2), 'application/json'); },
});

/* ------------------------------------------------------------ 网络连通 */
const spd = ms => ms < 400 ? 'ok' : ms < 900 ? '' : 'warn';
PART.reach = {
  need: ['rp', 'px', 'dev'], every: 60000,
  show() {
    const b = CK.reach, l = siteList(), w = b ? [...new Set(b.list.map(x => x.w))].sort() : ways(), f = X.v.rf || '', at = {}; for (const x of b?.list || []) (at[x.u] ||= {})[x.w] = x;
    const slow = s => Object.values(at[s[2]] || {}).some(x => openOk(x) && x.first >= 900), dead = s => Object.values(at[s[2]] || {}).some(x => !openOk(x)), show = l.filter(s => !f || (f === 'slow' ? slow(s) : dead(s))), kinds = Object.keys(KN).filter(k => show.some(s => s[0] === k));
    const tip = []; if (b && !b.running) for (const s of l) { const r = w.map(i => [i, at[s[2]]?.[i]]).filter(x => x[1] && openOk(x[1])).sort((a, c) => a[1].first - c[1].first), sp = CK.split?.list.find(x => x.u === s[2]), cur = sp ? viaIdx(sp.via) : -1, c = r.find(x => x[0] === cur); if (c && r[0][0] !== cur && c[1].first - r[0][1].first > 300) tip.push(`${s[1]} 使用${EXN[cur]}需 ${c[1].first} ms，经${EXN[r[0][0]]}仅需 ${r[0][1].first} ms`); }
    return page('网络连通', '从各出口分别测试同一组网站', (atOf('reach') ? `<span class="dim sm">${atOf('reach')}</span>` : '') + (ing('reach') ? btn('batchstop', '停止', { free: 1 }) : btn('reachgo', b ? '重新检测' : '开始测试', { ic: 'refresh', cls: b ? '' : 'fill' })),
      !b ? card('', blank('link', `测试 ${l.length} 个网站`, `每个网站从 ${ways().length || '每'} 个出口各访问一次，约 1 分钟。`, btn('reachgo', '开始测试', { cls: 'fill' }))) :
        `<div class="g g4 same">${w.map(i => { const r = b.list.filter(x => x.w === i), k = r.filter(openOk), m = mid(k.map(x => x.first)); return `<section class="card">${ex(i)}<div style="margin:6px 0 2px">${num(k.length, `/ ${r.length} 可打开`, 'm')}</div><div class="dim sm">${m ? `中位数 ${m} ms` : ''}</div></section>`; }).join('')}</div>${b.running ? bar(b.done * 100 / b.total) : ''}
        <div class="r wrap">${seg('v:rf', [['', `全部 ${l.length}`], ['slow', '仅显示较慢'], ['bad', '仅显示无法打开']], f)}<span class="dim sm">单位 ms，400 以内为快，900 以上为慢</span></div>
        ${kinds.length ? parts('reach', kinds.map(k => [k, KN[k], card(KN[k], table(['网站', ...w.map(i => ({ t: EXN[i], n: 1 })), ...(k === 'own' ? [''] : [])], show.filter(s => s[0] === k).map(s => [`<b>${esc(s[1])}</b>`, ...w.map(i => { const x = at[s[2]]?.[i]; return !x ? '<span class="dim">…</span>' : openOk(x) ? `<span class="${spd(x.first)}">${x.first}</span>` : `<span class="bad" title="${esc(x.why || x.http)}">不可用</span>`; }), ...(k === 'own' ? [lnk('sitedel:' + s[1], '删除', 'bad')] : [])]), { min: 440, unit: '个' }))])) : card('', '<div class="blank">没有符合条件的网站</div>')}
        ${tip.length ? card('可优化的线路', paged('tip', tip.map(t => kv(esc(t), go('split', '前往分流'))), { size: 5 }) + '<div class="note">AI 出口建议保持不变，延迟略高也优于更换地址。</div>') : ''}`
        ) + card('自定义网站', (X.prefs.sites || []).length ? `<div class="chips">${X.prefs.sites.map(s => tag(s.n)).join('')}</div>` : '<div class="note">添加常用网站，与“我的出口”一并测试。</div>', { r: btn('siteadd', '添加网站', { cls: 's', ic: 'plus' }) });
  }
};
Object.assign(DO, {
  reachgo: () => { const w = ways(); if (!w.length) return toast('暂无已连接的出口'); batchOne('reach', w, siteList()); }, batchstop: () => post('/admin/batch', { stop: true }).catch(() => { }),
  async siteadd() { const r = await sheet({ title: '添加网站', fields: [{ k: 'n', label: '名称', max: 20 }, { k: 'u', label: '网址', hint: 'example.com' }], yes: '添加', check: v => { if (!v.n.trim()) return '请填写名称'; try { const u = new URL(/^https?:/.test(v.u) ? v.u : 'https://' + v.u); return u.hostname.includes('.') ? '' : '网址无效'; } catch (e) { return '网址无效'; } } }); if (!r) return; const u = new URL(/^https?:/.test(r.u) ? r.u : 'https://' + r.u).href; if (siteList().some(s => s[2] === u)) return toast('此网站已存在'); if ((X.prefs.sites || []).length >= 30) return toast('最多添加 30 个'); job('正在保存', () => savePrefs({ sites: [...(X.prefs.sites || []), { n: r.n.trim().replace(/:/g, '：'), u }] }), '已添加，下次一并测试'); },
  sitedel: n => job('正在保存', () => savePrefs({ sites: X.prefs.sites.filter(s => s.n !== n) }), '已删除'),
});

/* ------------------------------------------------------------ DNS 泄露 */
const DNSS = [['Cloudflare', '1.1.1.1', 'cloudflare-dns.com/dns-query'], ['Google', '8.8.8.8', 'dns.google/dns-query'], ['Quad9', '9.9.9.9', 'dns.quad9.net/dns-query'], ['AdGuard', '94.140.14.14', 'dns.adguard-dns.com/dns-query'], ['阿里', '223.5.5.5', 'dns.alidns.com/dns-query'], ['腾讯', '119.29.29.29', 'doh.pub/dns-query']];
const leakBad = () => { const l = CK.leak?.dns || [], f = CK.leak?.ip?.country; return f && f !== 'CN' ? l.filter(d => d.country === 'CN') : []; };
const leakWord = () => !CK.leak ? '<span class="dim">未检测</span>' : !CK.leak.dns.length ? tag('检测失败') : leakBad().length ? tag('存在泄露', 'bad') : tag('无泄露', 'ok');
const leakRun = () => runCk('leak', async () => {
  const id = ((await web(4, 'https://bash.ws/id')).body || '').trim(); if (!/^\w{4,40}$/.test(id)) throw new Fail('检测网站无响应，请稍后再试');
  const hit = i => new Promise(r => { const g = new Image(); g.onload = g.onerror = r; setTimeout(r, 5000); g.src = `https://${i}.${id}.bash.ws/x.png?${Math.random()}`; });
  await Promise.all(Array.from({ length: 10 }, (_, i) => hit(i + 1))); await wait(800);
  const r = await webJ(4, `https://bash.ws/dnsleak/test/${id}?json`); CK.leak = { dns: r.filter(x => x.type === 'dns'), ip: r.find(x => x.type === 'ip') };
});
const dnsRun = () => runCk('dnss', async () => { const way = +(X.v.dw ?? 0), o = {}; CK.dnss = { way, r: o }; const at = async (k, f) => { try { o[k] = await f(); } catch (e) { if (e.kind === 'login') throw e; o[k] = -1; } paint(); }; await pool(DNSS, 3, async s => { await at(s[0] + 'u', async () => (await post('/admin/dns', { name: 'www.apple.com', type: 'A', at: s[1], ...(way < 3 ? { line: way } : {}) }, 9000)).ms); await at(s[0] + 'h', async () => { const r = await web(way, `https://${s[2]}?dns=AAABAAABAAAAAAAAA3d3dwVhcHBsZQNjb20AAAEAAQ`, { accept: 'application/dns-message', secs: 6 }); return r.http === 200 ? r.first : -1; }); }); });
PART.leak = {
  need: ['care', 'rp', 'own', 'dev', 'dns'], every: 30000,
  show() {
    const l = CK.leak, bad = leakBad(), d = CK.dnss, asked = new Set((X.dns?.asked || []).map(q => q.ip)), c = S.clients?.list || [], b = X.care?.block, doh = X.own?.block.filter(x => DOHS.includes(x)) || [], ms = v => v === undefined ? '-' : v < 0 ? '<span class="bad">不可用</span>' : v + ' ms';
    return page('DNS 泄露', '检测 DNS 查询是否泄露', btn('leakall', ing('leak') ? '正在测试' : l ? '重新检测' : '开始测试', { ic: 'refresh', cls: l ? '' : 'fill', off: ing('leak') }),
      parts('leak', [['dns', '检测', `${!l ? card('', blank('drop', ing('leak') ? '正在检测，约 10 秒' : '使用此电脑检测', '浏览器将访问 10 个新网址，以识别实际查询的 DNS 服务器。由 bash.ws 提供。')) : card(`<span class="${!l.dns.length ? '' : bad.length ? 'bad' : 'ok'}">${!l.dns.length ? '检测失败' : bad.length ? '存在泄露' : '无泄露'}</span>`, `<div class="note" style="margin-bottom:12px">${!l.dns.length ? '未收到查询，可能被浏览器拦截。' : bad.length ? '国外网址经国内服务器解析，运营商可获知查询内容。' : '国外网址未经国内服务器解析。'}</div>` + table(['DNS 服务器', '地区', '服务商', '结果'], l.dns.map(x => [ipHtml(x.ip), esc(ccName(x.country)), opOrg(x.asn), bad.includes(x) ? tag('国内服务器', 'bad') : tag('正常', 'ok')]), { min: 460, none: '未收到' }) + `<div class="note">检测网站识别到此电脑的地址为 ${ipHtml(l.ip?.ip)}，${esc(ccName(l.ip?.country))}。</div>`, { sub: '实际解析网址的服务器。' + atOf('leak') })}
      <div class="g g2">${card('绕过 DNS 的局域网设备', b?.on ? table(['设备', '使用的 DNS', '结果'], c.filter(x => x.ip).map(x => [`<b>${esc(x.name || x.ip)}</b>`, asked.has(x.ip) ? 'TopFlow' : '<span class="dim">近期无查询</span>', asked.has(x.ip) ? tag('未绕过', 'ok') : tag('不确定')]), { none: '暂无已连接设备' }) + '<div class="note">最近 200 次查询中出现的设备，正在使用 TopFlow 的 DNS。未出现的设备可能未上网，或启用了加密 DNS。</div>' : '<div class="note">打开广告拦截后可查看。</div>', { r: b?.on ? '' : go('block', '前往打开') })}
      ${card('防护措施', kvs(kv('接管 DNS 请求', b?.on || X.rp?.on || X.px?.on ? tag('已打开', 'ok') : tag('已关闭'), '固定使用 8.8.8.8 的请求也会被接管，随分流或拦截启用'), swr('dohblock', '拦截加密 DNS', b?.on ? `将 ${DOHS.length} 个常见加密 DNS 网址加入拦截名单` : '需先打开广告拦截', doh.length === DOHS.length, !b?.on), kv('按网站分配 DNS', X.rp?.on ? tag('已打开', 'ok') : tag('已关闭'), 'DNS 查询与流量使用同一出口')))}</div>`], ['srv', '服务器测试', card('DNS 服务器测试', table(['服务商', '普通', '加密', { t: '普通', n: 1 }, { t: '加密', n: 1 }], DNSS.map(s => [`<b>${s[0]}</b>`, `<span class="mono">${s[1]}</span>`, `<span class="mono">${s[2]}</span>`, ms(d?.r[s[0] + 'u']), ms(d?.r[s[0] + 'h'])]), { min: 560 }), { sub: '加密 DNS 延迟略高属正常', r: `<div class="r">${pickl('vset:dw', ways().map(i => [i, EXN[i]]), X.v.dw ?? ways()[0], '测试出口')}${btn('dnssgo', '开始测试', { cls: 's', off: ing('dnss') })}</div>` })], ['fix', '处理方法', card('泄露处理方法', [['确认存在泄露的设备', '通常由手机或浏览器启用加密 DNS 引起'], ['打开“拦截加密 DNS”', '仍有泄露时，关闭手机的“私人 DNS”和浏览器的“安全 DNS”'], ['清除 DNS 缓存', '重新连接无线局域网即可'], ['重新检测', '']].map((x, i) => `<div class="step"><span>${i + 1}</span><div><b>${x[0]}</b><span class="sub">${x[1]}</span></div></div>`).join(''))]]));
  }
};
const DOHS = ['dns.google', 'cloudflare-dns.com', 'mozilla.cloudflare-dns.com', 'chrome.cloudflare-dns.com', 'one.one.one.one', 'dns.quad9.net', 'dns.adguard-dns.com', 'doh.opendns.com', 'dns.nextdns.io', 'doh.pub', 'dns.alidns.com', 'doh.360.cn'];
Object.assign(DO, {
  dnssgo: dnsRun,
  dohblock: () => job('正在保存', async () => { await load.own(); const on = DOHS.every(x => X.own.block.includes(x)), rest = X.own.block.filter(x => !DOHS.includes(x)); await post('/admin/own', { block: on ? rest : [...rest, ...DOHS], allow: X.own.allow }, 30000); await load.own(); }, '已保存'),
});

/* ------------------------------------------------------------ WebRTC */
const STUN = [['Google', 'stun.l.google.com:19302'], ['Cloudflare', 'stun.cloudflare.com:3478'], ['Twilio', 'global.stun.twilio.com:3478'], ['小米', 'stun.miwifi.com:3478', 1], ['腾讯', 'stun.qq.com:3478', 1]];
const stun = host => new Promise(done => {
  let pc; const out = [], end = () => { try { pc.close(); } catch (e) { /* 已关 */ } done(out); };
  try { pc = new RTCPeerConnection({ iceServers: [{ urls: 'stun:' + host }] }); } catch (e) { return done(null); }
  pc.onicecandidate = e => { if (!e.candidate) return end(); const p = e.candidate.candidate.split(' '); if (p[4]) out.push({ ip: p[4], t: p[7] }); if (p[7] === 'srflx') setTimeout(end, 200); };
  pc.createDataChannel('x'); pc.createOffer().then(o => pc.setLocalDescription(o)).catch(end); setTimeout(end, 6000);
});
const ipOwner = ip => [0, 1, 2, 3].find(i => (CK.tr[i]?.ip || lastIps()[i]?.ip) === ip) ?? -1;
const rtcRows = () => (CK.rtc || []).map(x => { const s = x.l?.find(c => c.t === 'srflx'), i = s ? ipOwner(s.ip) : -1, loc = s && (i >= 0 ? CK.tr[i]?.loc || lastIps()[i]?.loc : CK.geo[s.ip]?.cc); return { ...x, ip: s?.ip, i, loc, k: x.l === null ? 'no' : !s ? 'none' : x.cn ? 'ok' : loc === 'CN' ? 'bad' : loc ? 'ok' : '?' }; });
const rtcWord = () => !CK.rtc ? '<span class="dim">未检测</span>' : rtcRows().some(r => r.k === 'bad') ? tag('存在泄露', 'bad') : tag('无泄露', 'ok');
const rtcRun = () => runCk('rtc', async () => { if (typeof RTCPeerConnection === 'undefined') { CK.rtc = STUN.map(s => ({ n: s[0], cn: s[2], l: null })); return; } CK.rtc = await Promise.all(STUN.map(async s => ({ n: s[0], h: s[1], cn: s[2], l: await stun(s[1]) }))); paint(); const u = [...new Set(CK.rtc.map(x => x.l?.find(c => c.t === 'srflx')?.ip).filter(Boolean))].filter(ip => ipOwner(ip) < 0); await pool(u, 2, async ip => { await lookIp(ip); }); });
PART.webrtc = {
  need: ['ips', 'rp', 'dev', 'px'], every: 60000, open() { auto('ips', checkIps); },
  show() {
    const r = rtcRows(), bad = r.filter(x => x.k === 'bad'), got = r.filter(x => x.ip), host = (CK.rtc || []).flatMap(x => x.l || []).filter(c => c.t === 'host'), v6 = r.some(x => x.ip?.includes(':')), off = r.length && r.every(x => x.k === 'no');
    return page('WebRTC', '检测视频通话所用通道是否绕过分流', hideBtn() + btn('leakall', ing('rtc') ? '正在测试' : CK.rtc ? '重新检测' : '开始测试', { ic: 'refresh', cls: CK.rtc ? '' : 'fill', off: ing('rtc') }),
      `${!CK.rtc ? card('', blank('video', ing('rtc') ? '正在测试' : '使用此电脑的浏览器检测', '向多个服务器各发送一个 UDP 包，查看对方识别的地址。')) : card(`<span class="${bad.length ? 'bad' : 'ok'}">${off ? '此浏览器已关闭 WebRTC' : bad.length ? '存在泄露' : got.length ? '无泄露' : '未暴露任何地址'}</span>`, `<div class="note" style="margin-bottom:12px">${bad.length ? '国外服务器识别到国内地址，UDP 未经分流。' : got.length ? '国外服务器未识别到国内地址。' : 'UDP 可能被拦截，视频通话将改用其他通道。'}</div>` + table(['STUN 服务器', '识别的地址', '地区', '出口', '结果'], r.map(x => [`<b>${x.n}</b>`, x.ip ? ipHtml(x.ip) : '<span class="dim">无响应</span>', esc(ccName(x.loc)), x.i >= 0 ? ex(x.i) : x.ip ? '非上述出口' : '-', { ok: tag(x.cn ? '国内服务器，正常' : '无泄露', 'ok'), bad: tag('存在泄露', 'bad'), none: tag('检测失败'), no: tag('已关闭'), '?': tag('检测失败') }[x.k]]), { min: 520 }), { sub: atOf('rtc') })}
      <div class="g g2">${card('检测项目', kvs(kv('UDP 是否经分流', !CK.rtc ? '-' : bad.length ? tag('无', 'bad') : got.length ? tag('有', 'ok') : '-'), kv('本机局域网地址是否暴露', !CK.rtc ? '-' : host.some(h => /^\d/.test(h.ip)) ? tag('已暴露', 'warn') : tag('无', 'ok'), '当前主流浏览器会替换为随机名称'), kv('IPv6 是否暴露', !CK.rtc ? '-' : v6 ? tag('已暴露', 'warn') : tag('无', 'ok'))))}
      ${card('结果说明', table(['识别的地址', '说明'], [['与规则中的出口一致', '无泄露'], ['国内服务器识别到国内 SIM 卡', '正常，国内流量使用该卡'], ['国外服务器识别到国内 SIM 卡', '泄露，UDP 未经分流'], ['无响应', 'UDP 被拦截，或服务器无法连接']]))}</div>
      ${card('在浏览器中关闭', table(['浏览器', '操作方法'], [['Safari', '默认不暴露，无需更改'], ['Chrome、Edge', '安装 uBlock Origin 等扩展，打开“防止 WebRTC 泄露本地 IP”'], ['Firefox', '地址栏打开 about:config，将 media.peerconnection.enabled 改为 false']]) + '<div class="note">关闭后，网页视频通话可能无法使用。</div>')}`);
  }
};
DO.leakall = () => { leakRun(); rtcRun(); };     /* 两样一起测，两边都看得到 */

/* ------------------------------------------------------------ Cloudflare */
const CFS = [['大型网站', '企业', 'www.cloudflare.com'], ['Claude', '企业', 'claude.ai'], ['ChatGPT', '企业', 'chatgpt.com'], ['Discord', '企业', 'discord.com'], ['1.1.1.1', '自有服务', 'one.one.one.one']];
const cfRun = () => runCk('cf', async () => { await pool(ways(), 4, async i => { CK.tr[i] = await trace(i); paint(); }); const w = +(X.v.cfw ?? ways()[0]); CK.cfs = { w, r: {} }; await pool(CFS, 3, async s => { CK.cfs.r[s[2]] = await trace(w, s[2]); paint(); }); await pool(ways().filter(i => CK.tr[i]?.ok), 2, async i => { await lookIp(CK.tr[i].ip); paint(); }); });
const h3 = v => v ? esc(String(v).toUpperCase()) : '-';
PART.cf = {
  need: ['ips', 'dev', 'px'], every: 60000, open() { auto('cf', () => cfRun()); }, pick(k) { if (k === 'cfw') cfRun(); },
  show() {
    const w = ways(), c = CK.cfs, t = CK.tr[c?.w];
    return page('Cloudflare', '各出口连接 Cloudflare 的地址和机房', hideBtn() + btn('cfgo', ing('cf') ? '正在测试' : '全部重新检测', { ic: 'refresh', off: ing('cf') }),
      parts('cf', [['colo', '机房', `${card('各出口到 Cloudflare', table(['出口', '识别的 IP', '所在机房', { t: '延迟', n: 1 }, 'TLS', 'WARP'], w.map(i => { const x = CK.tr[i]; return [ex(i), x ? x.ok ? ipHtml(x.ip) : `<span class="bad">${esc(x.why)}</span>` : '…', x?.ok ? colo(x.colo) : '-', x?.ok ? (i === 3 ? x.ms : x.connect) + ' ms' : '-', esc(x?.tls || '-'), x?.ok ? x.warp === 'off' ? '已关闭' : tag('已打开', 'warn') : '-']; }), { min: 620 }), { sub: '节点延迟为网页打开时间，数值偏大' })}
      <div class="g g53">${card('各网站使用的机房', table(['网站', '等级', '机房', { t: '首次响应', n: 1 }], CFS.map(s => { const x = c?.r[s[2]]; return [`<b>${s[0]}</b><span class="sub">${s[2]}</span>`, s[1], x ? x.ok ? colo(x.colo) : `<span class="dim">${esc(x.why || '未返回')}</span>` : '…', x?.ok ? x.ms + ' ms' : '-']; }), { min: 420 }), { r: pickl('v:cfw', w.map(i => [i, EXN[i]]), X.v.cfw ?? w[0] ?? 0, '测试出口') })}
      <div class="col">${card('本次连接', kvs(kv('TLS', esc(t?.tls || '-')), kv('HTTP', h3(t?.http)), kv('网站名称是否加密', t?.sni ? t.sni === 'plaintext' ? '否，明文' : '是' : '-'), kv('密钥交换', esc(t?.kex || '-')), kv('地区代码', esc(t?.loc || '-'))), { sub: '设备连接时使用的信息，非浏览器信息' })}
      ${card('到 Cloudflare 的速度', '<div class="note">测试到最近机房的网速与延迟，将消耗套餐流量。</div>', { r: go('speed', '前往测速') })}</div></div>`], ['bot', '人机验证', `${card('人机验证概率', table(['出口', { t: '风险', n: 1 }, '类型', '代理或 VPN', 'Tor', '滥用'], w.map(i => { const g = CK.geo[CK.tr[i]?.ip], q = n => n < 0 ? '-' : n ? tag('是', 'bad') : '无'; return [ex(i), g && g.score >= 0 ? `<b class="${g.cls}">${100 - g.score}</b>` : '-', esc(g?.type || '-'), g ? q(Math.max(g.vpn, g.proxy)) : '-', g ? q(g.tor) : '-', g ? q(g.abuser) : '-']; }), { min: 520 }), { sub: '按 IP 评分估算，越低越好' })}
      <div class="g g3">${[['Turnstile', '后台验证，偶尔需要点按确认', 'https://demo.turnstile.workers.dev/'], ['reCAPTCHA v3', 'Google 按行为评分，0 到 1', 'https://recaptcha-demo.appspot.com/recaptcha-v3-request-scores.php'], ['reCAPTCHA v2', '点按确认，偶尔需要选择图片', 'https://www.google.com/recaptcha/api2/demo']].map(x => card(x[0], `<div class="note" style="margin-bottom:12px">${x[1]}</div><a class="btn s" href="${x[2]}" target="_blank" rel="noreferrer">打开测试网页</a>`)).join('')}</div>`], ['old', '机房历史', `<div class="g g53">${card('机房历史', table(['时间', '出口', '机房', { t: '延迟', n: 1 }], [...(X.ips?.list || [])].reverse().map(x => [when(x.t), ex(x.way), colo(x.colo), x.way === 3 ? '-' : x.ms + ' ms']), { min: 380 }), { sub: '出口地址变更时记录' })}
      ${card('常见情况', kvs(kv('机房距离过远', '', '由运营商路由引起，可尝试切换出口'), kv('与“地址与分流”中的地址不同', '', 'Cloudflare 使用了其他规则'), kv('已启用 WARP', '', 'AI 服务通常对 WARP 地址评分较低'), kv('机房代码', '', '三个字母，与机场代码一致')))}</div>`]]));
  }
};
DO.cfgo = cfRun;

/* ------------------------------------------------------------ 全球 Ping */
const CITY = [['香港', 'Hong Kong', '亚洲'], ['台北', 'Taipei', '亚洲'], ['东京', 'Tokyo', '亚洲'], ['首尔', 'Seoul', '亚洲'], ['新加坡', 'Singapore', '亚洲'], ['孟买', 'Mumbai', '亚洲'], ['上海', 'Shanghai', '亚洲'], ['悉尼', 'Sydney', '大洋洲'], ['洛杉矶', 'Los Angeles', '北美'], ['圣何塞', 'San Jose', '北美'], ['西雅图', 'Seattle', '北美'], ['达拉斯', 'Dallas', '北美'], ['纽约', 'New York', '北美'], ['多伦多', 'Toronto', '北美'], ['圣保罗', 'Sao Paulo', '南美'], ['伦敦', 'London', '欧洲'], ['法兰克福', 'Frankfurt', '欧洲'], ['巴黎', 'Paris', '欧洲'], ['迪拜', 'Dubai', '中东'], ['约翰内斯堡', 'Johannesburg', '非洲']];
const HOSTRE = /^(?=.{1,190}$)[A-Za-z0-9]([A-Za-z0-9.:_-]*[A-Za-z0-9])?$/;
const cleanHost = s => String(s || '').trim().replace(/^https?:\/\//, '').replace(/[/?#].*$/, '');
const pingRun = () => runCk('ping', async () => {
  const q = cleanHost(X.v.pq), kind = X.v.pk || 'ping'; if (!HOSTRE.test(q) || !/[.:]/.test(q)) throw new Fail('请填写 IP 或网址'); X.v.pq = q;
  const o = { q, kind, r: {}, me: {}, at: Date.now() / 1000 }; CK.ping = o; paint();
  const mine = (async () => { if (kind === 'mtr') return; for (const i of [0, 1, 2].filter(k => sim(k).on)) { await post('/admin/tool', { kind: 'ping', host: q, line: i }); let t; for (let k = 0; k < 25; k++) { await wait(900); t = await get('/admin/tool'); if (!t.running) break; } const m = /=\s*([\d.]+)\/([\d.]+)\/([\d.]+)/.exec(t?.out || ''), l = /([\d.]+)% packet loss/.exec(t?.out || ''); o.me[i] = { min: m && +m[1], avg: m && +m[2], max: m && +m[3], loss: l ? +l[1] : 100 }; paint(); } })().catch(e => { if (e.kind === 'login') throw e; o.no = e.message; });
  const r = await webJ(4, 'https://api.globalping.io/v1/measurements', { body: { type: kind === 'mtr' ? 'mtr' : 'ping', target: q, locations: CITY.map(c => ({ magic: c[1], limit: 1 })), ...(kind === 'tcp' ? { measurementOptions: { protocol: 'TCP', port: 443, packets: 3 } } : kind === 'mtr' ? {} : { measurementOptions: { packets: 3 } }) } });
  if (!r.id) throw new Fail(r.error?.type === 'too_many_probes' || /limit/i.test(r.error?.message || '') ? '本小时免费次数已用尽，请稍后再试' : '对方拒绝此地址');
  for (let k = 0; k < 20; k++) { await wait(1200); const m = await webJ(4, 'https://api.globalping.io/v1/measurements/' + r.id); o.raw = m; for (const [n, x] of (m.results || []).entries()) { const s = x.result?.stats, h = x.result?.hops?.filter(z => z.stats?.avg != null); o.r[n] = { p: x.probe, st: x.result?.status, min: s?.min ?? h?.at(-1)?.stats.min, avg: s?.avg ?? h?.at(-1)?.stats.avg, max: s?.max ?? h?.at(-1)?.stats.max, loss: s?.loss, hops: x.result?.hops?.length }; } paint(); if (m.status !== 'in-progress') break; }
  await mine; const v = Object.values(o.r).map(x => x.avg).filter(x => x != null); const h = [{ t: Math.round(o.at), q, k: kind, a: v.length ? Math.round(mid(v)) : -1 }, ...(X.prefs.pings || []).filter(x => x.q !== q)].slice(0, 12); savePrefs({ pings: h }).catch(() => { });
});
const cityOf = p => { const c = CITY.find(x => low(p.city) === low(x[1]) || low(p.city).includes(low(x[1]))); return c ? [c[0], c[2]] : [p.city || p.country, { AS: '亚洲', EU: '欧洲', NA: '北美', SA: '南美', OC: '大洋洲', AF: '非洲' }[p.continent] || '']; };
PART.ping = {
  need: ['dev', 'px'], every: 60000,
  show() {
    const o = CK.ping, k = X.v.pk || 'ping', l = o ? Object.values(o.r) : [], v = l.map(x => x.avg).filter(x => x != null), mx = Math.max(1, ...v), f = x => x == null ? '-' : x < 10 ? trim0(x.toFixed(1)) : Math.round(x);
    return page('全球 Ping', '从全球各地测试指定地址', btn('pingcopy', '复制结果', { ic: 'copy', off: !v.length, free: 1 }),
      `${card('', `<form data-s="pingq" class="r wrap"><input type="text" name="q" data-keep value="${esc(X.v.pq || 'claude.ai')}" placeholder="IP 或网址" aria-label="IP 或网址" style="flex:1;min-width:180px"><select name="k" data-keep aria-label="测试类型" style="width:170px"><option value="ping"${k === 'ping' ? ' selected' : ''}>Ping</option><option value="tcp"${k === 'tcp' ? ' selected' : ''}>TCP，端口 443</option><option value="mtr"${k === 'mtr' ? ' selected' : ''}>路由，查看跳数</option></select><button class="btn fill"${ing('ping') ? ' disabled' : ''}>${ing('ping') ? '正在测试' : '开始'}</button></form><div class="note" style="margin-top:10px">由 Globalping 志愿节点测试，${CITY.length} 个城市，每小时约 12 次。待测地址将发送至该服务。</div>`)}
      ${o ? `<div class="g g53">${card(`${l.length} 个节点`, table(['节点', '', ...(o.kind === 'mtr' ? [{ t: '跳数', n: 1 }] : []), { t: '最小', n: 1 }, { t: '平均', n: 1 }, { t: '最大', n: 1 }, { t: '丢包', n: 1 }], l.map(x => { const c = cityOf(x.p); return [`<b>${esc(c[0])}</b><span class="sub">${esc(c[1])}${x.p.network ? '，' + esc(x.p.network) : ''}</span>`, `<div style="min-width:80px">${x.avg != null ? bar(x.avg * 100 / mx, 4) : ''}</div>`, ...(o.kind === 'mtr' ? [x.hops || '-'] : []), f(x.min), x.avg != null ? `<b>${f(x.avg)} ms</b>` : x.st === 'in-progress' ? '…' : '<span class="bad">无响应</span>', f(x.max), x.loss != null ? Math.round(x.loss) + '%' : '-']; }), { min: 520, none: ing('ping') ? '正在等待各地结果' : '无结果' }), { sub: esc(o.q) + (v.length ? `，中位数 ${f(mid(v))} ms` : '') })}
      <div class="col">${card('从本机测试', Object.keys(o.me).length ? table(['出口', { t: '最小', n: 1 }, { t: '平均', n: 1 }, { t: '最大', n: 1 }, { t: '丢包', n: 1 }], Object.entries(o.me).map(([i, x]) => [ex(+i), f(x.min), x.avg != null ? `<b>${f(x.avg)} ms</b>` : '<span class="bad">无响应</span>', f(x.max), Math.round(x.loss) + '%'])) : `<div class="note">${o.kind === 'mtr' ? '如需查看路由，请使用“日志与诊断”中的路由追踪。' : esc(o.no || '正在从各张卡测试。')}</div>`)}${pingOld()}</div></div>` : pingOld()}`);
  }
};
const pingOld = () => (X.prefs.pings || []).length ? card('最近测试', table(['时间', '目标', { t: '中位数', n: 1 }], X.prefs.pings.map(x => ({ a: 'pingagain:' + x.q.replace(/:/g, '_'), c: [when(x.t), `<b>${esc(x.q)}</b>`, x.a >= 0 ? x.a + ' ms' : '无响应'] }))) + '<div class="note">移动网络地址通常不响应 Ping，属正常。</div>', { r: btn('pingclr', '清除', { cls: 's' }) }) : '';
Object.assign(DO, {
  pingq() { X.v.pq = X.form.q; X.v.pk = X.form.k; pingRun(); }, pingagain(q) { X.v.pq = q.replace(/_/g, ':'); pingRun(); }, pingclr: () => job('正在清除', () => savePrefs({ pings: [] }), '已清除'),
  pingcopy() { const o = CK.ping; copy([`${o.q}`, ...Object.values(o.r).map(x => `${cityOf(x.p)[0]}\t${x.avg != null ? x.avg + ' ms' : '无响应'}`), ...Object.entries(o.me).map(([i, x]) => `${EXN[i]}\t${x.avg != null ? x.avg + ' ms' : '无响应'}`)].join('\n')); },
});

/* ------------------------------------------------------------ 服务状态 */
const SVCS = [['AI', 'Claude', 'https://status.claude.com', 'claude.ai'], ['AI', 'ChatGPT / OpenAI', 'https://status.openai.com', 'chatgpt.com'], ['AI', 'Perplexity', 'https://status.perplexity.com', 'perplexity.ai'], ['AI', 'Cursor', 'https://status.cursor.com', 'cursor.com'], ['AI', 'Groq', 'https://groqstatus.com', 'groq.com'], ['AI', 'ElevenLabs', 'https://status.elevenlabs.io', 'elevenlabs.io'], ['AI', 'Replicate', 'https://www.replicatestatus.com', 'replicate.com'],
  ['云服务', 'Cloudflare', 'https://www.cloudflarestatus.com', 'cloudflare.com'], ['云服务', 'DigitalOcean', 'https://status.digitalocean.com', ''], ['云服务', 'Fly.io', 'https://status.flyio.net', ''], ['云服务', 'Netlify', 'https://www.netlifystatus.com', ''], ['云服务', 'Supabase', 'https://status.supabase.com', ''], ['云服务', 'Vercel', 'https://www.vercel-status.com', ''],
  ['开发工具', 'GitHub', 'https://www.githubstatus.com', 'github.com'], ['开发工具', 'npm', 'https://status.npmjs.org', ''], ['开发工具', 'Python / PyPI', 'https://status.python.org', ''], ['开发工具', 'Notion', 'https://www.notion-status.com', ''], ['开发工具', 'Figma', 'https://status.figma.com', ''], ['开发工具', 'Atlassian / Jira', 'https://status.atlassian.com', ''], ['开发工具', 'Sentry', 'https://status.sentry.io', ''], ['开发工具', 'SendGrid', 'https://status.sendgrid.com', ''], ['开发工具', 'Twilio', 'https://status.twilio.com', ''], ['开发工具', 'Dropbox', 'https://status.dropbox.com', ''],
  ['社交和娱乐', 'Discord', 'https://discordstatus.com', 'discord.com'], ['社交和娱乐', 'Reddit', 'https://www.redditstatus.com', 'reddit.com'], ['社交和娱乐', 'Twitch', 'https://status.twitch.com', ''], ['社交和娱乐', 'Pinterest', 'https://www.pintereststatus.com', ''], ['社交和娱乐', 'Zoom', 'https://www.zoomstatus.com', 'zoom.us']];
const STW = { none: ['正常', 'ok'], minor: ['轻微故障', 'warn'], major: ['较大故障', 'bad'], critical: ['严重故障', 'bad'], maintenance: ['正在维护', 'warn'] };
async function stOne(u) { let j; try { j = await webJ(4, u + '/api/v2/summary.json', { secs: 12 }); } catch (e) { if (e.kind === 'login') throw e; return { w: '读取失败', c: '', k: '?' }; } const k = j.status?.indicator, s = STW[k]; return s ? { k, w: s[0], c: s[1], d: j.status.description, inc: (j.incidents || []).map(x => ({ n: x.name, t: Date.parse(x.started_at || x.created_at) / 1000, u: x.shortlink, l: x.incident_updates?.[0]?.body || '' })), bad: (j.components || []).filter(x => x.status !== 'operational' && !x.group).map(x => x.name) } : { w: '读取失败', c: '', k: '?' }; }
const stRun = () => runCk('st', async () => { const o = CK.svc ||= {}; await pool(SVCS, 6, async s => { o[s[1]] = await stOne(s[2]); paint(); }); });
const incRun = async n => { X.v.inc = n; CK.inc = null; paint(); try { const j = await webJ(4, SVCS.find(s => s[1] === n)[2] + '/api/v2/incidents.json'); CK.inc = (j.incidents || []).map(x => ({ n: x.name, a: Date.parse(x.started_at || x.created_at) / 1000, z: x.resolved_at ? Date.parse(x.resolved_at) / 1000 : 0, i: x.impact })); } catch (e) { CK.inc = []; if (e.kind !== 'login') toast(e.message); } paint(); };
PART.status = {
  need: ['rp', 'dev', 'ips'], every: 60000, open() { auto('st', () => stRun()); }, tick() { if (CK.at_st && !ing('st') && Date.now() / 1000 - CK.at_st > 600) stRun(); },
  show() {
    const o = CK.svc || {}, bad = SVCS.filter(s => o[s[1]] && !['none', '?'].includes(o[s[1]].k)), g = [...new Set(SVCS.map(s => s[0]))], mine = SVCS.filter(s => s[3]), sp = CK.split;
    return page('服务状态', `${SVCS.length} 个常用服务的官方状态`, (atOf('st') ? `<span class="dim sm">${ing('st') ? '正在载入' : when(CK.at_st) + ' 更新'}</span>` : '') + btn('stgo', '刷新', { ic: 'refresh', off: ing('st') }),
      `${bad.map(s => { const x = o[s[1]], i = x.inc?.[0]; return `<div class="alert ${x.c}">${ic('warn')}<div><b>${esc(s[1])} ${x.w}</b><div>${esc(i ? `${when(i.t)} 开始，${i.n}` : x.bad?.slice(0, 4).join('、') || x.d || '')}</div>${i?.l ? `<div class="sm" style="margin-top:4px">${esc(i.l.replace(/<[^>]+>/g, '').slice(0, 240))}</div>` : ''}</div><a href="${esc(s[2])}" target="_blank" rel="noreferrer">官方状态页</a></div>`; }).join('')}
      ${parts('status', [['why', '故障判断', card('无法打开网站时，先判断故障来源', table(['服务', '官方状态', '当前出口', { t: '首次响应', n: 1 }, '结论'], mine.map(s => { const q = sp?.list.find(x => new URL(x.u).host.replace(/^www\./, '').endsWith(s[3].replace(/^www\./, '')) && x.w === 4), x = o[s[1]], up = q && openOk(q), good = x?.k === 'none'; return [`<b>${esc(s[1])}</b>`, x ? tag(x.w, x.c) : '…', q?.via ? viaHtml(q.via) : '-', q ? up ? q.first + ' ms' : '<span class="bad">无法打开</span>' : '-', !q || !x ? '-' : up ? good || x.k === '?' ? '<span class="ok">均正常</span>' : '官方存在故障，当前仍可访问' : good ? '<b class="bad">本地网络问题</b>' : x.k === '?' ? '无法打开，官方状态读取失败' : '对方服务问题，请等待恢复']; }), { min: 600 }) + (sp ? '' : '<div class="note">本地尚未测试，测试后方可判断。</div>'), { r: btn('splitgo', sp ? '重新测试本地' : '测试本地', { cls: 's', off: ing('split') }) })], ['all', `全部 ${SVCS.length} 个服务`, `<div class="g g2">${g.map(k => card(k, paged('sv' + k, SVCS.filter(s => s[0] === k).map(s => { const x = o[s[1]]; return kv(lnk('inc:' + s[1], s[1]), x ? tag(x.w, x.c) : '<span class="dim">…</span>'); }), { size: 5, unit: '个' }), { sub: SVCS.filter(s => s[0] === k).length + ' 个' })).join('')}</div>`], ['inc', '近期故障', card(X.v.inc ? X.v.inc + ' 近期故障' : '近期故障', X.v.inc ? CK.inc ? table(['开始', '事件', '影响', { t: '时长', n: 1 }], CK.inc.map(i => [when(i.a), esc(i.n), { none: '无', minor: '轻微', major: '较大', critical: '严重', maintenance: '维护' }[i.i] || '-', i.z ? long(i.z - i.a) : '未恢复']), { min: 480, none: '无记录' }) : '<div class="blank">正在载入</div>' : '<div class="note">在“全部 ' + SVCS.length + ' 个服务”中点按一个服务，查看其记录。</div>')]])}
      <div class="note">数据来自各服务官方状态页，故障名称为原文，每 10 分钟更新。</div>`);
  }
};
Object.assign(DO, { stgo: stRun, inc: (...n) => { X.v.s_status = 'inc'; incRun(n.join(':')); } }); DO.inc.free = 1;

/* ------------------------------------------------------------ Whois */
const DST = { 'client transfer prohibited': '转移锁定，正常保护', 'client delete prohibited': '删除锁定，正常保护', 'client update prohibited': '更改锁定，正常保护', 'server transfer prohibited': '注册局转移锁定', 'server delete prohibited': '注册局删除锁定', 'server update prohibited': '注册局更改锁定', active: '正常', 'client hold': '!已被注册商停用，无法访问', 'server hold': '!已被注册局停用，无法访问', 'pending delete': '!即将删除', 'redemption period': '!已过期，处于赎回期', 'pending transfer': '!正在转移', 'auto renew period': '近期自动续费' };
const TWO = /\.(co|com|net|org|gov|edu|ac)\.[a-z]{2}$/i, rootOf = h => { const p = h.split('.'); return p.slice(TWO.test(h) ? -3 : -2).join('.'); };
const vcard = (e, k) => e?.vcardArray?.[1]?.find(x => x[0] === k)?.[3], entOf = (r, role) => { const f = l => { for (const e of l || []) { if (e.roles?.includes(role)) return e; const z = f(e.entities); if (z) return z; } }; return f(r.entities); };
const whoisRun = () => runCk('whois', async () => {
  let q = cleanHost(X.v.wq).toLowerCase(); if (!q) throw new Fail('请填写内容'); const way = +(X.v.ww ?? 4), asn = /^as(\d+)$/.exec(q), ip = IPRE.test(q), o = { q: asn ? q.toUpperCase() : q, kind: asn ? 'ASN' : ip ? 'IP' : '域名' };
  if (!asn && !ip) { if (!HOSTRE.test(q) || !q.includes('.')) throw new Fail('域名、IP 或 ASN，例如 AS15169'); q = o.q = rootOf(q); }
  CK.who = o; paint(); try { const r = await webJ(way, `https://rdap.org/${asn ? 'autnum/' + asn[1] : ip ? 'ip/' + q : 'domain/' + q}`, { accept: 'application/rdap+json, application/json', secs: 15 }); if (r.errorCode) { o.no = r.errorCode === 404; } else o.r = r; } catch (e) { if (e.kind === 'login') throw e; }
  paint();
  try { const a = (await post('/admin/whois', { server: 'whois.iana.org', q: asn ? asn[1] : q }, 20000)).text, ref = /^(?:refer|whois):\s*(whois\.[\w.-]+)/m.exec(a || '')?.[1]; o.w = ref ? (await post('/admin/whois', { server: ref, q: asn ? 'AS' + asn[1] : q }, 20000)).text : a; } catch (e) { if (e.kind === 'login') throw e; }
  if (!o.r && !o.w) throw new Fail('未查询到，请切换出口后重试');
  savePrefs({ whois: [{ t: Math.round(Date.now() / 1000), q: o.q, k: o.kind }, ...(X.prefs.whois || []).filter(x => x.q !== o.q)].slice(0, 12) }).catch(() => { });
});
PART.whois = {
  need: ['dev', 'px'], every: 60000,
  show() {
    const o = CK.who, r = o?.r, ev = k => { const e = r?.events?.find(x => x.eventAction === k)?.eventDate; return e ? e.slice(0, 10) : '-'; }, reg = r && entOf(r, 'registrar'), own = r && entOf(r, 'registrant'), exp = Date.parse(r?.events?.find(x => x.eventAction === 'expiration')?.eventDate || ''), left = exp ? Math.floor((exp - Date.now()) / 864e5) : null, raw = X.v.wr || (r ? 'rdap' : 'whois'), rir = r?.port43 ? { 'whois.arin.net': 'ARIN，北美', 'whois.ripe.net': 'RIPE，欧洲和中东', 'whois.apnic.net': 'APNIC，亚太', 'whois.lacnic.net': 'LACNIC，拉美', 'whois.afrinic.net': 'AFRINIC，非洲' }[r.port43] || r.port43 : '-';
    const who = e => esc(vcard(e, 'fn') || vcard(e, 'org') || e?.handle || '-');
    return page('Whois', '查询域名、IP 和 ASN 的归属', btn('whocopy', '复制结果', { ic: 'copy', off: !o, free: 1 }),
      `${card('', `<form data-s="whoq" class="r wrap"><input type="text" name="q" data-keep value="${esc(X.v.wq || '')}" placeholder="域名、IP 或 ASN" aria-label="域名、IP 或 ASN" style="flex:1;min-width:200px"><span style="width:170px">${pickl('vset:ww', [['4', '跟随分流'], ...ways().map(i => [i, EXN[i]])], X.v.ww ?? '4', '查询出口', '')}</span><button class="btn fill"${ing('whois') ? ' disabled' : ''}>${ing('whois') ? '正在查询' : '查询'}</button></form><div class="r wrap" style="margin-top:12px"><span class="dim sm">示例</span>${['qq.com', 'x.ai', '1.1.1.1', 'AS15169'].map(x => btn('who:' + x, x, { cls: 's' })).join('')}</div>`)}
      ${!o ? '' : `<div class="g g53">${card(esc(o.q), r ? o.kind === '域名' ? kvs(kv('注册商', who(reg)), kv('注册时间', ev('registration')), kv('到期时间', `${ev('expiration')}${left !== null ? left < 30 ? ` <b class="bad">剩余 ${left} 天</b>` : ` <span class="dim">剩余 ${left} 天</span>` : ''}`), kv('更新时间', ev('last changed')), kv('DNS 服务器', (r.nameservers || []).map(n => `<span class="mono">${esc(low(n.ldhName))}</span>`).join('<br>') || '-'), kv('DNSSEC', r.secureDNS?.delegationSigned ? '已签名' : '未签名'), kv('注册人', own && who(own) !== '-' ? who(own) : '按隐私规定隐藏')) : kvs(kv('名称', esc(r.name || '-')), kv(o.kind === 'IP' ? '网段' : '编号范围', `<span class="mono">${esc(o.kind === 'IP' ? (r.cidr0_cidrs || []).map(c => `${c.v4prefix || c.v6prefix}/${c.length}`).join('、') || `${r.startAddress} – ${r.endAddress}` : `AS${r.startAutnum || ''}${r.endAutnum && r.endAutnum !== r.startAutnum ? ' – AS' + r.endAutnum : ''}`)}</span>`), kv('归属', who(own || r.entities?.[0])), kv('国家', esc(ccName(r.country))), kv('分配机构', esc(rir)), kv('分配时间', ev('registration')), kv('更新时间', ev('last changed')), kv('滥用投诉', esc(vcard(entOf(r, 'abuse'), 'email') || '-'))) : ing('whois') ? '<div class="blank">正在查询</div>' : `<div class="note">${o.no ? '未登记，可能尚未注册。' : '未查询到，请参阅下方传统 Whois。'}</div>`, { sub: r ? (o.kind === '域名' ? '已注册' : o.kind) : '' })}
      ${card('域名状态', o.kind !== '域名' || !r ? '<div class="note">仅域名适用。</div>' : table(['状态', '意思'], [...new Set(r.status || [])].map(s => { const m = DST[low(s)] || ''; return [`<span class="mono">${esc(s)}</span>`, m[0] === '!' ? `<b class="bad">${m.slice(1)}</b>` : esc(m || '-')]; }), { none: '无特殊状态' }), { sub: '标红状态需注意' })}</div>
      ${card('原始内容', `<pre class="mono wr" tabindex="0">${esc(raw === 'rdap' ? r ? JSON.stringify(r, null, 2).slice(0, 40000) : '无' : o.w || (ing('whois') ? '正在查询' : '无响应'))}</pre>`, { r: seg('v:wr', [['rdap', 'RDAP'], ['whois', 'WHOIS']], raw) })}`}
      ${(X.prefs.whois || []).length ? card('查询记录', table(['时间', '内容', '类型'], X.prefs.whois.map(x => ({ a: 'who:' + x.q.replace(/:/g, '_'), c: [when(x.t), `<b>${esc(x.q)}</b>`, esc(x.k)] }))), { r: btn('whoclr', '清除', { cls: 's' }) }) : ''}`);
  }
};
Object.assign(DO, { whoq() { X.v.wq = X.form.q; whoisRun(); }, who(q) { X.v.wq = q.replace(/_/g, ':'); whoisRun(); }, whoclr: () => job('正在清除', () => savePrefs({ whois: [] }), '已清除'), whocopy() { const o = CK.who; copy(o.w || JSON.stringify(o.r, null, 2)); } });

/* ------------------------------------------------------------ 五页，每页里再分 */
tabbed('myip', [['myip', '地址与分流'], ['cf', 'Cloudflare 检测']]);
tabbed('ai', [['claude', 'Claude'], ['gpt', 'ChatGPT'], ['status', '服务状态汇总']]);
tabbed('reach', [['reach', '从本机访问网站'], ['ping', '全球测试']]);
tabbed('leak', [['leak', 'DNS'], ['webrtc', 'WebRTC']]);
tabbed('query', [['score', 'IP 详情'], ['whois', '域名与归属']]);
