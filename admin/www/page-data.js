'use strict';
/* 数据层。都是设备上的 topflow-linkd 自己记的。SPDX-License-Identifier: MIT */

const ymd8 = d => `${Math.floor(d / 100) % 100} 月 ${d % 100} 日`, tot3 = r => n0(r[1]) + n0(r[2]);
const EXPS = { cards: 'traffic-cards', devices: 'traffic-devices', sites: 'sites', quality: 'quality', signal: 'signal', outages: 'outages', cells: 'cells', speeds: 'speeds' };
const cardsOn = () => [0, 1, 2].filter(i => !sim(i).none);
Object.assign(DO, {
  async exp(w) { try { const r = await get('/stats/export?what=' + w, 25000); if (!r.csv || r.csv.split('\n').filter(Boolean).length < 2) return toast('暂无数据'); save(`topflow-${EXPS[w]}-${today8()}.csv`, '\ufeff' + r.csv, 'text/csv'); } catch (e) { toast(e.message); } },
  async clear(w) { const t = { cards: '各卡流量', devices: '各设备流量', sites: '各网站流量', outages: '断网记录', cells: '已连接基站', speeds: '测速记录' }[w]; if (await sure('清除' + t, '清除后无法恢复，建议先导出。', '清除', true)) job('正在清除', () => statPost('reset', { what: w }), '已清除'); },
});

/* ------------------------------------------------------------ 流量账本 */
PART.traffic = {
  need: ['sum', 'cards', 'sites', 'dev'], every: 20000,
  show() {
    const s = X.sum, c = X.cards; if (!s || !c) return page('流量统计', '', '', card('', reading(s ? 'cards' : 'sum')));
    const v = X.v.tr || 'days', on = [0, 1, 2], key = { today: 'hours', days: 'days', months: 'months' }[v], n = c[0][key].length;
    const cols = Array.from({ length: n }, (_, k) => { const a = c[0][key][k][0]; return { t: v === 'today' ? when(a) : v === 'days' ? ymd8(a) : `${Math.floor(a / 100)} 年 ${a % 100} 月`, v: on.map(i => [i, tot3(c[i][key][k]), EXN[i]]) }; });
    const sums = on.map(i => c[i][key].reduce((a, r) => a + tot3(r), 0)), big_ = Math.max(...cols.map(x => x.v.reduce((a, y) => a + y[1], 0))) >= GIB, row = (n_, f) => [n_, ...['today', 'yday', 'week', 'month', 'total'].map(k => gb(two(f[k])))];
    return page('流量统计', `本期用量 ${gb(s.cards.reduce((t, x) => t + n0(x.used), 0))}，今天 ${gb(two(s.all.today))}`, seg('v:tr', [['today', '24 小时'], ['days', '30 天'], ['months', '12 个月']], v),
      `<div class="g g53">${card('用量', columns('tr', cols, { h: 210, div: big_ ? GIB : 1048576, label: '三张卡各时段流量', xs: [cols[0].t, v === 'today' ? '当前' : v === 'days' ? '今天' : '本月'] }), { sub: `单位 ${big_ ? 'GB' : 'MB'}，代理节点流量计入其使用的 SIM 卡`, r: legend(on.map(i => [i, EXN[i], gb(sums[i])])) })}
      ${card('套餐', s.cards.map((x, i) => `<div style="padding:10px 0;${i ? 'border-top:1px solid var(--line)' : ''}"><div class="r sb">${ex(i)}<span><b>${gb(x.used)}</b>${x.plan ? ` / ${gb(x.plan)}` : ''} ${lnk('plan:' + i, x.plan ? '编辑' : '设置套餐')}</span></div><div style="margin:8px 0 5px">${bar(x.plan ? x.used * 100 / x.plan : 0, i, x.plan && x.used >= x.plan)}</div><div class="note ${x.over || (x.plan && x.used >= x.plan) ? 'bad' : ''}">${X.dev?.accounts?.[i]?.day ? `每月 ${X.dev.accounts[i].day} 日清零` : '未设置清零日'}${x.plan && x.used >= x.plan ? '，已超出 ' + gb(x.used - x.plan) : x.forecast >= 0 && x.plan ? `，月底预计 ${gb(x.forecast)}${x.over ? '，将超出' : ''}` : ''}</div></div>`).join(''), { sub: '按套餐统计的本期用量' })}</div>
      ${parts('traffic', [['tab', '流量明细', card('流量明细', table(['', ...['今天', '昨天', '本周', '本月', '累计'].map(t => ({ t, n: 1 }))], [...s.cards.map((x, i) => row(ex(i), x)), row('<b>合计</b>', s.all)], { min: 560 }), { sub: '各卡单独统计', r: btn('exp:cards', '导出表格', { cls: 's' }) })], ['site', '热门网站', card('今天流量最高的网站', table(['网站', '', { t: '今天', n: 1 }], (X.sites?.today || []).map(t => [`<b>${esc(t.name)}</b>`, `<div style="min-width:120px">${bar(t.share, 4)}</div>`, gb(t.down + t.up)]), { none: '暂无数据，请稍后查看' }), { sub: '仅记录网址和流量，不记录内容', r: btn('exp:sites', '导出表格', { cls: 's' }) })]])}
      <div class="note">若要获取最准确的本期用量，请联系运营商。</div>`);
  }
};
DO.plan = async i => {
  const a = X.dev?.accounts?.[+i] || {}, r = await sheet({ title: EXN[i] + ' 的套餐', fields: [{ k: 'p', label: '每月流量（GB，0 表示无套餐）', type: 'number', value: a.plan ? trim0((a.plan / GIB).toFixed(1)) : 0 }, { k: 'd', label: '每月清零日期', type: 'number', value: a.day || 1 }, { k: 'u', label: '已用流量（GB，参照运营商短信）', type: 'number', value: (n0(a.used) / GIB).toFixed(2) }, { k: 'r', label: '提醒阈值', value: a.ratio || 80, opts: [[50, '50%'], [70, '70%'], [80, '80%'], [90, '90%'], [95, '95%']] }], yes: '保存', check: v => !(+v.p >= 0 && +v.p < 1e5) || !(+v.u >= 0 && +v.u < 1e5) ? '流量须为数字' : !(+v.d >= 1 && +v.d <= 31) ? '日期须为 1 至 31' : '' }); if (!r) return;
  const id = SIMN[i];
  job('正在保存', async () => { if (+r.d !== a.day) await devPost('day', { id, day: Math.round(+r.d) }); await devPost('plan', { id, bytes: Math.round(+r.p * GIB), on: +r.p > 0, ratio: +r.r }); if (Math.abs(+r.u * GIB - n0(a.used)) > 0.006 * GIB) await devPost('used', { id, bytes: Math.round(+r.u * GIB) }); }, '已保存');
};

/* ------------------------------------------------------------ 排行榜 */
const KINDS = [['海外视频', /youtube|googlevideo|netflix|nflx|twitch|disney|hulu|vimeo|primevideo/i], ['国内视频', /bili|哔哩|iqiyi|爱奇艺|youku|优酷|qqvideo|腾讯视频|mgtv|芒果/i], ['短视频和直播', /douyin|抖音|kuaishou|快手|tiktok|douyu|huya/i], ['AI', /openai|chatgpt|claude|anthropic|gemini|perplexity|copilot/i], ['聊天和会议', /weixin|wechat|微信|qq|telegram|whatsapp|zoom|teams|discord|dingtalk|飞书|feishu/i], ['游戏', /steam|playstation|xbox|nintendo|epicgames|blizzard|riot/i], ['系统更新和下载', /icloud|apple|苹果|microsoft|windowsupdate|gvt1|xiaomi|小米|huawei/i]];
PAGES.rank = {
  need: ['rank', 'sites', 'cards'], every: 20000, pick(k) { if (k === 'per') { X.rank = null; paint(); need('rank'); } },
  show() {
    const p = X.v.per || 'today', r = X.rank, st = X.sites?.[p === 'week' ? 'month' : p] || [], pt = { today: '今天', week: '本周', month: '本月', total: '累计' }[p], kt = {}; st.forEach(t => { const k = KINDS.find(q => q[1].test(t.name))?.[0] || '其他'; kt[k] = (kt[k] || 0) + t.down + t.up; });
    const all = Object.values(kt).reduce((a, b) => a + b, 0) || 1, hrs = X.cards ? X.cards[0].hours.map((h, k) => ({ t: h[0], v: X.cards.reduce((a, c) => a + tot3(c.hours[k]), 0) })) : [], cardSum = r ? r.cards.reduce((a, c) => a + c.down + c.up, 0) : 0, devSum = r ? r.devices.reduce((a, c) => a + c.down + c.up, 0) : 0;
    return page('流量排行', '设备用量和访问去向', seg('v:per', [['today', '今天'], ['week', '本周'], ['month', '本月'], ['total', '累计']], p) + btn('exp:devices', '导出表格'),
      parts('rank', [['dev', '设备', `<div class="g g53">${card('设备', r ? table(['', '设备', '', { t: '下行', n: 1 }, { t: '上行', n: 1 }, { t: '合计', n: 1 }, { t: '占比', n: 1 }], r.devices.map((d, i) => ({ a: 'todev:' + low(d.mac), c: [`<span class="dim">${i + 1}</span>`, `<b>${esc(d.name || d.mac)}</b>${d.capped ? ' ' + tag('已限速', 'warn') : ''}`, `<div style="min-width:90px">${bar(d.share, 4)}</div>`, gb(d.down), gb(d.up), `<b>${gb(d.down + d.up)}</b>`, Math.round(d.share) + '%'] })), { min: 560, none: '暂无数据，请稍后查看' }) + (devSum && cardSum > devSum ? `<div class="note">设备合计 ${gb(devSum)}，低于三张卡合计 ${gb(cardSum)}，硬件转发的流量无法归属到设备。</div>` : '') : reading('rank'), { sub: pt })}
      <div class="col">${card('三张卡', r ? r.cards.map((c, i) => kv(ex(i), `${gb(c.down + c.up)} <span class="dim">${Math.round(c.share)}%</span>`, `下行 ${gb(c.down)}，上行 ${gb(c.up)}`) + bar(c.share, i)).join('') : reading('rank'), { sub: pt })}
      ${card('时段分布', hrs.length ? columns('hr', hrs.map(h => ({ t: when(h.t), v: [[4, h.v, '三张卡合计']] })), { h: 110, div: Math.max(...hrs.map(h => h.v)) >= GIB ? GIB : 1048576, xs: ['24 小时前', '当前'] }) : reading('cards'), { sub: '最近 24 小时，按小时' })}</div></div>`], ['site', '网站和应用', `<div class="g g53">${card('网站和应用', table(['网站', '', { t: '下行', n: 1 }, { t: '上行', n: 1 }, { t: '占比', n: 1 }], st.map(t => [`<b>${esc(t.name)}</b>`, `<div style="min-width:90px">${bar(t.share, 4)}</div>`, gb(t.down), gb(t.up), Math.round(t.share) + '%']), { min: 440, none: X.sites?.counting === 0 ? '无法读取连接表，无法统计网站' : '暂无数据' }), { sub: p === 'week' ? '网站按当月统计' : pt })}
      ${card('按类型', table(['类型', { t: '流量', n: 1 }, { t: '占比', n: 1 }], Object.entries(kt).sort((a, b) => b[1] - a[1]).map(([k, v]) => [`<b>${k}</b>`, gb(v), Math.round(v * 100 / all) + '%'])), { sub: '按网址估算，仅含上榜网站' })}</div>`]]));
  }
};
DO.todev = (...m) => { X.v.mac = m.join(':'); open('devices'); };

/* ------------------------------------------------------------ 网络质量 */
const pct = (v, p) => { const s = v.filter(x => x > 0).sort((a, b) => a - b); return s.length ? s[Math.min(s.length - 1, Math.floor(s.length * p))] : 0; };
const jit = v => { let s = 0, n = 0; for (let i = 1; i < v.length; i++) if (v[i] > 0 && v[i - 1] > 0) { s += Math.abs(v[i] - v[i - 1]); n++; } return n ? s / n : 0; };
const NATT = { full_cone: ['全锥形', '联机最顺畅'], restricted_cone: ['受限锥形', '通常正常'], port_restricted_cone: ['端口受限', '可能无法与对称形设备联机'], symmetric: ['对称形', '联机常失败'], open: ['公网地址', '无限制'], firewalled: ['公网地址', '过滤外来连接'], no_nat: ['公网地址', '无限制'], udp_blocked: ['UDP 不可用', '无法判断'] };
PAGES.quality = {
  need: ['qual', 'sum', 'nat', 'sp', 'dev'], every: 20000,
  show() {
    const q = X.qual, s = X.sum; if (!q || !s) return page('网络质量', '', '', card('', reading('qual'))); const on = cardsOn(), n = q.cards[0].minutes.length, at0 = q.cards[0].at, at_ = k => when(at0 - (n - 1 - k) * 300);
    const M = q.cards.map(c => { const r = c.minutes.map(x => x[0]), l = c.minutes.filter(x => x[1] >= 0), loss = l.length ? l.reduce((a, x) => a + x[1], 0) / l.length : -1; return { mid: mid(r), p95: pct(r, .95), jit: jit(r), loss, max: Math.max(...r) }; });
    const sc = i => { const m = M[i], a = s.quality[i]; if (!m.mid || !a.minutes) return '-'; return Math.max(0, Math.round(100 - Math.max(0, m.mid - 20) * .12 - Math.max(0, m.p95 - m.mid) * .06 - m.loss * 3 - (100 - a.avail) * 6)); };
    const bad = on.filter(i => q.outages.some(o => o.going && o.id === SIMN[i]));
    return page('网络质量', bad.length ? bad.map(i => EXN[i]).join('、') + ' 当前不可用' : '三张卡当前均正常', btn('exp:quality', '导出表格'),
      parts('quality', [['lat', '延迟与可用率', card('延迟', lines('lat', on.map(i => ({ i, n: EXN[i], v: q.cards[i].minutes.map(x => x[0] > 0 ? x[0] : null) })), at_, { h: 210, unit: 'ms', xs: ['24 小时前', '12 小时前', '当前'], fmt: x => Math.round(x) }), { sub: '最近 24 小时，每 5 分钟一个数据点', r: legend(on.map(i => [i, EXN[i], s.quality[i].now_rtt > 0 ? s.quality[i].now_rtt + ' ms' : '不可用'])) })
      + `<div class="g g53">${card('详细数据', table(['', ...['延迟中位数', '最差 5%', '抖动', '丢包', '可用率', '评分'].map(t => ({ t, n: 1 }))], on.map(i => [ex(i), M[i].mid ? M[i].mid + ' ms' : '-', M[i].p95 ? M[i].p95 + ' ms' : '-', M[i].mid ? M[i].jit.toFixed(0) + ' ms' : '-', M[i].loss >= 0 ? trim0(M[i].loss.toFixed(1)) + '%' : '-', s.quality[i].minutes ? trim0(s.quality[i].avail.toFixed(1)) + '%' : '-', `<b>${sc(i)}</b>`]), { min: 540 }), { sub: '最近 24 小时' })}
      ${card('可用率', on.map(i => { const v = q.cards[i].minutes, st = []; for (let k = 0; k < 48; k++) { const p = v.slice(k * 6, k * 6 + 6).filter(x => x[1] >= 0); st.push(!p.length ? 'no' : p.some(x => x[1] >= 100) ? 'bad' : ''); } return `<div style="margin-bottom:12px"><div class="r sb sm" style="margin-bottom:5px">${ex(i)}<b>${s.quality[i].minutes ? trim0(s.quality[i].avail.toFixed(1)) + '%' : '-'}</b></div><div class="strip x${i}">${st.map(k => `<i class="${k}"></i>`).join('')}</div></div>`; }).join('') + '<div class="r sb xs dim"><span>24 小时前</span><span>当前</span></div>', { sub: '每格 30 分钟，红色表示曾断线，灰色表示无数据' })}</div>`], ['out', '断网与 NAT', `<div class="g g53"><div class="col">${card('断网记录', table(['时间', '出口', { t: '时长', n: 1 }, '可能原因'], q.outages.map(o => [when(o.start), exOf(o.id), o.going ? '<span class="bad">未恢复</span>' : long(o.end - o.start), esc(o.why) + (o.rsrp < 0 ? `<span class="sub">当时信号 ${neg(o.rsrp)} dBm</span>` : '')]), { min: 440, none: '近期无断网记录' }), { r: btn('exp:outages', '导出表格', { cls: 's' }) })}</div>
      <div class="col">${card('NAT 类型', X.nat?.type ? kvs(kv('卡 1', NATT[X.nat.type]?.[0] || '无法判断', NATT[X.nat.type]?.[1] || '网络不稳定或服务器无响应')) : '<div class="note">尚未检测，影响联机游戏。</div>', { r: btn('nat', '开始检测', { cls: 's' }) })}
      ${card('常用网站的延迟', '<div class="note">从四个出口分别测试常用网站。</div>', { r: go('reach', '前往网络连通') })}</div></div>`]]));
  }
};
Object.assign(DO, {
  async stfo() { const on = X.sum.failover.on; if (on && !await sure('关闭断线切换', '卡 1 异常时不再自动切换。', '关闭')) return; job('正在保存', () => statPost('failover', { on: !on }), '已保存'); },
  async stsub(i) { const c = X.sum.failover.cards[+i]; if (!c.use && c.ai && !await sure(`将${EXN[+i]} 作为备用卡`, '此卡为 AI 专用。卡 1 断线时，其他流量也将使用此卡。', '允许')) return; job('正在保存', () => statPost('failover', { card: c.id, use: !c.use }), '已保存'); },
  nat: () => job('正在检测，最长 20 秒', async () => { X.nat = await control('nat.detect', {}, 30000); }, '测速完成'),
});

/* ------------------------------------------------------------ 信号和基站 */
PAGES.signal = {
  need: ['qual', 'cells', 'nbr', 'log'], every: 15000, find: [],
  tick() { const v = sim(X.v.fc || 0).v; if (X.v.finding && v < 0) { this.find.push(v); if (this.find.length > 150) this.find.shift(); } },
  show() {
    const q = X.qual, c = X.cells, nb = X.nbr; if (!q) return page('信号与基站', '', '', card('', reading('qual'))); const on = cardsOn(), wk = X.v.sg === 'week', src = i => wk ? q.cards[i].week : q.cards[i].minutes.map(x => [x[2], x[3]]), n = src(0).length, st = wk ? 3600 : 300, at_ = k => when(q.cards[0].at - (n - 1 - k) * st), cs = X.v.cc || '0';
    const xs = wk ? ['7 天前', '当前'] : ['24 小时前', '12 小时前', '当前'], f = this.find, l = (c?.cells || []).filter(x => x.id === SIMN[+cs]), lk = locked(S.net.lock_nr_cell) || locked(S.net.lock_lte_cell), fv = sim(0).v;
    return page('信号与基站', on.map(i => `${EXN[i]} 信号${sim(i).lv >= 0 ? WORD[sim(i).lv] : '无'}`).join('，'), seg('v:sg', [['day', '24 小时'], ['week', '7 天']], wk ? 'week' : 'day') + btn('go:sim/net', '信号优化', { free: 1 }),
      `<div class="g g2">${card('信号强度', lines('rsrp', on.map(i => ({ i, n: EXN[i], v: src(i).map(x => x[0] < 0 ? x[0] : null) })), at_, { h: 180, min: -120, max: -60, unit: 'dBm', xs, fmt: x => neg(Math.round(x)) }), { sub: 'RSRP，单位 dBm，越高越好', r: legend(on.map(i => [i, EXN[i], neg(sim(i).v || '-')])) })}
      ${card('信号质量', lines('sinr', on.map(i => ({ i, n: EXN[i], v: src(i).map(x => x[0] < 0 ? x[1] : null) })), at_, { h: 180, min: -10, max: 30, unit: 'dB', xs, fmt: x => neg(Math.round(x)) }), { sub: 'SINR，单位 dB，越高越好', r: legend(on.map(i => [i, EXN[i], sim(i).sinr != null ? neg(sim(i).sinr) : '-'])) })}</div>
      <div class="g g53">${card('已连接基站', table(['频段', { t: 'PCI', n: 1 }, { t: '信号', n: 1 }, { t: '干扰', n: 1 }, { t: '延迟', n: 1 }, { t: '连接时长', n: 1 }, { t: '', n: 1 }], l.map(x => [`<b>${x.nr ? 'n' : 'B'}${x.band}</b> ${x.now ? tag('使用中', 'ok') : ''}`, x.pci, neg(x.rsrp) + ' dBm', neg(x.sinr) + ' dB', x.rtt > 0 ? x.rtt + ' ms' : '-', dur(x.minutes), x.lockable ? lnk('stlock:' + x.key, '锁定') : '']), { min: 540, none: '暂无记录' }) + (lk ? `<div class="r sb" style="margin-top:12px"><span class="note">已锁定小区：${esc([S.net.lock_nr_cell, S.net.lock_lte_cell].filter(locked).join('；'))}</span>${btn('unlockcell', '解除锁定', { cls: 's' })}</div>` : ''), { sub: '按质量排序，更换地点前请先解锁', r: seg('v:cc', on.map(i => [i, EXN[i]]), cs) })}
      <div class="col">${card('信号检测', `<div class="r sb"><div>${num(fv < 0 ? neg(fv) : '--', 'dBm')}</div>${sigbars(sim(0).lv, 0)}</div>${f.length ? `<div style="margin-top:12px">${lines('find', [{ i: 0, n: '卡 1', v: f }], k => `第 ${k + 1} 次`, { h: 70, min: -120, max: -60, unit: 'dBm', fmt: x => neg(Math.round(x)) })}</div><div class="note">最佳 ${neg(Math.max(...f))} dBm，${fv >= Math.max(...f) ? '当前位置最佳' : `当前低 ${Math.max(...f) - fv} dB`}。</div>` : '<div class="note" style="margin-top:8px">缓慢移动设备，数值越高越好。</div>'}`, { r: btn('finding', X.v.finding ? '停止' : '开始检测', { cls: 's', free: 1 }) })}
      ${card('周边小区', nb ? table(['制式', '频段', { t: '频点', n: 1 }, { t: 'PCI', n: 1 }, { t: '信号', n: 1 }], (nb.cells || []).map(x => [/NR|5G/.test(x.rat) ? '5G' : /LTE|4G/.test(x.rat) ? '4G' : esc(x.rat), esc(x.band || '-'), x.arfcn, x.pci, neg(x.rsrp) + ' dBm']), { none: nb.on ? '正在扫描，约 30 秒后查看' : '打开扫描后显示' }) : reading('nbr'), { sub: '持续扫描，使用后请关闭', r: nb ? sw('stnbr', nb.on, '扫描周边小区') : '' })}</div></div>`);
  }
};
Object.assign(DO, {
  finding() { X.v.finding = !X.v.finding; if (X.v.finding) PAGES.signal.find = []; paint(); },
  async stlock(k) { if (await sure('锁定此基站', '将短暂断网。锁定后只连接该基站，更换地点可能无信号，需返回此处解除。', '锁定')) job('正在锁定', () => statPost('lock', { key: +k }), '已锁定，正在重新连接'); },
  unlockcell: () => job('正在解除锁定', () => control('cell.unlock_all'), '已解除锁定'),
  stnbr: () => job('正在保存', () => statPost('nbr', { on: !X.nbr.on }), X.nbr.on ? '已停止扫描' : '开始扫描'),
});

/* ------------------------------------------------------------ 测速 */
const spRun = () => X.dev?.job?.kind === 'speed' && X.dev.job.state === 'running';
PAGES.speed = {
  need: ['speeds', 'dev'], every: 20000, tick() { if (spRun()) load.dev().catch(() => { }); },
  show() {
    const p = X.speeds, v = X.dev?.speed || {}, j = X.dev?.job || {}, run_ = spRun(); if (!p) return page('测速', '', '', card('', reading('speeds')));
    const l = p.list, on = cardsOn(), ser = [...l].reverse().slice(-60), last = i => l.find(x => x.id === SIMN[i]), o = X.v, srv = o.spsrv || 'cloudflare', mb = x => x > 0 ? x >= 100 ? x.toFixed(0) : x.toFixed(1) : '--';
    return page('测速', l.length ? `最近一次 ${when(l[0].at)}` : '尚未测速', btn('speedall', '测试所有已启用的 SIM 卡', { ic: 'speed', off: run_ }),
      `<div class="g g53"><div class="col">${card('下载速度', lines('sp', on.map(i => ({ i, n: EXN[i], v: (() => { const a = ser.filter(x => x.id === SIMN[i]).map(x => x.down); return a; })() })), k => `第 ${k + 1} 次`, { h: 190, unit: 'Mbps', none: '暂无记录', fmt: x => Math.round(x), xs: l.length ? ['早', '最近'] : [] }), { sub: '各卡最近结果，单位 Mbps', r: legend(on.map(i => [i, EXN[i]])) })}
      ${card('记录', table(['时间', '出口', { t: '下载', n: 1 }, { t: '上传', n: 1 }, { t: '延迟', n: 1 }, { t: '消耗', n: 1 }, '测试方式'], l.map(x => [when(x.at), exOf(x.id), `<b>${x.down}</b>`, x.up, x.ping + ' ms', x.used ? gb(x.used) : '-', x.sched ? '定时' : '手动']), { min: 540 }), { sub: '速度单位 Mbps，最多保留 120 次', r: btn('exp:speeds', '导出表格', { cls: 's' }) })}</div>
      <div class="col">${card('测速', `<div style="text-align:center;padding:6px 0 12px"><div class="dim">${run_ ? ({ ping: '延迟', up: '上传' }[v.stage] || '下载') : '下载'}</div>${num(mb(run_ && v.stage === 'ping' ? v.ping : run_ && v.stage === 'up' ? v.up : v.down), run_ && v.stage === 'ping' ? 'ms' : 'Mbps')}<div class="dim sm">${run_ ? esc(j.step || '正在准备') : v.at ? `上传 ${mb(v.up)} Mbps，延迟 ${Math.round(v.ping)} ms${v.node || v.colo ? '，' + esc(v.node || COLO[v.colo] || v.colo) : ''}` : '未检测'}</div></div>${run_ ? bar(j.percent) : ''}`
        + kvs(kv('测试 SIM 卡', pickl('vset:spl', [['', '按当前线路'], ...on.map(i => [SIMN[i], EXN[i]])], o.spl || '', '测试 SIM 卡')), kv('服务器', pickl('vset:spsrv', [['cloudflare', 'Cloudflare'], ['taier', '全球网测（国内节点）']], srv, '服务器')), swr('splite', '省流量', o.spfull ? '最多消耗 240 MB' : '最多消耗 60 MB，高速网络下结果偏低', !o.spfull)) + `<div style="margin-top:12px">${run_ ? btn('spstop', '停止', { cls: 'w', free: 1 }) : btn('spgo', '开始', { cls: 'fill w' })}</div>`, { sub: '境内 SIM 卡建议使用全球网测' })}
      ${card('上次结果', on.map(i => { const x = last(i); return kv(ex(i), x ? `${x.down} / ${x.up} Mbps` : '-', x ? `延迟 ${x.ping} ms，${when(x.at)}` : '尚未测速'); }).join(''), { sub: '下载 / 上传' })}
      ${card('定时测速', kvs(swr('stsched', '每天自动测速', '各张已启用的 SIM 卡，省流量模式', p.sched.on), kv('测速时间', pickl('sthour', [2, 3, 4, 5, 6].map(h => [h, h + ':00']), p.sched.hour, '测速时间'))))}</div></div>`);
  }
};
DO.spstop = () => post('/dev/stop').catch(() => { }); DO.spstop.free = 1;
const spOne = async id => { await devPost('speed', { ...(id ? { id } : {}), on: !X.v.spfull, server: X.v.spsrv || 'cloudflare' }); await follow(load.dev, () => ({ running: spRun(), step: (id ? cardName(id) + '：' : '') + (X.dev.job.step || '正在测速'), error: X.dev.job.state === 'failed' ? X.dev.job.error : '' }), 180000, () => post('/dev/dismiss')); };
Object.assign(DO, {
  vset(k, v) { X.v[k] = v; pgTop(); paint(); }, splite() { X.v.spfull = !X.v.spfull; paint(); },
  spgo: () => job('正在测速', () => spOne(X.v.spl), '测速完成'),
  speedall: async () => { const l = [0, 1, 2].filter(i => use(line(i)) && !sim(i).none); if (await sure('测试所有 SIM 卡', `共 ${l.length} 张，${X.v.spfull ? '每张最多消耗 240 MB' : '每张最多消耗 60 MB'} 流量。`, '开始')) job('正在测速', async () => { for (const i of l) await spOne(SIMN[i]); }, '全部测试完成'); },
  stsched: () => job('正在保存', () => statPost('sched', { on: !X.speeds.sched.on }), '已保存'), sthour: h => job('正在保存', () => statPost('sched', { hour: +h }), '已保存'),
});

/* ------------------------------------------------------------ 连接记录 */
const hostOf = d => String(d || '').replace(/:\d+$/, ''), isIp = h => /^[\d.]+$/.test(h) || h.includes(':');
const siteOf = h => { if (isIp(h)) return h; const p = h.split('.'); return p.length > 2 && /^(com|net|org|gov|edu|co|ac)$/.test(p[p.length - 2]) && p[p.length - 1].length === 2 ? p.slice(-3).join('.') : p.slice(-2).join('.'); };
PAGES.conns = {
  need: ['conns', 'rp'], every: 3000,
  show() {
    const c = X.v.stop ? X.v.held : X.conns; if (!c) return page('连接记录', '', '', card('', reading('conns')));
    if (!c.on) return page('连接记录', '每条连接的出口', '', card('', blank('list', '当前未按目的地分流', '分流选择“按目的地”后，显示每条连接的出口。', btn('go:split', '前往设置'))));
    const w = X.v.cw || '', dv = X.v.cd || '', nm = x => x.device || devName(x.mac, x.ip), ds = [...new Set(c.conns.map(nm))], l = c.conns.filter(x => (!w || (w === 'no' ? /拒绝$/.test(x.via) || !x.ok : String(viaIdx(x.via)) === w)) && (!dv || nm(x) === dv)), k = X.v.ck, s = c.conns.find(x => x.t + x.dst === k);
    return page('连接记录', '每条连接的出口', tag(`${c.active} 条活动连接`, 'ok') + btn('cstop', X.v.stop ? '继续刷新' : '暂停刷新', { ic: 'pause', free: 1 }),
      `<div class="r wrap">${seg('v:cw', [['', '全部'], ...[0, 1, 2, 3].map(i => [i, EXN[i]]), ['no', '未连接']], w)}${pickl('vset:cd', [['', '全部设备'], ...ds.map(d => [d, d])], dv, '设备')}</div><div class="${s ? 'g g53' : ''}">${card('', table(['时间', '设备', '目标', '命中规则', '出口', { t: '流量', n: 1 }], l.map(x => ({ a: 'v:ck:' + x.t + x.dst, on: x.t + x.dst === k, c: [hm(x.t) + ':' + p2(D(x.t).getSeconds()), esc(nm(x)), `<b style="overflow-wrap:anywhere">${esc(hostOf(x.dst))}</b>${x.net === 'UDP' ? '<span class="sub">UDP</span>' : ''}`, `<span class="sm">${esc(x.rule)}</span>`, x.ok ? viaHtml(x.via) : '<span class="bad">未连接</span>', x.live ? gb(x.up + x.down) : '<span class="dim">已结束</span>'] })), { min: 680, none: '没有符合条件的连接' }))}
      ${s ? card('命中说明', `<div class="step"><span>1</span><div><b>设备 ${esc(nm(s))}</b><span class="sub">${esc(s.ip)}</span></div></div><div class="step"><span>2</span><div><b style="overflow-wrap:anywhere">${isIp(hostOf(s.dst)) ? '直接连接 IP' : '识别网址'} ${esc(hostOf(s.dst))}</b><span class="sub">${s.net}，端口 ${esc(String(s.dst).split(':').pop())}</span></div></div><div class="step"><span>3</span><div><b>${esc(s.rule)}</b><span class="sub">${s.index > 0 ? `前面 ${s.index} 条均未命中` : ''}</span></div></div><div class="step"><span>4</span><div>${s.ok ? `出口 ${viaHtml(s.via)}` : '<b class="bad">未连接</b>'}<span class="sub">${esc(s.ok ? s.via : s.error)}</span></div></div><div class="acts" style="margin-top:14px">${btn('crule', '为此网址添加规则', { cls: 's fill', free: 1 })}</div>`, { r: `<button type="button" class="ib" data-a="v:ck:" aria-label="收起">${ic('close')}</button>` }) : ''}</div><div class="note">仅保存在内存中，重新启动后清除。点按连接查看命中说明。</div>`);
  }
};
DO.cstop = () => { X.v.stop = !X.v.stop; X.v.held = X.conns; paint(); }; DO.cstop.free = 1;
DO.crule = () => { const s = X.conns.conns.find(x => x.t + x.dst === X.v.ck) || X.v.held?.conns.find(x => x.t + x.dst === X.v.ck); if (!s) return; const h = hostOf(s.dst), ip = isIp(h); X.draft = { type: ip ? h.includes(':') ? 'IP-CIDR6' : 'IP-CIDR' : 'DOMAIN-SUFFIX', value: ip ? h + (h.includes(':') ? '/128' : '/32') : siteOf(h), to: X.rp?.groups[0]?.name || 'DIRECT' }; X.v.rule = 'new'; open('rules'); }; DO.crule.free = 1;

/* ------------------------------------------------------------ 流量月报 */
PART.month = {
  need: ['month'], every: 60000, pick(k) { if (k === 'm') { X.month = null; paint(); need('month'); } },
  show() {
    const o = X.month; if (!o) return page('流量月报', '', '', card('', reading('month'))); const tot = o.down + o.up, y = m => `${m % 100} 月`, diff = (a, b) => b > 0 ? `比上月${a >= b ? '多' : '少'} ${Math.abs(Math.round((a - b) * 100 / b))}%` : '上月无数据', outs = o.cards.reduce((a, c) => a + c.outs, 0);
    const last = o.current ? o.gone : o.days;
    return page('流量月报', `${Math.floor(o.month / 100)} 年 ${o.month % 100} 月${o.current ? '，尚未结束' : ''}`, (o.months.length > 1 ? pickl('v:m', o.months.map(m => [m, `${Math.floor(m / 100)} 年 ${y(m)}`]), o.month, '选择月份') : '') + btn('print', '导出 PDF', { ic: 'doc', free: 1 }),
      `<div class="g g4 same">${stat('合计', ...gbp(tot), `${diff(tot, o.prev_total)}，日均 ${gb(o.avg)}`)}${o.cards.map((c, i) => `<section class="card"><div class="r sb">${ex(i)}</div><div style="margin:6px 0 2px">${num(...gbp(c.down + c.up), 'm')}</div><div class="dim sm">${diff(c.down + c.up, c.prev)}</div></section>`).join('')}</div>
      ${parts('month', [['day', '每天', `<div class="g g53">${card('每天', columns('md', o.daily.slice(0, last).map(d => ({ t: `${o.month % 100} 月 ${d[0]} 日`, v: [[4, d[1] + d[2], '三张卡合计']] })), { h: 190, div: Math.max(...o.daily.map(d => d[1] + d[2])) >= GIB ? GIB : 1048576, xs: ['1 日', last + ' 日'] }), { sub: `单位 ${Math.max(...o.daily.map(d => d[1] + d[2])) >= GIB ? 'GB' : 'MB'}` })}
      ${card('当月变化', kvs(kv('用量最高日', o.peak > 0 ? `${o.month % 100} 月 ${o.peak_day} 日` : '-', o.peak > 0 ? gb(o.peak) : ''), kv('用量最高设备', esc(o.devices[0]?.name || '-'), o.devices[0] ? gb(o.devices[0].down + o.devices[0].up) : ''), kv('用量最高网站', esc(o.sites[0]?.name || '-'), o.sites[0] ? gb(o.sites[0].down + o.sites[0].up) : ''), kv('断线', outs ? outs + ' 次' : '无断网记录', o.cards.map((c, i) => c.outs ? `${EXN[i]} ${c.outs} 次，共 ${c.out_min} 分钟` : '').filter(Boolean).join('；')), kv('测速平均', o.cards.map((c, i) => c.tests ? `${EXN[i]} ${Math.round(c.sp_down)}` : '').filter(Boolean).join('，') || '未测速', '单位 Mbps')))}</div>`], ['top', '设备与网站', `<div class="g g2">${card('设备', table(['设备', { t: '流量', n: 1 }, { t: '占比', n: 1 }], o.devices.map(d => [`<b>${esc(d.name || d.mac)}</b>`, gb(d.down + d.up), Math.round(d.share) + '%'])))}${card('网站', table(['网站', { t: '流量', n: 1 }], o.sites.map(d => [`<b>${esc(d.name)}</b>`, gb(d.down + d.up)])))}</div>`]])}`);
  }
};
DO.print = () => { X.printing = 1; paint(); print(); X.printing = 0; paint(); };     /* 打印时不分页 */
tabbed('traffic', [['traffic', '流量明细'], ['month', '月报']]);

/* ------------------------------------------------------------ 数据管理 */
const STORE = [['cards', '各卡流量', '15 秒', '按小时保留 2 天，按天保留 400 天', '原厂计数，含硬件转发', 1], ['devices', '各设备流量', '1 分钟', '64 台，每台保留 62 天', '系统连接表', 1], ['sites', '各网站流量', '1 分钟', '所有设备共 120 个', 'DNS 解析记录，不记录内容', 1], ['quality', '延迟和丢包', '1 分钟', '1 天', '各卡单独连接公共服务器', 0], ['outages', '断网记录', '每次', '200 次', '根据延迟和丢包推算', 1], ['signal', '信号', '1 分钟', '1 天，5 分钟平均值保留 7 天', '基带', 0], ['cells', '已连接基站', '每次切换', '60 个', '基带', 1], ['speeds', '测速', '每次', '120 次', 'Cloudflare 或全球网测', 1]];
const FN = { 'stats.json': '流量、质量、信号、测速', 'ledger.json': '各张 SIM 卡用量', 'care.json': '上网时间和拦截设置', 'lan.json': '各设备出口和限速', 'config.json': '基本设置', 'admin.json': '管理后台设置', 'admin-ip.json': '出口地址历史', 'proxy/rules.json': '分流规则', 'proxy/proxy.json': '代理设置', 'logs/events.log': '事件日志', block: '拦截名单', backups: '备份' };
PAGES.store = {
  need: ['store', 'sum'], every: 30000,
  show() {
    const d = X.store; if (!d) return page('数据管理', '', '', card('', reading('store'))); const f = d.space[0], st = d.files.find(x => x.name === 'stats.json');
    return page('数据管理', '记录内容和保留时长', btn('expall', '全部导出', { ic: 'save' }),
      `<div class="g g3">${stat('占用空间', ...gbp(d.files.reduce((a, x) => a + x.size, 0)), f ? `可用空间 ${gb(f.free)}` : '')}${stat('最早记录', X.sum?.cards[0]?.since ? `${D(X.sum.cards[0].since).getMonth() + 1} 月 ${D(X.sum.cards[0].since).getDate()} 日` : '-', '', X.sum?.cards[0]?.since ? long(Date.now() / 1000 - X.sum.cards[0].since) : '')}${stat('上次写入', st ? hm(st.at) : '-', '', '每 3 小时写入一次闪存')}</div>
      ${card('数据类型', table(['数据', '记录频率', '保留时长', '数据来源', { t: '', n: 1 }], [...STORE.map(x => [`<b>${x[1]}</b>`, x[2], x[3], x[4], lnk('exp:' + x[0], '导出') + (x[5] ? lnk('clear:' + x[0], '清除', 'bad') : '')]), ['<b>连接记录</b>', '实时', '不保存，重新启动后清除', '分流引擎', go('conns', '打开')]], { min: 760 }), { sub: '全部保存在设备上，不外传' })}
      <div class="g g2">${card('存储位置', d.files.map(x => kv(`<span class="mono">${esc(x.name)}</span>`, gb(x.size), esc(FN[x.name] || ''))).join(''), { sub: esc('/data/topflow_ui') })}${card('隐私', kvs(kv('网站', '仅记录网址和字节数', '不记录访问内容'), kv('DNS 查询记录', '仅保存在内存中', '最近 200 条，见 DNS 解析页')) + `<div style="margin-top:14px">${btn('go:api', '供其他程序读取数据', { free: 1 })}</div>`)}</div>`);
  }
};
DO.expall = () => job('正在导出', async () => { for (const k of Object.keys(EXPS)) { const r = await get('/stats/export?what=' + k, 25000); if (r.csv?.split('\n').filter(Boolean).length > 1) { save(`topflow-${EXPS[k]}-${today8()}.csv`, '\ufeff' + r.csv, 'text/csv'); await wait(400); } } }, '已导出，浏览器可能询问是否下载多个文件');
