'use strict';
/* 总览和功能层。SPDX-License-Identifier: MIT */

/* ------------------------------------------------------------ 总览 */
const speedChart = (id, h) => { const n = X.times?.length || 0, f = k => X.times?.[k] ? hm(X.times[k] / 1000) + ':' + p2(new Date(X.times[k]).getSeconds()) : ''; return lines(id, [0, 1, 2].map(i => ({ i, n: EXN[i], v: X.hist[i] })), f, { h, floor: 1, unit: 'Mbps', label: '三张卡的下载速度', xs: n ? [f(0).slice(0, 5), '当前'] : [] }); };
/* 一台设备自己选的走法。k：'' 跟着分流，'rule' 在规则里设的，其他就是去处 */
const pickOf = mac => X.sp?.devices.find(d => low(d.mac) === low(mac));
const devOff = d => d.cut ? '未连接，已断网' : '未连接，跟随分流';
const egressOf = mac => { const d = pickOf(mac); return d ? { k: d.rule != null ? 'rule' : d.to, html: wayHtml(d.to) + (d.waiting ? `<span class="sub">${devOff(d)}</span>` : ''), d } : { k: '', html: '<span class="dim">跟随分流</span>' }; };
/* 总览上的“现在怎么走”：跟分流页同一份数据 */
function wayNow() {
  const s = X.sp; if (!s) return reading('sp');
  if (s.mode === 'none') return blank('split', '当前未分流', s.proxy_on ? '跟随代理：国内直连，国外使用节点。' : '均使用主卡，或聚合后的多张卡。', btn('go:split', '前往设置'));
  if (s.mode === 'share') return s.share.on ? [0, 1, 2].map(i => `<div class="kv" style="display:block"><div class="r sb" style="margin-bottom:6px">${ex(i)}<b>${n0(s.share.weights[i])}%</b></div>${bar(s.share.weights[i], i)}</div>`).join('') + `<div class="note">${s.share.mode === 2 ? '每台设备固定使用一张卡。' : '每条连接分配到一张卡，速度快的卡分配更多。'}</div>` : blank('split', '当前未分流', esc(s.share.why || '正在检测各卡质量'));
  return s.kinds.filter(k => k.main || k.to).slice(0, 6).map(k => `<div class="kv"><div style="flex:1"><b>${esc(k.name)}</b></div>${ic('arrow', 16, 'dim')}<div style="flex:1.4;text-align:left">${k.now ? wayHtml(k.now) : k.id === 'ai' && !k.to ? '跟随国外' : k.to === 'own' ? esc(k.text) : wayHtml(k.waiting ? '' : k.to)}<span class="sub">${esc(kindThen(k))}</span></div></div>`).join('');
}
PAGES.home = {
  need: ['dev', 'sum', 'sp', 'rp', 'px', 'care', 'rankt', 'qual', 'sys', 'ips', 'log', 'speeds'], every: 12000,
  show() {
    const c = [0, 1, 2].map(sim), on = c.filter(x => x.on).length, have = c.filter(x => !x.none).length, a = alerts(), nd = node(), r = X.rp, st = X.sum, b = X.care?.block, y = X.sys, out = X.qual?.outages || [], dv = X.rankt?.devices || [];
    const ev = [...out.slice(0, 3).map(o => ({ t: o.start, i: o.going ? 'warn' : 'check', a: `${cardName(o.id)} ${o.going ? '中断中，未恢复' : '断线 ' + long(o.end - o.start) + '，已恢复'}`, b: `${when(o.start)}，${o.why}` })), ...(X.log?.log || []).slice(0, 6).map(l => ({ t: l.t, i: 'list', a: l.text, b: when(l.t) }))].sort((x, z) => z.t - x.t).slice(0, 5);
    const ips = lastIps(), aiGroup = r?.groups?.find(g => /AI/i.test(g.name));
    return page('总览', `${new Date().getHours() < 12 ? '上午' : '下午'} ${new Date().getHours() % 12 || 12}:${p2(new Date().getMinutes())}，已运行 ${long(n0(S.system?.uptime))}`, (have ? tag(on === have ? `${have} 张卡均在线` : `${have} 张卡，${on} 张在线`, on === have ? 'ok' : 'warn', on === have ? 'check' : 'warn') : '') + btn('go:speed', '测速', { ic: 'speed', free: 1 }) + btn('redial', '重新拨号', { ic: 'refresh' }),
      a.map(([t, p]) => `<div class="alert">${ic('warn')}<div>${esc(t)}</div>${go(p, '查看')}</div>`).join('')
      + `<div class="g g4 same">${c.map(x => card('', `<div class="r wrap">${ex(x.i)}<span class="dim">${esc(roleOf(x.i))}</span></div><div class="r sb" style="align-items:flex-end;margin-top:8px"><div>${num(x.v < 0 ? neg(x.v) : '--', 'dBm')}</div>${sigbars(x.lv, x.i, 28)}</div><div class="dim sm opr">${x.none ? '未安装 SIM 卡' : `${x.opx}<span>${esc([[x.type, x.band].filter(Boolean).join(' '), x.rtt ? x.rtt + ' ms' : '', x.on ? '' : x.st].filter(Boolean).join('，'))}</span>`}</div><div class="r sb sm" style="margin:12px 0 7px"><span class="dim">本期</span><span><b>${gb(x.used)}</b>${x.plan ? ` / ${gb(x.plan)}` : ''}${x.acc?.known ? ' ' + lnk('plan:' + x.i, x.plan ? '编辑' : '设置套餐') : ''}</span></div>${x.plan ? bar(x.used * 100 / x.plan, x.i, x.used >= x.plan) : ''}`)).join('')}
      ${card('', `<div class="r wrap">${ex(3)}<span class="dim">${nd ? '备用出口' : ''}</span></div><div style="margin-top:8px">${num(nd?.ms > 0 ? nd.ms : '--', 'ms')}</div><div class="dim sm">${esc(nd ? nd.name : X.px ? X.px.on ? '正在连接' : '已关闭' : '正在载入')}${nd && X.px.out?.now ? `，经${outText(X.px.out.now)}出站` : ''}</div><div class="r sb sm" style="margin:12px 0 7px"><span class="dim">节点</span><b>${X.px?.nodes?.length || 0} 个</b></div>${bar(nd ? 100 : 0, 3)}`)}</div>
      ${parts('home', [['line', '线路', `<div class="g g74 same">${card('下载速度', speedChart('hs', 215), { sub: '自打开网页起', r: legend(c.map(x => [x.i, EXN[x.i], rate(x.rx)])) })}
      ${card('当前线路', wayNow(), { sub: X.sp?.mode === 'kind' ? `今天命中 ${big(X.sp.hits)} 次` : '', r: X.sp ? go('split', '编辑') : '' })}</div>`], ['use', '用量', `<div class="g g74 same">${card('今天设备用量排行', table(['设备', '出口', '', { t: '今天', n: 1 }], dv.slice(0, 5).map(d => [`<b>${esc(d.name || d.mac)}</b>`, egressOf(d.mac).html, `<div style="width:120px">${bar((d.down + d.up) * 100 / (dv[0].down + dv[0].up || 1), 4)}</div>`, `<b>${gb(d.down + d.up)}</b>`]), { none: '暂无数据，请稍后查看' }), { r: go('devices', `全部 ${S.clients?.list?.length || 0} 台`) })}
      ${card('动态', ev.length ? ev.map(e => `<div class="kv" style="justify-content:flex-start;align-items:flex-start"><span class="${e.i === 'warn' ? 'warn' : e.i === 'check' ? 'ok' : 'dim'}" style="margin-top:2px">${ic(e.i)}</span><div style="text-align:left"><b>${esc(e.a)}</b><span class="sub">${esc(e.b)}</span></div></div>`).join('') : blank('check', '近期无异常事件'), { r: go('quality/out', '断网记录') })}</div>`], ['ip', '出口', card('出口的公网地址', table(['出口', '公网 IP', '地区', '所在机房', '使用此出口的网站', { t: '上次检查', n: 1 }], [0, 1, 2, 3].filter(i => i === 3 ? nd || ips[3] : !c[i].none).map(i => [ex(i), ips[i] ? `<span class="mono">${esc(ips[i].ip)}</span>` : '<span class="dim">未检测</span>', esc(ccName(ips[i]?.loc)), esc(ips[i]?.colo ? (COLO[ips[i].colo] || ips[i].colo) : '-'), esc(roleOf(i) || '-'), ips[i] ? when(ips[i].seen) : '-']), { min: 640 }), { sub: aiGroup ? 'AI 出口，建议地址保持不变' : '', r: go('myip', '全部检测') })], ['all', '概况', `<div class="g g3 same">${card('分流与设备', kvs(kv('分流', X.sp ? { none: '不分流', kind: '按目的地', share: '均衡' }[X.sp.mode] : '-'), kv('代理节点', X.px?.on ? `已打开，${X.px.nodes?.length || 0} 个节点` : '已关闭'), kv('广告拦截', b?.on ? `今天拦截 ${big(b.today)} 次` : '已关闭'), kv('上网时间', `已管理 ${(X.care?.devices || []).filter(d => d.set).length} 台设备`)), { r: go('split', '前往分流') })}
      ${card('蜂窝网络', kvs(...c.filter(x => !x.none).map(x => kv(ex(x.i, EXN[x.i] + ' 可用率'), x.avail != null ? trim0(x.avail.toFixed(1)) + '%' : '-')), kv('最近测速', X.speeds?.list?.[0] ? `${X.speeds.list[0].down} Mbps，${when(X.speeds.list[0].at)}` : '尚未测速'), kv('本月合计', st ? gb(two(st.all.month)) : '-')), { r: go('traffic', '查看用量') })}
      ${card('系统', kvs(kv('处理器', y ? Math.round(y.cpu) + '%' : '-'), kv('内存', y ? `${gb(y.mem_total - y.mem_avail)} / ${gb(y.mem_total)}` : '-'), kv('活动连接', y?.conns >= 0 ? big(y.conns) + ' 条' : '-'), kv('服务', y ? `${y.services.filter(s => s.count).length} 个运行中` : '-'), kv('上次备份', X.care?.backups?.[0] ? when(X.care.backups[0].at) : '暂无')), { r: go('system', '查看系统') })}</div>`]])}`);
  }
};
/* 每个出口最后一次看到的地址 */
const lastIps = () => { const o = {}; for (const x of X.ips?.list || []) o[x.way] = { ...x, seen: X.ips.checked?.[x.way] || x.t }; return o; };

/* ------------------------------------------------------------ SIM 卡 */
const MODES = [['4G_AND_5G', '自动'], ['Only_5G', '仅 5G SA'], ['LTE_AND_5G', '仅 5G NSA'], ['Only_LTE', '仅 4G']];
const BANDS = { sa: ['5G SA', 'sa_bands', 'nr_sa', 'band.set_nr_sa', 'n', 'nr_sa_supported_bands'], nsa: ['5G NSA', 'nsa_bands', 'nr_nsa', 'band.set_nr_nsa', 'n', 'nr_nsa_supported_bands'], lte: ['4G', 'lte_bands', 'lte', 'band.set_lte', 'B', 'lte_supported_bands'] };
const nums = s => String(s || '').split(',').map(Number).filter(Boolean), bandNow = k => nums(S.net[BANDS[k][1]]), bandAll = k => S.net.band_capabilities?.[BANDS[k][2]] || nums(S.net[BANDS[k][5]]);
const locked = s => /[1-9]/.test(s || '');
const esName = p => p?.nickname || p?.name || p?.provider || '未命名';
const esn = () => EXN[X.esl || 0], esjl = () => Math.max(0, SIMN.indexOf(X.esim?.job?.line));       /* 看的卡，正在操作的卡 */
const esRun = () => ['running', 'confirm'].includes(X.esim?.job?.state);
PAGES.sim = {
  need: ['dev', 'sim', 'esim', 'rp', 'sum', 'sp'], every: 9000,
  tick() { if (esRun()) load.esim().then(() => { const j = X.esim.job, t = { notify: '通知已发送', forget: '通知已移除' }[j.kind]; if (j.state === 'done' && t) toast(t); paint(); }).catch(() => { }); },
  show() {
    const t = X.dev?.tune, d = X.dev, fo = X.sum?.failover || {};
    return page('SIM 卡', '5G 卡槽为卡 1，4G 卡槽为卡 2、卡 3', btn('redial', '重新拨号', { ic: 'refresh' }),
      parts('sim', [['card', 'SIM 卡', `<div class="g g3 same">${[0, 1, 2].map(i => { const c = sim(i), l = line(i); return card('', `<div class="r sb"><div class="r">${ex(i)}<span class="dim">${esc(roleOf(i))}</span></div>${tag(c.st, c.on ? 'ok' : c.none ? '' : 'warn')}</div><div class="r sb" style="margin:8px 0 2px;align-items:flex-end"><div>${num(c.v < 0 ? neg(c.v) : '--', 'dBm')}</div>${sigbars(c.lv, i)}</div><div class="dim sm opr" style="margin-bottom:12px">${c.none ? '未安装 SIM 卡' : `${c.opx}<span>${esc(c.type)}</span>`}</div>
        <div class="g g4 keep" style="gap:8px;margin-bottom:8px">${[['SINR', c.sinr != null ? neg(c.sinr) + ' dB' : '-'], ['RSRQ', c.rsrq != null ? neg(c.rsrq) + ' dB' : '-'], ['频段', c.band || '-'], ['PCI', c.v < 0 ? c.pci : '-']].map(([k, v]) => `<div><span class="sub">${k}</span><b>${esc(v ?? '-')}</b></div>`).join('')}</div>
        ${kvs(kv('SIM 卡类型', X.sim ? seg('slot:' + i, [[0, '实体卡'], [1, '内置卡']], X.sim[i], EXN[i] + ' SIM 卡类型') : '-'), l ? swr('card:' + i, '启用此号码', '', l.card !== false) : '', l ? swr('line:' + i, '蜂窝数据', l.card === false && l.on ? '启用此号码后恢复' : '', use(l)) : '', c.acc?.known ? kv('本期流量', `${gb(c.used)}${c.plan ? ` / ${gb(c.plan)}` : ''} ${lnk('plan:' + i, c.plan ? '编辑' : '设置套餐')}`) : '')}`); }).join('')}</div>
      <div class="note" style="margin:-4px 2px 0">停用号码后，此 SIM 卡无法上网，也无法接收短信。关闭蜂窝数据后，仍可接收短信。重新启动后设置保留。</div>`], ['mobile', '蜂窝数据选项', `<div class="g g2">${card('漫游与网络', kvs(swr('roam', '数据漫游', S.net.roaming === 'Roaming' ? '正在漫游' + (roamOn(0) ? `（${roamOn(0)}）` : '') : '漫游流量可能会产生额外费用', S.net.roaming_allowed === 1), kv('网络选择', btn('netscan', '搜索网络', { cls: 's' }), '默认自动选择运营商'), kv('蜂窝数据网络', btn('apn', '编辑', { cls: 's' }), 'APN，可正常上网时无需更改')))}</div>`], ['net', '网络模式与频段', `<div class="g g2">${card('卡 1 网络模式', seg('mode', MODES, S.net.net_select === 'WL_AND_5G' ? '4G_AND_5G' : S.net.net_select, '网络模式') + `<div style="margin-top:12px">${kvs(...Object.keys(BANDS).map(k => { const n = bandNow(k), a = bandAll(k), free = !n.length || n.length >= a.length; return kv(BANDS[k][0] + ' 频段', `${free ? '不限' : n.map(b => BANDS[k][4] + b).join('、')} ${lnk('band:' + k, '编辑')}`); }))}</div>` + `<div class="acts" style="margin-top:12px">${btn('resetband', '恢复自动选频', { cls: 's' })}</div>`)}
      ${card('信号优化', (t?.tried?.length ? table(['频段', { t: '信号', n: 1 }, { t: '干扰', n: 1 }], t.tried.map(x => [`<b>${t.kind === 'lte' ? 'B' : 'n'}${x.band}</b> ${x.best ? tag('最佳', 'ok') : ''}`, x.ok ? neg(x.rsrp) + ' dBm' : '无服务', x.ok ? neg(x.snr) + ' dB' : '-'])) : '<div class="note">尚未优化。更换地点后可重新查找。</div>'), { sub: t?.locked ? `当前仅使用 ${t.kind === 'lte' ? 'B' : 'n'}${t.locked}` : '逐一测试频段并锁定最快频段，期间断网 2 至 3 分钟', r: btn('tune', t?.tried?.length ? '重新查找' : '开始查找', { cls: 's' }) + (t?.locked ? btn('untune', '恢复全部频段', { cls: 's' }) : '') })}</div>`], ['multi', '聚合与断线切换', `<div class="g g2"><div class="col">${d ? card('链路聚合', kvs(swr('agg', '链路聚合', '多张卡合并使用，每张均需打开', d.bonded >= 0 ? d.bonded === 1 : S.aggregation?.enabled))) : ''}
      ${card('断线切换', X.sum ? kvs(swr('stfo', '卡 1 异常时自动切换', '连续 3 分钟异常时切换，恢复后切回', fo.on), ...(fo.on && fo.cards ? fo.cards.slice(1).map((c, i) => swr('stsub:' + (i + 1), EXN[i + 1] + ' 可作备用', esc(c.why), c.use)) : []), kv('当前线路', fo.line >= 0 ? `使用 ${ex(fo.line)}` : '使用卡 1', esc(fo.why || '')), X.sp?.mode === 'kind' ? kv('分流中的顺序', go('split', '查看分流'), '国外、AI、国内断线后的出口见分流') : '') : reading('sum'))}</div>
      ${fo.cards ? card('各卡断线后', kvs(...fo.cards.map((c, i) => kv(ex(i), '', esc(c.down))))) : ''}</div>`], ['esim', 'eSIM', `${card('eSIM', `<div class="esl">${seg('esl', [0, 1, 2].map(i => [i, EXN[i]]), X.esl || 0, '选择 SIM 卡')}</div>${esimPart()}`, { sub: `切换时，${esn()} 将断开约 30 秒`, r: X.esim?.writable && !esRun() ? btn('esadd', '添加 eSIM', { ic: 'plus' }) : '' })}`]]));
  }
};
async function apnLoad(slot) {
  const card = { 201: '4G1', 101: '4G2' }[slot];
  if (card) { const j = await get('/dev/apn?card=' + card, 20000); X.apn = { slot, card, mode: !!j.on, on: j.on, auto: j.on ? '' : j.now, list: j.list.map(p => ({ id: p.id, name: p.name, apn: p.apn, user: p.user, pass: p.has_pass, auth: p.auth })) }; return; }
  const q = m => ubus('zwrt_apn_object', m, { slotId: slot }), mode = await q('get_apn_mode'), au = await q('getAutoApnList').catch(() => ({})), li = await q('getManuApnList').catch(() => ({})), on = await q('get_enabled_manu_apn_id').catch(() => ({}));
  X.apn = { slot, mode: !!n0(mode.apn_mode), on: on.profileId || '', auto: au.apnListArray?.[0]?.wanapn || '', list: (li.apnListArray || []).map(p => ({ id: p.profileId, name: p.profilename, apn: p.wanapn })) };
}
const slim = (t, s, b) => kv(`<b>${t}</b>`, b, s);
function esimPart() {
  const e = X.esim, j = e?.job || {}, K = { scan: ['正在载入', '未读取到 SIM 卡'], enable: ['正在切换', '切换失败，未切换到'], delete: ['正在删除', '删除失败'], rename: ['正在重命名', '重命名失败'], download: ['正在安装', '安装失败'], notify: ['正在发送通知', '通知发送失败'], forget: ['正在移除通知', '移除失败'] };
  if (!e) return reading('esim'); let h = '';
  if (j.state === 'running') h += `<div class="alert sel" style="margin-bottom:12px">${ic('refresh', 18, 'spin')}<div>${K[j.kind]?.[0]} ${esc(j.name || '')}<br><span>${EXN[esjl()]}，${esc(j.step || '正在准备')}，${j.percent}%</span></div>${j.can_cancel && j.kind !== 'scan' ? lnk('es:cancel', '停止') : ''}</div>`;
  if (j.state === 'confirm') return `<div class="alert sel"><div>将“${esc(j.name || '未命名')}”安装到${EXN[esjl()]}？<br><span>${opTag({ operator: j.provider })}${j.need_code ? '，需填写运营商提供的确认码' : ''}。安装后不会自动启用。</span></div></div><div class="acts" style="margin-top:14px">${btn('es:no', '取消安装')}${btn('es:yes', '安装', { cls: 'fill' })}</div>`;
  if (j.state === 'failed') h += `<div class="alert bad" style="margin-bottom:12px"><div>${K[j.kind]?.[1] || '操作失败'}<br><span>${esjl() === (X.esl || 0) ? '' : EXN[esjl()] + '：'}${esc(j.error)}</span></div>${lnk('es:dismiss', '好')}</div>`;
  if (e.card !== 'euicc') return h + ({ ordinary: slim('此卡不支持 eSIM', `将支持 eSIM 的实体卡插入${esn()} 卡槽，然后重新读取。`, btn('es:scan', '重新读取')), builtin: slim(esn() + ' 正在使用内置卡', `请先将${esn()} 切换为实体卡。`, btn('es:scan', '重新读取')), full: slim('需重新上电', esn() + ' 将断开约 30 秒。', btn('es:power', '重新上电并读取')), none: slim(esn() + ' 卡槽未插卡', '插入 SIM 卡后重新读取。', btn('es:scan', '重新读取')) }[e.card] || slim('未读取', esc(e.message) || '读取后显示卡内 eSIM。', btn('es:scan', '读取', { cls: 'fill' })));
  return h + '<div class="es">' + table(['名称', '运营商', '状态', { t: '', n: 1 }], e.profiles.map(p => [`<b style="display:inline-block;min-width:4em">${esc(esName(p))}</b>`, p.provider ? opTag({ operator: p.provider }) : '-', p.enabled ? tag('使用中', 'ok') : '<span class="dim">未启用</span>', e.writable && !esRun() ? (p.enabled ? '' : lnk('eson:' + p.iccid, '切换')) + lnk('esname:' + p.iccid, '重命名') + (p.enabled ? '' : lnk('esdel:' + p.iccid, '删除', 'bad')) : '']), { none: '此卡暂无 eSIM' }) + '</div>' + `<div class="r sb wrap" style="margin-top:12px"><span class="note">${e.free > 0 ? `剩余空间 ${Math.round(e.free / 1024)} KB` : ''}${!e.writable && e.message ? esc(e.message) : ''}</span>${lnk('es:scan', '重新读取此卡')}</div>` + noteList(e);
}
/* 下载、启用、停用、删除之后给运营商的通知：没发出的还在卡里，发过的留最近几条 */
const NOTE = { install: '下载通知', enable: '启用通知', disable: '停用通知', delete: '删除通知' }, noteName = n => n.name || (n.iccid?.length > 4 ? '尾号 ' + n.iccid.slice(-4) : '未知 eSIM');
function noteList(e) {
  if (!e.notes) return ''; const w = e.notes, d = e.sent || [], on = !esRun();
  return `<div class="r sb wrap" style="margin:18px 0 6px"><b>eSIM 通知</b>${w.length && on ? btn('esn:all', '全部发送', { cls: 's' }) : ''}</div>` + (w.length || d.length ? '<div class="es">' + table(['通知', 'eSIM', '状态', { t: '', n: 1 }], [
    ...w.map(n => [`<b>${(NOTE[n.op] || '其他').replace('通知', '')}</b>`, esc(noteName(n)), `${tag(n.why ? '发送失败' : '等待发送', 'warn')}${n.why ? `<div class="sub">${esc(n.why)}</div>` : ''}`, on ? lnk('esn:send:n' + n.seq, '发送') + lnk('esn:forget:n' + n.seq, '移除', 'bad') : '']),
    ...d.map(n => [`<b>${(NOTE[n.op] || '其他').replace('通知', '')}</b>`, esc(noteName(n)), `${tag('已发送', 'ok')}<div class="sub">${when(n.at)}</div>`, on ? lnk('esn:send:s' + n.id, '重新发送') : ''])]) + '</div>' : '')
    + `<div class="note" style="margin-top:10px">${w.length || d.length ? '下载、切换、删除 eSIM 后自动通知运营商。发送失败的通知保留在 SIM 卡内，联网后自动补发。' : '暂无通知。下载、切换、删除 eSIM 后自动通知运营商。'}</div>`;
}
const esDo = async (path, body) => { try { const l = X.esl || 0, r = await post('/esim/' + path, { ...body, line: SIMN[l] }, 12000); if (l === (X.esl || 0)) X.esim = r; } catch (e) { if (e.kind !== 'login') toast(e.message); } paint(); };
const lpaOf = t => { t = String(t || '').trim(); const m = t.match(/LPA:\s?(1\$[A-Za-z0-9.:-]+\$?[^\s"'<>&，。；]*)/i) || t.match(/^(1\$[A-Za-z0-9.-]+\.[A-Za-z0-9.-]+\$[^\s"'<>&]*)$/); return m ? 'LPA:' + m[1] : ''; };
const SRC = ['实体卡', '内置卡'];
Object.assign(DO, {
  async redial() {
    if (await sure('重新拨号', '卡 1 将短暂断开，公网地址可能变更。', '重新拨号')) devJob('正在重新拨号', 'redial', {}, '已重新拨号');
  },
  async slot(i, w) {
    i = +i; w = +w; if (X.sim?.[i] === w) return; if (i === esjl() && esRun()) return toast('正在操作 eSIM，完成后再切换');
    if (!await sure(`${EXN[i]} 切换为${SRC[w]}`, '此卡将短暂断开。', '切换')) return;
    job(`正在把 ${EXN[i]} 切换为${SRC[w]}`, async () => { let bad = 0; try { await ubus('zwrt_zte_mdm.api', i ? 'sub_modem_switch_slot' : 'sim_switch_slot', i ? { sub_modem_num: i === 1 ? 1 : 0, sub_modem_slot: w } : { slot: w }); } catch (e) { bad = 1; } for (let k = 0; k < (bad ? 4 : 12); k++) { await wait(1300); await load.sim().catch(() => { }); if (X.sim?.[i] === w) return; } throw new Fail(bad ? `${EXN[i]} 切换失败，设备拒绝该设置` : `${EXN[i]} 切换未完成，请稍后查看`); }, `${EXN[i]} 已切换为${SRC[w]}`);
  },
  async line(i) { const l = line(+i), n = EXN[i]; if (!l || (l.on && !await sure(`关闭 ${n} 蜂窝数据`, '停用该卡流量，短信正常接收。仅剩一张卡时聚合同时关闭。重新启动后保持。', '关闭'))) return; devJob(`正在${l.on ? '关闭' : '打开'} ${n} 蜂窝数据`, 'line', { id: l.id, on: !l.on }, `${n} 蜂窝数据已${l.on ? '关闭' : '打开'}`); },
  async card(i) { const l = line(+i), n = EXN[i]; if (!l) return; const on = l.card !== false; if (on && !await sure(`关闭 ${n}`, '断网，且无法接收短信' + (i ? '' : '，不显示信号，无法搜索网络') + '。重新启动后保持。', '关闭')) return; devJob(`正在${on ? '关闭' : '打开'} ${n}`, 'card', { id: l.id, on: !on }, `${n} 已${on ? '关闭' : '打开'}`); },
  async mode(v) { const m = MODES.find(x => x[0] === v)[1]; if (!await sure('切换为' + m, ({ Only_5G: '无 5G SA 信号时断网。', Only_LTE: '省电，网速较慢。' }[v] || '') + '切换时短暂断网。', '切换')) return; job('正在切换', () => control('network.set_mode', { mode: v }), '已切换为' + m); },
  async band(k) {
    const all = bandAll(k), on = new Set(bandNow(k).length ? bandNow(k) : all), p = BANDS[k][4];
    const r = await sheet({ title: `选择频段 ${BANDS[k][0]} 频段`, text: '选中频段无信号时将断网。全选即为不限。', html: `<div class="chips" id="bandp" style="margin-bottom:14px">${all.map(b => `<button type="button" data-b="${b}" class="${on.has(b) ? 'on' : ''}">${p}${b}</button>`).join('')}</div><button type="button" class="lnk" id="banda">全选</button>`, yes: '保存', check: () => document.querySelector('#bandp .on') ? '' : '至少选择一个频段', ...(setTimeout(() => { const g = $('#bandp'); if (!g) return; g.onclick = e => { if (e.target.dataset.b) e.target.classList.toggle('on'); window._bands = [...g.querySelectorAll('.on')].map(x => +x.dataset.b); }; window._bands = [...on]; $('#banda').onclick = () => { g.querySelectorAll('button').forEach(x => x.classList.add('on')); window._bands = all; }; }), {}) });
    if (r) job('正在保存', () => control(BANDS[k][3], { bands: [...window._bands].sort((a, b) => a - b).join(',') }), '频段已保存');
  },
  async resetband() { if (await sure('恢复自动选频', '三组频段均恢复为不限，同时解除小区锁定。', '恢复')) job('正在恢复', () => ubus('zte_nwinfo_api', 'nwinfo_reset_band_cell_setting'), '已恢复自动选频'); },
  async roam() { const on = S.net.roaming_allowed === 1; if (!on && !await sure('打开数据漫游', '漫游可能会产生额外费用，请先咨询运营商。', '打开')) return; job('正在保存', () => control('cellular.set', { roaming: on ? 0 : 1 }), on ? '数据漫游已关闭' : '数据漫游已打开'); },
  async agg() { const on = X.dev?.bonded >= 0 ? X.dev.bonded === 1 : !!S.aggregation?.enabled; if (on && !await sure('关闭链路聚合', '将短暂断网，之后每个连接仅使用一张卡。', '关闭')) return; devJob(on ? '正在关闭聚合' : '正在打开聚合', 'agg', { on: !on }, on ? '聚合已关闭' : '聚合已打开'); },
  async tune() { if (await sure('信号优化', '逐一测试频段，期间断网 2 至 3 分钟，无线局域网连接不受影响。', '开始')) devJob('正在查找最佳频段', 'tune', {}, () => X.dev?.tune?.locked ? '已找到并锁定' : '查找完成', 480000); },
  untune: () => job('正在恢复', () => devPost('untune'), '已恢复全部频段'),
  async netscan(i, again) {
    const S3 = [[0, '卡 1'], [1, '卡 2'], [2, '卡 3']], rat = { 0: '2G', 2: '3G', 7: '4G', 9: '4G', 11: '5G', 12: '5G', 13: '5G' };
    if (i == null) { const r = await sheet({ title: '网络选择', text: '手动选择后无网络时，请恢复自动。', fields: [{ k: 's', label: '选择 SIM 卡', value: '0', opts: S3.map(([v, t]) => [v, t + (X.dev?.selects?.[v]?.manual === 1 ? '，手动' : '')]) }], yes: '继续' }); if (!r) return; i = r.s; }
    i = +i; const id = ['5G', '4G1', '4G2'][i], now = () => X.dev.selects[i], d = X.dev?.selects?.[i], most = 420000, name = '卡 ' + (i + 1), long = i ? 3 : 2;
    if (again || (!d?.list?.length && d?.manual !== 1)) { if (!await sure('搜索网络', `${name} 将断开 1 至 ${long} 分钟。`, '搜索') || !await devJob(`正在搜索，约 1 至 ${long} 分钟`, 'scan', { id }, '搜索完成', most)) return; }
    const l = now().list || [], r = await sheet({ title: name + ' 运营商网络', text: '注册失败时自动恢复。', fields: [{ k: 'i', label: '网络', value: now().manual === 1 ? String(l.findIndex(n => n.state === 2)) : 'auto', radio: [['auto', '<span>自动（推荐）</span>'], ...l.map((n, i) => { const k = opLogo({ operator: n.name }, n.plmn), t = oper({ operator: n.name }, n.plmn) || n.plmn; return [i, `<span class="opc">${k ? opImg(k, t, 24) : ''}</span><span>${esc(t)}<small>${esc(`${rat[n.rat] || n.rat}，${n.plmn}${n.state === 3 ? '，此卡不可用' : n.state === 2 ? '，使用中' : ''}`)}</small></span>`]; }), ['again', `<span>${l.length ? '重新搜索' : '搜索网络'}</span>`]] }], yes: '好', check: v => l[+v.i]?.state === 3 ? '此卡无法使用此网络' : '' });
    if (!r) return; if (r.i === 'again') return DO.netscan(i, 1);
    if (r.i === 'auto') { if (now().manual === 1) devJob('正在恢复自动选网', 'pick', { id }, '已恢复自动选网', most); return; } const n = l[+r.i]; if (n && !(now().manual === 1 && n.state === 2)) devJob('正在注册到此网络', 'pick', { id, plmn: n.plmn, rat: n.rat }, '已注册到所选网络', most);
  },
  /* APN：卡 1 是系统里的列表；卡 2、卡 3 由设备上的服务保存，可以有用户名和密码 */
  async apn(slot) {
    const SL = [[1, '卡 1'], [201, '卡 2'], [101, '卡 3']]; if (!slot) { const r = await sheet({ title: '蜂窝数据网络', text: '可正常上网时无需更改。', fields: [{ k: 's', label: '选择 SIM 卡', opts: SL, value: 1 }], yes: '继续' }); if (!r) return; slot = r.s; }
    slot = +slot; if (!await job('正在载入', () => apnLoad(slot))) return; const a = X.apn, on = i => a.mode ? a.on === i : !i;
    const row = (i, t, sub, more = '') => `<div class="kv"><div><b>${esc(t)}</b><span class="sub">${esc(sub)}</span></div><div>${on(i) ? tag('使用中', 'ok') : lnk('apnuse:' + i, '使用')}${more}</div></div>`;
    sheet({ title: SL.find(x => x[0] === slot)[1] + ' 的 APN', html: `<div class="apns">${row('', '自动', a.auto || '跟随 SIM 卡')}${a.list.map(p => row(p.id, p.name || p.apn, p.apn + (p.user ? '，用户名 ' + p.user : ''), lnk('apnedit:' + p.id, '编辑') + (a.card && !on(p.id) ? lnk('apndel:' + p.id, '删除', 'bad') : ''))).join('')}</div><div class="acts" style="margin:12px 0 4px;justify-content:flex-start">${btn('apnedit', '添加 APN', { ic: 'plus' })}</div>`, yes: '', no: '关闭' });
  },
  async apnuse(i) {
    const a = X.apn; sheetClose?.(null); if (!await sure('切换 APN', a.card ? '将短暂断网。无法连接时自动恢复。' : '将短暂断网。', '切换')) return DO.apn(a.slot);
    if (a.card) return devJob('正在切换 APN', 'apn/use', { card: a.card, id: i }, 'APN 已切换');
    job('正在切换 APN', async () => { if (i) await control('apn.enable', { slot_id: a.slot, profile_id: i }); await control('apn.set_mode', { slot_id: a.slot, mode: i ? 1 : 0 }); }, 'APN 已切换');
  },
  async apnedit(i) {
    const a = X.apn, p = a.list.find(x => x.id === i) || {}, F = [{ k: 'n', label: '名称', value: p.name, hint: '选填', max: 47 }, { k: 'a', label: 'APN', value: p.apn }];
    if (a.card) F.push({ k: 'u', label: '用户名', value: p.user, hint: '选填', max: 64 }, { k: 'p', label: '密码', type: 'password', hint: p.pass ? '留空则不更改' : '选填', max: 64 }, { k: 'h', label: '认证方式', value: p.auth || 1, opts: [[1, 'PAP'], [2, 'CHAP']] });
    const r = await sheet({ title: i ? '更改 APN' : '添加 APN', text: '参照运营商参数填写。', fields: F, yes: '保存', check: v => !/^[A-Za-z0-9._-]{1,64}$/.test(v.a) ? 'APN 仅支持字母、数字' : v.p && !v.u ? '请填写用户名' : '' });
    if (!r) return DO.apn(a.slot); const o = { name: r.n || r.a, apn: r.a }, live = i && a.mode && a.on === i, ok = i ? 'APN 已保存' : 'APN 已添加';
    const good = a.card ? await devJob(live ? '正在切换 APN' : '正在保存', 'apn/save', { card: a.card, ...(i ? { id: i } : {}), ...o, user: r.u, auth: +r.h, ...(r.p ? { pass: r.p } : {}) }, ok)
      : await job('正在保存', () => i ? control('apn.modify', { slot_id: a.slot, profile_id: i, ...o }) : control('apn.add', { slot_id: a.slot, ...o, auth_mode: 0, pdp_type: 3 }), ok);
    if (good && !live) DO.apn(a.slot);
  },
  async apndel(i) { const a = X.apn, p = a.list.find(x => x.id === i); if (!await sure(`删除“${p.name || p.apn}”`, '此操作无法撤销。', '删除', true) || await job('正在删除', () => devPost('apn/delete', { card: a.card, id: i }), 'APN 已删除')) DO.apn(a.slot); },
  esl(i) { if (+i === (X.esl || 0)) return; X.esl = +i; X.esim = null; paint(); load.esim().catch(() => { }).finally(paint); },
  async es(k) {
    if (k === 'yes' && X.esim.job.need_code) { const r = await sheet({ title: '确认码', text: '由运营商提供。', fields: [{ k: 'c', label: '确认码', max: 40 }], yes: '安装', check: v => v.c ? '' : '请填写确认码' }); return r && esDo('answer', { accept: true, confirm: r.c }); }
    if (k === 'yes' || k === 'no') return esDo('answer', { accept: k === 'yes' });
    if (k === 'power') { if (await sure('SIM 卡重新上电', esn() + ' 将断开约 30 秒。', '重新上电')) esDo('scan', { power: true }); return; }
    esDo(k);
  },
  async esn(what, id) {
    if (what === 'all') return esDo('notify', {});
    const n = id[0] === 's' ? X.esim.sent.find(x => 's' + x.id === id) : X.esim.notes.find(x => 'n' + x.seq === id); if (!n) return;
    if (what === 'forget' && !await sure('移除此通知', '移除后无法再发送，运营商无法收到此通知。', '移除', true)) return;
    esDo(what === 'forget' ? 'forget' : 'notify', id[0] === 's' ? { sent: n.id } : { seq: n.seq });
  },
  async esadd() { const r = await sheet({ title: `添加 eSIM 到${esn()}`, text: '粘贴运营商提供的激活码。手机 App 支持扫描二维码。', fields: [{ k: 'c', label: '激活码', rows: 3, hint: 'LPA:1$…' }, { k: 'n', label: '确认码（选填）', max: 40 }], yes: '继续', check: v => lpaOf(v.c) ? '' : '激活码无效，须以 LPA:1$ 开头' }); if (r) esDo('download', { code: lpaOf(r.c), ...(r.n ? { confirm: r.n } : {}) }); },
  async eson(id) { const p = X.esim.profiles.find(x => x.iccid === id); if (p && await sure('切换到 ' + esName(p), esn() + ' 将断开约 30 秒。', '切换')) esDo('enable', { iccid: id }); },
  async esdel(id) { const p = X.esim.profiles.find(x => x.iccid === id); if (p && await sure('删除 ' + esName(p), '删除后无法恢复，多数激活码仅限使用一次。', '删除', true)) esDo('delete', { iccid: id }); },
  async esname(id) { const p = X.esim.profiles.find(x => x.iccid === id), r = p && await sheet({ title: 'eSIM 名称', fields: [{ k: 'n', label: '名称', value: p.nickname, max: 63, hint: p.name || '' }], yes: '保存' }); if (r) esDo('rename', { iccid: id, name: r.n.trim() }); },
});

/* ------------------------------------------------------------ 分流：三种分法，每一类走哪里，个别设备，规则 */
const TYPEN = { 'DOMAIN-SUFFIX': '网址后缀', DOMAIN: '网址（完整）', 'DOMAIN-KEYWORD': '网址关键词', 'RULE-SET': '规则集', GEOSITE: '网站分类', GEOIP: 'IP 所在国家', 'IP-CIDR': 'IP 段', 'IP-CIDR6': 'IPv6 段', DEVICE: '局域网设备', 'DST-PORT': '目标端口', NETWORK: 'TCP 或 UDP', 'SRC-IP-CIDR': '来源 IP 段', 'SRC-PORT': '来源端口', 'DOMAIN-WILDCARD': '网址通配', 'DOMAIN-REGEX': '网址正则', AND: '同时满足', OR: '满足一个', NOT: '不满足', FINAL: '其余流量' };
const HINT = { DOMAIN: 'www.google.com', 'DOMAIN-SUFFIX': 'google.com，包含所有子域名', 'DOMAIN-KEYWORD': 'google', 'DOMAIN-WILDCARD': '*.google.*', 'DOMAIN-REGEX': '^.+\\.google\\.com$', GEOSITE: 'netflix、openai、cn', 'IP-CIDR': '8.8.8.0/24', 'IP-CIDR6': '2001:db8::/32', GEOIP: '国家代码，CN、US、JP', 'SRC-IP-CIDR': '192.168.0.100/32', 'DST-PORT': '443、3478-3481', 'SRC-PORT': '5000', AND: '((DOMAIN-SUFFIX,qq.com),(NETWORK,UDP))', OR: '((DOMAIN,a.com),(DOMAIN,b.com))', NOT: '((GEOIP,CN))' };
const GTYPES = [['select', '手动选择'], ['fallback', '断线时按顺序切换'], ['url-test', '自动选择最快'], ['load-balance', '分配到多个出口']];
const ruleWhat = x => x.type === 'FINAL' ? '其余流量' : x.type === 'DEVICE' ? devName(x.value) : x.value;
const waySel = (v, k = 'to', cls = '') => `<select name="${k}" class="${cls}" aria-label="出口" data-keep>${X.rp.policies.map(p => `<option value="${esc(p)}"${p === v ? ' selected' : ''}>${esc(TOT(p))}</option>`).join('')}</select>`;
const valField = d => d.type === 'RULE-SET' ? `<select name="value" data-keep aria-label="规则集">${[...X.rp.builtin, ...X.rp.sets].map(s => `<option${s.name === d.value ? ' selected' : ''}>${esc(s.name)}</option>`).join('')}</select>` : d.type === 'DEVICE' ? `<select name="value" data-keep aria-label="设备">${(S.clients?.list || []).map(c => `<option value="${esc(low(c.mac))}"${low(c.mac) === low(d.value) ? ' selected' : ''}>${esc(c.name || c.mac)}</option>`).join('')}</select>` : d.type === 'NETWORK' ? `<select name="value" data-keep aria-label="协议">${['TCP', 'UDP'].map(t => `<option${t === d.value ? ' selected' : ''}>${t}</option>`).join('')}</select>` : `<input type="text" name="value" data-keep value="${esc(d.value)}" placeholder="${esc(HINT[d.type] || '')}" aria-label="内容">`;
const SPM = [['none', '不分流'], ['kind', '按目的地'], ['share', '均衡']];
/* 这条路断了怎么办，和屏幕、App 写的一样 */
function kindThen(k) {
  const px = k.to === 'proxy', w = k.waiting;
  if (k.stop) return w ? px ? '代理未打开，暂时停用' : 'SIM 卡未连接，暂时停用' : '断线时停用，不切换出口';
  if (!w && (!k.to || k.to === 'block' || k.to === 'own')) return '';
  const head = w ? px ? '代理未打开，' : 'SIM 卡未连接，' : px ? '代理关闭时' : '断线时';
  if (!k.main) return head + (w ? '暂时跟随国内和国外' : '跟随国内和国外');
  return head + (w ? k.then?.length ? '优先使用' : '使用' : px ? '使用' : '切换至') + (k.then?.length ? k.then.slice(0, 3).map((t, i) => (i ? '，其次' : '') + wayText(t)).join('') : '默认');
}
const kindNone = k => k.id === 'ai' ? '跟随国外' : k.main ? '默认' : '跟随国内和国外';
const kindWays = k => [['', kindNone(k)], ...SIMN.map((t, i) => [t, EXN[i] + (X.sp.cards[i]?.up ? '' : '（未连接）')]), ...(X.sp.nodes || k.to === 'proxy' ? [['proxy', '代理节点' + (!X.sp.proxy_on ? '（已关闭）' : X.sp.node_card ? `（经${outText(X.sp.node_card)}）` : '')]] : []), ...(k.main && k.id !== 'ai' ? [] : [['block', '停用']]), ...(k.to === 'own' ? [['own', '自定义：' + k.text]] : [])];
const kindRow = k => [cell(k.name, kindThen(k)), pickl('spto:' + k.id, kindWays(k), k.to, k.name + ' 出口'), k.now ? wayHtml(k.now) : '<span class="dim">-</span>'];
const devWays = e => [['', '跟随分流'], ['direct', '默认，不分流'], ...SIMN.map((t, i) => [t, '仅使用' + EXN[i]]), ...(X.px?.nodes || []).map(n => ['node:' + n.name, '节点：' + n.name]), ...(e?.k === 'rule' ? [['rule', '规则中设置：' + wayText(e.d.to)]] : e?.k.startsWith('node:') && !X.px?.nodes?.some(n => 'node:' + n.name === e.k) ? [[e.k, '节点：' + e.k.slice(5)]] : [])];
const testCard = () => { const t = X.rp?.test, on = X.sp?.mode === 'kind' && !X.sp.over; return card('网址测试', `<form data-s="rptest" class="r"><input type="text" name="u" data-keep placeholder="chatgpt.com" value="${esc(t?.url?.replace(/:443$/, '') || '')}" aria-label="网址"><button class="btn"${busy || !on ? ' disabled' : ''}>测试</button></form>${t?.at && on ? `<div style="margin-top:12px">${kvs(kv('命中规则', esc(t.rule || '-')), kv('走', viaHtml(t.via)), t.error ? kv('连接', esc(t.error)) : '')}</div>` : ''}`, { sub: '查询网址出口' }); };
PAGES.split = {
  need: ['sp', 'rp', 'px', 'sum', 'care'], every: 8000,
  show() {
    const s = X.sp; if (!s) return page('分流', '设置各类流量使用的 SIM 卡', '', card('', reading('sp')));
    const adv = X.v.spt === 'adv' && s.made, err = s.job?.error || s.error;
    return page('分流', { none: '未分流，均使用默认出口', kind: '按目的地，国外、AI、国内分别指定出口', share: '多张卡同时使用，速度快的卡分配更多' }[s.mode] + '。更改后立即生效', seg('spmode', SPM, s.mode, '分流方式'),
      (s.cut ? `<div class="alert bad">${ic('warn')}<div>分流未运行，已断网<br><span>正在自动重新启动。</span></div></div>` : '')
      + (err ? `<div class="alert bad">${ic('warn')}<div>操作失败<br><span>${esc(err)}</span></div></div>` : '')
      + (s.mode === 'kind' && s.over ? `<div class="alert">${ic('warn')}<div>临时全部使用节点<br><span>以下设置暂停生效，关闭后恢复。</span></div>${btn('spall', '恢复按目的地分流', { cls: 's' })}</div>` : '')
      + (s.made ? `<div>${seg('v:spt', [['', '出口'], ['adv', '规则与策略组']], adv ? 'adv' : '', '目的地')}</div>` : '') + (adv ? rulesPart() : splitPart()));
  }
};
function splitPart() {
  const s = X.sp, b = s.share || {}, q = X.sum?.quality || [], kind = s.mode === 'kind', strict = kind || s.devices.some(d => SIMN.includes(d.to)), all = s.mode !== 'share' && (s.all || s.can_all), own = s.kinds.filter(k => !k.main);
  const left = kind ? card('国外、AI、国内', `<div class="kinds">${table(['分类', '出口', '当前出口'], s.kinds.filter(k => k.main).map(kindRow))}</div>`, { sub: '未单独设置的流量' })
      + card('按应用分流', `<div class="kinds">${table(['分类', '出口', '当前出口'], own.map(kindRow))}</div>`, { sub: '网银、游戏、视频单独指定出口。未设置的应用跟随国内和国外' })
    : s.mode === 'share' ? card('各卡分配比例', (b.on ? table(['出口', { t: '延迟', n: 1 }, { t: '丢包', n: 1 }, '', { t: '分配', n: 1 }], [0, 1, 2].map(i => [ex(i), q[i]?.now_rtt > 0 ? q[i].now_rtt + ' ms' : '-', q[i]?.now_rtt > 0 ? n0(q[i].now_loss) + '%' : '-', `<div style="width:clamp(36px,11vw,130px)">${bar(b.weights[i], i)}</div>`, `<b>${n0(b.weights[i])}%</b>`])) : blank('split', '当前未分流', esc(b.why || '正在检测各卡质量')))
        + `<div class="note">${b.fell ? '系统不支持按连接分流，当前按设备分流。' : ''}${b.mode === 2 ? '每台设备固定使用一张卡，稳定性最佳。' : '优先使用速度快、稳定的卡。如网银、游戏频繁要求重新登录，请改为按设备。'}需先关闭链路聚合。</div>`, { r: seg('spby', [[1, '按连接'], [2, '按设备']], b.mode, '分配依据') })
        + (b.on && b.mode === 2 && b.devices?.length ? card('每台设备使用的 SIM 卡', table(['设备', '出口'], b.devices.map(d => [`<b>${esc(devName('', d.ip))}</b>`, ex(d.line)]))) : '')
    : card('', blank('split', '当前未分流', s.proxy_on ? '跟随代理：国内直连，国外使用节点。' : '均使用主卡，或聚合后的多张卡。', btn('spmode:kind', '按目的地分流', { cls: 'fill' }) + ' ' + btn('spmode:share', '多卡均衡')))
      + card('分流方式说明', kvs(kv('按目的地', '', '国外、AI、国内分别指定出口，可按应用细分。'), kv('均衡', '', '多张卡同时使用，速度快的卡分配更多。')));
  const dev = card('单独设置的设备', (s.devices.length ? table(['设备', '出口', { t: '', n: 1 }], s.devices.map(d => [`<b>${esc(devName(d.mac))}</b>`, wayHtml(d.to) + (d.waiting || d.rule != null ? `<span class="sub">${d.waiting ? devOff(d) : '已在规则中设置'}</span>` : ''), d.rule != null ? lnk('v2rule:' + d.rule, '查看规则') : lnk('spdev:' + d.mac, '编辑')])) : '<div class="note">所有设备均跟随分流。可为单台设备指定 SIM 卡，或排除分流。</div>'), { sub: s.devices.length ? '不经分流，始终使用指定出口' : '', r: btn('spdev', '选择设备', { cls: 's', ic: 'plus' }) });
  return `<div class="g g53"><div class="col">${left}</div><div class="col">${dev}${strict || all ? card('', kvs(strict ? swr('spstrict', '严格模式', '指定的 SIM 卡断线或分流停止时断网，不切换出口', s.strict) : '', all ? swr('spall', '临时全部使用节点', '国内和国外均使用节点，使用后请关闭', s.all) : '') + (strict && s.strict && kind && s.kinds.some(k => k.main && k.id !== 'ai' && !k.to) ? '<div class="note">设为“默认”的流量跟随主卡，不受严格模式限制。</div>' : '') + (s.strict && strict && !s.guard && !s.job?.kind ? '<div class="note">开机保护未生效，开机后至分流启动前仍使用默认出口。</div>' : '')) : ''}${kind ? testCard() + card('连接记录', `<div class="note">每条连接的出口。今天命中 ${big(s.hits)} 次。</div>`, { r: go('conns', '查看记录') }) + card('国内和国外的识别方式', `<div class="note">按网址和 IP 识别，无法识别具体 App。名单每天自动更新${s.lists_at ? '，上次更新 ' + when(s.lists_at) : ''}。分流时局域网设备仅使用 IPv4，最高网速可能降低。</div>`, { r: btn('rpup', '立即更新', { cls: 's' }) }) : ''}</div></div>`;
}
/* 高级：规则、策略组、规则集 */
function rulesPart() {
  const r = X.rp; if (!r) return card('', reading('rp'));
  const e = X.v.rule, d = e === 'new' ? X.draft || (X.draft = { type: 'DOMAIN-SUFFIX', value: '', to: r.groups[0]?.name || 'DIRECT' }) : e != null && r.rules[+e] ? (X.draft && X.draft._i === e ? X.draft : (X.draft = { ...r.rules[+e], _i: e })) : null;
  return (X.sp.mode === 'kind' ? '' : '<div class="note">当前未按目的地分流，规则不生效。</div>') + `<div class="g g53"><div class="col">${card('规则', table(['', '条件', '出口', { t: '今天命中', n: 1 }], r.rules.map((x, i) => ({ a: 'v:rule:' + i, on: String(i) === e, off: x.off, c: [`<span class="dim">${i + 1}</span>`, cell(ruleWhat(x), (TYPEN[x.type] || x.type) + (x.opt ? '，不解析 IP' : '')), exOf(x.to), x.off ? '已停用' : r.on ? big(x.hits) : '-'] }))), { sub: '自上而下匹配，首条命中的规则生效', r: `<div class="acts">${btn('rpimp', '导入', { cls: 's' })}${btn('rpexp', '导出', { cls: 's' })}${btn('v:rule:new', '添加规则', { cls: 's', ic: 'plus' })}</div>` })}</div>
      <div class="col">${d ? card(e === 'new' ? '添加规则' : d.type === 'FINAL' ? '更改其余流量' : `更改第 ${+e + 1} 条`, `<form data-s="rpsave">${d.type === 'FINAL' ? '' : `<label class="field"><span>类型</span>${pickl('rptype', r.types.filter(x => x !== 'FINAL').sort((a, b) => Object.keys(TYPEN).indexOf(a) - Object.keys(TYPEN).indexOf(b)).map(x => [x, TYPEN[x] || x]), d.type, '类型', '')}</label><label class="field"><span>条件</span><span style="margin:0" data-k="${d.type}">${valField(d)}</span></label>`}<label class="field"><span>出口</span>${waySel(d.to)}</label><div class="acts"><button class="btn fill"${busy ? ' disabled' : ''}>保存</button>${e !== 'new' && d.type !== 'FINAL' ? btn('rpoff', d.off ? '启用' : '停用') + `<button type="button" class="ib" data-a="rpmv:-1" aria-label="上移">${ic('up')}</button><button type="button" class="ib" data-a="rpmv:1" aria-label="下移">${ic('down')}</button>` + lnk('rpdel', '删除', 'bad') : ''}${lnk('rpcancel', '取消更改')}</div></form>`) : ''}
      ${parts('rules', [['grp', '策略组', card('策略组', paged('grp', r.groups.map(g => `<div class="kv" style="align-items:flex-start"><div style="flex:1"><b>${esc(g.name)}</b> <span class="dim sm">${esc(GTYPES.find(x => x[0] === g.type)?.[1])}</span><div class="r wrap" style="margin-top:6px">${[...g.use, ...(g.nodes ? ['节点'] : [])].map(m => { const on = r.on && (g.now === m || g.now === '走' + m || viaIdx(g.now_text) === exIdx(m) && exIdx(m) >= 0); return g.type === 'select' && r.on ? `<button type="button" class="tag ${on ? 'sel' : ''}" style="border:0" data-a="rpnow:${esc(g.name)}:${esc(m)}">${exOf(m)}</button>` : `<span class="tag ${on ? 'sel' : ''}">${exOf(m)}</span>`; }).join('')}</div><span class="sub" style="margin-top:4px">${esc(g.stop ? '全部中断时停用，IP 保持不变' : g.nodes && g.nodes !== '*' ? '仅使用名称包含“' + g.nodes + '”的节点' : '')}</span></div>${lnk('rpg:' + g.name, '编辑')}</div>`), { size: 6, unit: '个' }), { sub: '深色表示使用中', r: btn('rpg', '新建', { cls: 's', ic: 'plus' }) })], ['set', '规则集', card('规则集', paged('sets', [...r.sets.map(s => kv(esc(s.name), lnk('rpset:' + s.name, '编辑'), esc(s.at ? when(s.at) + ' 更新' : '未下载'))), ...r.builtin.map(b => kv(esc(b.name), b.at ? `<span class="dim sm">${when(b.at)}</span>` : '<span class="dim">暂无</span>'))], { size: 6, unit: '个' }), { sub: '每天自动更新', r: `<div class="acts">${btn('rpset', '添加规则集', { cls: 's' })}${r.on ? btn('rpup', '立即更新', { cls: 's' }) : ''}</div>` })], ['test', '测试', testCard()], ['etc', '其他', card('其他', kvs(X.sp.old ? kv('历史规则', lnk('rpold', '恢复'), '与当前规则互换') : '', kv('恢复默认规则', lnk('rpreset', '恢复'), '清除自定义规则，国外、AI、国内设置不变')))]])}</div></div>`;
}
Object.assign(DO, {
  async spmode(v) {
    const s = X.sp; if (v === s.mode) return;
    if (s.mode === 'kind' && s.kinds.find(k => k.id === 'ai')?.stop && !await sure(v === 'none' ? '不分流' : '切换为多卡均衡', 'AI 不再固定使用一张卡，账号识别的地址可能变更。设置保留，可随时恢复。', '继续')) return;
    spJob(v === 'none' ? '正在关闭分流' : '正在打开分流', 'mode', { mode: v }, { none: '分流已关闭', kind: '当前按目的地分流', share: '多卡均衡' }[v]);
  },
  spstrict() { const on = !X.sp.strict; spJob('正在应用设置', 'strict', { on }, on ? '严格模式已打开' : '严格模式已关闭'); },
  async spall() { const on = X.sp.all; if (!on && !await sure('临时全部使用节点', '国内网站和 AI 也将使用节点，账号将识别到新地址。使用后请及时关闭。', '打开')) return; spJob(on ? '正在恢复分流' : '正在切换到节点', 'all', { on: !on }, on ? '当前按目的地分流' : '当前全部使用节点'); },
  spby(v) { if (+v !== X.sp.share?.mode) spJob('正在保存', 'mode', { mode: 'share', by: +v }, +v === 2 ? '按设备分' : '按连接分'); },
  spto(id, ...to) { const t = to.join(':'), k = X.sp.kinds.find(k => k.id === id); if (k && t !== k.to && t !== 'own') spJob('正在应用设置', 'to', { id, to: t }, '已保存'); },
  v2rule(i) { X.v.spt = 'adv'; X.v.rule = String(i); X.draft = null; open('split'); },
  async spdev(...a) {
    const mac = low(a.join(':')), on = S.clients?.list || [], l = [...on.map(c => [low(c.mac), c.name || c.mac]), ...(X.care?.devices || []).filter(d => d.name && !on.some(c => low(c.mac) === low(d.mac))).map(d => [low(d.mac), d.name + '（离线）'])], e = mac ? egressOf(mac) : null;
    if (!mac && !l.length) return toast('当前无已连接设备');
    const r = await sheet({ title: mac ? devName(mac) : '选择设备', text: '单独设置的设备不经分流，始终使用指定出口。', fields: [...(mac ? [] : [{ k: 'm', label: '选择设备', value: l[0][0], opts: l }]), { k: 't', label: '出口', value: e ? e.k : SIMN[0], opts: devWays(e) }], yes: '保存' });
    if (r) spJob('正在保存', 'device', { mac: mac || r.m, to: r.t }, '已保存');
  },
  rptype(v) { if (X.draft) { X.draft.type = v; X.draft.value = v === 'NETWORK' ? 'UDP' : ''; paint(); } },
  rpcancel() { X.v.rule = null; X.draft = null; paint(); },
  async rpsave() {
    const d = X.draft, f = X.form, i = X.v.rule, v = f.value ?? d.value ?? ''; if (d.type !== 'FINAL' && !v) return toast('请填写条件'); if (v.includes(',') && !/^(AND|OR|NOT)$/.test(d.type)) return toast('条件不能包含逗号');
    if (await rpJob('正在保存', 'rule', { index: i === 'new' ? -1 : +i, rule: { type: d.type, value: v, to: f.to, opt: d.opt || '', off: !!d.off } }, '已保存')) DO.rpcancel();
  },
  async rpoff() { const i = +X.v.rule, d = X.rp.rules[i]; if (await rpJob('正在保存', 'rule', { index: i, off: !d.off }, d.off ? '已启用' : '已停用')) { X.draft = null; paint(); } },
  async rpmv(n) { const i = +X.v.rule; if (i + +n < 0 || i + +n >= X.rp.rules.length - 1) return toast('已到边界'); if (await rpJob('正在移动', 'rule', { index: i, move: +n }, '')) { X.v.rule = String(i + +n); X.draft = null; paint(); } },
  async rpdel() { const i = +X.v.rule; if (await sure('删除此规则', ruleWhat(X.rp.rules[i]), '删除', true) && await rpJob('正在删除', 'rule', { index: i, del: true }, '已删除')) DO.rpcancel(); },
  rptest() { if (!X.form.u) return toast('请填写网址'); rpJob('正在测试', 'test', { url: X.form.u }, ''); },
  rpnow(g, ...m) { const o = X.rp.groups.find(x => x.name === g)?.options || [], n = m.join(':'), t = o.find(x => x === n || x === '走' + n) || n; job('正在切换', () => rpPost('pick', { group: g, name: t }), '已切换'); },
  async rpg(...a) {
    const name = a.join(':'), r = X.rp, g = r.groups.find(x => x.name === name), cand = [...SIMN, ...(r.nodes ? ['节点'] : []), 'DIRECT', 'REJECT', ...r.groups.map(x => x.name).filter(n => n !== name)], cur = g ? g.use : [], O = [['', '不使用'], ...cand.map(c => [c, TOT(c)])];
    const v = await sheet({ title: g ? '更改策略组' : '新建策略组', fields: [{ k: 'n', label: '名称', value: g?.name || '', hint: '日区游戏' }, { k: 't', label: '选择方式', value: g?.type || 'fallback', opts: GTYPES }, ...[0, 1, 2, 3].map(i => ({ k: 'u' + i, label: i ? `其次` : '优先', value: cur[i] || '', opts: O })), ...(r.nodes ? [{ k: 'f', label: '添加订阅中的节点：* 表示全部，或按名称筛选，例如 日本|JP', value: g?.nodes || '' }] : []), { k: 's', label: '均无法连接时', value: g?.stop ? '1' : '', opts: [['', '使用默认出口'], ['1', '停用，不切换（适用于 AI）']] }, ...(g ? [{ k: 'd', label: '删除', value: '', opts: [['', '不删除'], ['1', '删除此策略组']] }] : [])], yes: '保存', check: v => v.d ? '' : !v.n.trim() ? '请填写名称' : /[,#"\\=[\]{}:]/.test(v.n) ? '名称不能包含逗号、冒号等符号' : !v.u0 && !v.f ? '至少选择一项' : '' });
    if (!v) return; if (v.d) { rpJob('正在删除', 'group', { name, del: true }, '已删除'); return; }
    rpJob('正在保存', 'group', { name, group: { name: v.n.trim(), type: v.t, use: [...new Set([v.u0, v.u1, v.u2, v.u3, ...cur.slice(4)].filter(Boolean))], nodes: (v.f || '').trim(), stop: !!v.s } }, '已保存');
  },
  async rpset(...a) {
    const name = a.join(':'), s = X.rp.sets.find(x => x.name === name), v = await sheet({ title: s ? '更改规则集' : '添加规则集', text: s ? '清除网址即可删除。' : '支持 Shadowrocket .list、Clash .yaml/.txt、mihomo .mrs。', fields: [{ k: 'n', label: '名称', value: s?.name || '' }, { k: 'u', label: '网址', value: s?.url || '', hint: 'https://…' }], yes: '保存', check: v => !v.n.trim() ? '请填写名称' : (v.u.trim() || !s) && !/^https?:\/\//.test(v.u.trim()) ? '网址须以 http:// 或 https:// 开头' : '' });
    if (!v) return; if (!v.u.trim()) { rpJob('正在删除', 'set', { name, del: true }, '已删除'); return; } rpJob('正在保存', 'set', { name, set: { name: v.n.trim(), url: v.u.trim(), ...(s ? { every: s.every } : {}) } }, '已保存');
  },
  rpup: () => rpJob('正在更新规则集', 'update', {}, '规则集更新完成'),
  pxout(c) { pxJob('正在保存', 'out', { via: c ? [c, ...X.px.out.via.slice(1).filter(x => x !== c)] : [] }, c ? `节点出站已改为${cardName(c)}` : '节点出站已恢复默认'); },
  pxalt(c) { const a = X.px.out.via[0]; if (a) pxJob('正在保存', 'out', { via: c ? [a, c] : [a] }, '已保存'); },
  async rpreset() { if (await sure('恢复默认规则', '将清除自定义规则与策略组。国外、AI、国内设置不变。建议先导出。', '恢复', true)) rpJob('正在恢复', 'reset', {}, '已恢复默认规则'); },
  async rpold() { if (await sure('恢复历史规则', '与当前规则互换，之后可再次换回。', '互换')) rpJob('正在切换', 'old', {}, '已恢复历史规则'); },
  async rpimp() {
    const v = await sheet({ title: '导入规则', text: '支持 Shadowrocket .conf 和 Clash 配置，填写网址或粘贴全文。', fields: [{ k: 'u', label: '网址', hint: 'https://…' }, { k: 't', label: '或粘贴配置', rows: 8 }], yes: '预览', check: v => v.t.trim() || /^https?:\/\//.test(v.u.trim()) ? '' : '请填写网址或粘贴配置' }); if (!v) return;
    const body = v.t.trim() ? { text: v.t } : { url: v.u.trim() }; let p = null; if (!await job('正在载入', async () => { p = (await rpPost('import', body)).preview; }) || !p) return;
    if (await sure('导入预览', `${p.rules} 条规则、${p.groups} 个策略组、${p.sets} 个规则集，其余流量出口：${TOT(p.final)}。${p.skipped_n ? `已跳过 ${p.skipped_n} 行：${(p.skipped || []).slice(0, 5).map(s => `“${s.line.slice(0, 30)}”${s.why}`).join('；')}。` : ''}当前规则将被替换。`, '导入', true)) rpJob('正在导入', 'import', { ...body, apply: true }, '已导入');
  },
  async rpexp() { try { save(`topflow-rules-${today8()}.conf`, (await get('/proxy/rp/export')).text); } catch (e) { toast(e.message); } },
});

/* ------------------------------------------------------------ 代理节点 */
const REG = [['香港', /香港|HK|Hong/i], ['台湾', /台湾|台北|TW|Taiwan/i], ['日本', /日本|东京|大阪|JP|Japan|Tokyo/i], ['新加坡', /新加坡|狮城|SG|Singapore/i], ['韩国', /韩国|首尔|KR|Korea/i], ['美国', /美国|洛杉矶|圣何塞|纽约|西雅图|US|United States|America/i], ['英国', /英国|伦敦|UK|GB|London/i], ['德国', /德国|法兰克福|DE\b|Germany/i]];
/* 节点出站：代理节点从哪张卡连出去，流量就算哪张卡的。默认写明现在真正走的那张 */
const outText = t => t === 'all' ? '多张卡' : cardName(t);
function outRows(o) {
  if (!o) return [];
  const [a = '', b = ''] = o.via, up = c => o.up[SIMN.indexOf(c)] ? '' : '（未连接）', usual = ['', `默认（${o.usual ? outText(o.usual) : '未连接'}）`];
  return [kv('节点出站', pickl('pxout', [usual, ...SIMN.map((c, i) => [c, EXN[i] + up(c)])], a, '节点出站使用的 SIM 卡'), a && up(a) && o.now ? `此卡未连接，暂用${outText(o.now)}` : '节点流量计入此 SIM 卡'),
    ...(a ? [kv('此卡未连接时', pickl('pxalt', [usual, ...SIMN.filter(c => c !== a).map(c => [c, cardName(c) + up(c)])], b, '备选 SIM 卡'))] : [])];
}
const regOf = n => REG.find(r => r[1].test(n))?.[0] || '其他';
PAGES.proxy = {
  need: ['px', 'rp'], every: 8000,
  show() {
    const x = X.px; if (!x) return page('代理', '', '', card('', reading('px')));
    const nd = node(), auto = !x.chosen || x.chosen === '自动', all = x.nodes || [], cnt = {}; all.forEach(n => { cnt[regOf(n.name)] = (cnt[regOf(n.name)] || 0) + 1; });
    const f = X.v.reg || '', l = all.map((n, i) => ({ ...n, i })).filter(n => !f || regOf(n.name) === f).sort((a, b) => (a.ms > 0 ? a.ms : 1e6) - (b.ms > 0 ? b.ms : 1e6)), c = x.check || {};
    return page('代理', x.subs?.length ? `${x.subs.length} 个订阅，${all.length || x.subs.reduce((n, s) => n + s.count, 0)} 个节点${nd ? `，当前使用 ${esc(nd.name)}` : ''}` : '暂无订阅', tag({ off: '已关闭', starting: '正在启动', on: x.on ? '已连接' : '已关闭', down: '已中断，正在重新启动' }[x.state] || x.state, x.state === 'on' && x.on ? 'ok' : '') + btn('px:test', '全部测试', { ic: 'speed', off: x.state !== 'on' || !all.length }),
      (x.error ? `<div class="alert bad">${ic('warn')}<div>${esc(x.error)}</div></div>` : '') + (!x.installed && X.px.subs?.length ? `<div class="alert">${ic('warn')}<div>设备缺少分流引擎 mihomo，请重新安装 TopFlow。</div></div>` : '')
      + `<div class="g g53">${card('节点', (all.length ? `<div style="margin-bottom:10px">${chips('v:reg', [['', `全部 ${all.length}`], ...Object.entries(cnt).sort((a, b) => b[1] - a[1]).map(([k, v]) => [k, `${k} ${v}`])], f)}</div>` : '') + table(['名称', '地区', '协议', { t: '延迟', n: 1 }, { t: '', n: 1 }], l.map(n => ({ on: n.name === nd?.name, c: [`<b>${esc(n.name)}</b>`, regOf(n.name), esc(n.type || '-'), n.ms > 0 ? n.ms + ' ms' : n.ms < 0 ? '<span class="bad">不可用</span>' : '<span class="dim">未测试</span>', n.name === nd?.name ? tag(auto ? '自动选择' : '固定使用', 'ok') : lnk('px:pick:' + n.i, '仅使用此节点')] })), { min: 480, none: x.subs?.length ? '打开代理后显示节点' : '请先添加订阅或节点' }), { sub: '自动使用延迟最低的节点', r: auto || !all.length ? '' : btn('px:pick:auto', '恢复自动选择', { cls: 's' }) })}
      <div class="col">${card('代理设置', kvs(swr('px:on', '代理', x.on ? '已打开' : '已关闭', x.on, !x.on && !x.subs?.length), kv('使用节点的流量', go('split', '前往分流'), '在分流中设置'), swr('px:kill', '断线保护', '代理中断时断网，防止明文传输', x.kill), ...outRows(x.out)))}
      ${card('订阅', (x.subs?.length ? paged('subs', x.subs.map((s, i) => kv(`<b>${esc(s.name || s.host)}</b>`, `${s.count} 个 ${lnk('px:rm:' + i, '删除', 'bad')}`, esc(s.host))), { size: 6, unit: '个' }) : '') || '<div class="note">粘贴订阅链接，或 ss://、vmess:// 等节点链接。</div>', { r: `<div class="acts">${x.subs?.length ? btn('px:update', '更新', { cls: 's' }) : ''}${btn('px:add', '添加订阅', { cls: 's', ic: 'plus' })}</div>` })}
      ${card('当前出口', c.at ? kvs(...(c.items || []).map(t => kv(esc(t.k), esc(t.v)))) + `<div class="note">${when(c.at)} 检测，综合四个公开数据库，仅供参考。</div>` : '<div class="note">检测节点的地址、类型和风险。</div>', { r: (c.at ? tag(c.score >= 0 ? c.score + ' 分' : '-', ['ok', 'warn', 'bad'][c.verdict]) : '') + btn('px:check', c.at ? '重新检测' : '开始检测', { cls: 's', off: x.state !== 'on' }) })}</div></div>`);
  }
};
DO.px = async (k, v) => {
  const x = X.px; if (!x) return;
  if (k === 'on') { if (x.on && !await sure('关闭代理', '将跳过使用节点的规则。', '关闭')) return; return pxJob(x.on ? '正在关闭代理' : '正在打开代理', 'on', { on: !x.on }, x.on ? '代理已关闭' : '代理已打开'); }
  if (k === 'kill') { if (x.kill && !await sure('关闭断线保护', '代理中断后设备将直连，流量明文传输。', '关闭')) return; return pxJob('正在保存', 'kill', { on: !x.kill }, '已保存'); }
  if (k === 'pick') { const n = v === 'auto' ? '自动' : x.nodes[+v]?.name; return n && pxJob('正在切换节点', 'pick', { name: n }, '已切换'); }
  if (k === 'rm') { const b = x.subs[+v]; if (b && await sure('删除订阅', `${b.name || b.host} 的 ${b.count} 个节点将全部删除。`, '删除', true)) pxJob('正在删除', 'remove', { index: +v }, '已删除'); return; }
  if (k === 'add') { const r = await sheet({ title: '添加订阅', text: '每行一个。仅保存在设备上，添加后不再显示。', fields: [{ k: 't', label: '链接', rows: 5 }], yes: '保存', check: v => /^\s*(https?|ss|ssr|vmess|vless|trojan|hysteria2?|hy2|tuic|anytls):\/\//im.test(v.t) ? '' : '未识别到链接' }); if (r) pxJob('正在保存', 'add', { text: r.t.trim() }, '已保存'); return; }
  pxJob({ test: '正在测试延迟', update: '正在更新订阅', check: '正在检测，最长 30 秒' }[k], k, {}, { test: '测速完成', update: '订阅已更新', check: '检测完成' }[k]);
};

/* ------------------------------------------------------------ 设备 */
const LIMS = [0, 1, 2, 5, 10, 20, 50, 100], CAPS = [['', 0, '不限'], ['day', 2 * GIB, '每天 2 GB'], ['day', 5 * GIB, '每天 5 GB'], ['month', 30 * GIB, '每月 30 GB'], ['month', 100 * GIB, '每月 100 GB']];
const lanOf = mac => X.lan?.devices?.find(d => low(d.mac) === low(mac)) || { line: -1, down: 0, up: 0 };
const careOf = mac => X.care?.devices?.find(d => low(d.mac) === low(mac));
const devIcon = c => { const n = low(c?.name); return /ipad|tablet|平板|phone|手机|xiaomi|redmi|huawei|honor/.test(n) ? 'dev' : /tv|电视/.test(n) ? 'video' : 'dev'; };
const bandName = c => ({ '2g': '2.4 GHz', '5g': '5 GHz', '6g': '6 GHz' }[c?.band] || '网线或 USB') + (c?.guest ? '，访客' : '');
PAGES.devices = {
  need: ['sp', 'px', 'care', 'rankt', 'sta', 'sum'], every: 10000,
  open() { if (X.v.mac) this.pick('mac'); }, pick(k) { if (k === 'mac') { X.std = null; get('/stats?part=device&mac=' + encodeURIComponent(low(X.v.mac))).then(r => { X.std = r; paint(); }).catch(() => { }); } },
  show() {
    const l = S.clients?.list || [], bl = S.clients?.blocked || [], f = X.v.df || '', show = l.filter(c => !f || (f === 'fix') === (egressOf(c.mac).k !== '')), t = X.rankt?.devices || [], news = X.sum?.news || [], mac = X.v.mac || '', c = devOf(mac), d = careOf(mac), q = lanOf(mac), s = X.std, w = X.sta?.find(x => low(x.mac) === low(mac)), e = egressOf(mac);
    const lim = q2 => q2.down || q2.up ? `↓${q2.down || '不限'} ↑${q2.up || '不限'}` : '不限', cur = s?.cap?.per ? CAPS.findIndex(x => x[0] === s.cap.per && x[1] === s.cap.bytes) : 0;
    return page('设备', '各设备的出口、限速和上网时间', btn('go:hours', '上网时间', { ic: 'clock', free: 1 }),
      news.map(n => `<div class="alert">${ic('warn')}<div>新设备已连接：${esc(n.name || n.mac)}<br><span>${when(n.at)}，${esc(n.mac)}</span></div>${lnk('seen', '好')}</div>`).join('')
      + `<div class="g g53"><div class="col">${card(`在线 ${l.length} 台`, table(['设备', '出口', '限速 Mbps', { t: '今天流量', n: 1 }, { t: '今天上网', n: 1 }], show.map(x => { const r = t.find(y => low(y.mac) === low(x.mac)), k = careOf(x.mac); return { a: 'v:mac:' + low(x.mac), on: low(x.mac) === mac, c: [`<b>${esc(x.name || x.mac)}</b><span class="sub">${esc(x.ip || '')}，${bandName(x)}</span>`, egressOf(x.mac).html, lim(lanOf(x.mac)), r ? gb(r.down + r.up) : '-', k?.off ? tag('断网中', 'warn') : k?.used ? dur(k.used) : '-'] }; }), { min: 560, none: '没有符合条件的设备' }), { r: seg('v:df', [['', '全部'], ['rule', '跟随分流'], ['fix', '已单独设置']], f) })}
      ${bl.length ? card('屏蔽的设备', paged('blk', bl.map(m => kv(`<span class="mono">${esc(m)}</span>`, lnk('unblock:' + m, '取消屏蔽'))), { size: 5, unit: '台' })) : ''}</div>
      <div class="col">${!mac ? card('', blank('dev', '选择一台设备', '更改出口、限速、上网时间。')) : card(esc(c?.name || s?.name || d?.name || mac), `<div class="acts" style="margin-bottom:8px">${c ? btn('devname', '重命名', { cls: 's' }) : ''}${d ? btn('go:hours', '上网时间', { cls: 's', free: 1 }) : ''}${c?.band ? btn('devblock', '屏蔽此设备', { cls: 's danger' }) : ''}</div>`
        + kvs(kv('地址', `<span class="mono">${esc(c?.ip || s?.ip || '-')}</span>`, `<span class="mono">${esc(mac)}</span>`), w ? kv('实时网速', `↓${rate(w.down)} ↑${rate(w.up)}`, `信号 ${neg(w.signal)} dBm，协商 ${big(w.rate)} Mbps`) : '',
          X.sp ? kv('出口', pickl('eg', devWays(e), e.k, '出口'), e.k === 'rule' ? `由第 ${e.d.rule + 1} 条规则设置 ${lnk('v2rule:' + e.d.rule, '查看')}` : e.d?.waiting ? devOff(e.d) : '') : '',
          kv('下载限速', pickl('lim:d', LIMS.map(v => [v, v ? v + ' Mbps' : '不限']), q.down, '下载限速')), kv('上传限速', pickl('lim:u', LIMS.map(v => [v, v ? v + ' Mbps' : '不限']), q.up, '上传限速')),
          s ? kv('用量上限', pickl('cap', CAPS.map((x, i) => [i, x[2]]), cur < 0 ? 0 : cur, '用量上限'), s.cap?.capped ? '已达上限，正在限速' : '达到后限速至 1 Mbps') : '',
          d ? kv('上网权限', d.off ? btn('cpass:' + mac + ':60', '放行 1 小时', { cls: 's' }) : btn('cpause:' + mac + ':60', '暂停 1 小时', { cls: 's' }), esc(d.off ? '断网中：' + d.why : d.why || '可上网')) : '',
          X.care?.block?.on && d ? swr('blkdev:' + mac, '拦截广告和恶意网站', '', X.care.block.mode ? d.noblock : !d.noblock) : ''), { sub: c ? bandName(c) : '离线', r: `<button type="button" class="ib" data-a="v:mac:" aria-label="收起">${ic('close')}</button>` })}
      ${mac && s && !s.missing ? card('流量', `<div class="g g3 keep" style="gap:8px;margin-bottom:12px;grid-template-columns:repeat(3,1fr)">${[['今天', s.today], ['本月', s.month], ['累计', s.total]].map(([k, v]) => `<div><span class="sub">${k}</span><b>${gb(two(v))}</b></div>`).join('')}</div>${columns('dvc', s.days.map(x => ({ t: `${Math.floor(x[0] / 100) % 100} 月 ${x[0] % 100} 日`, v: [[4, x[1] + x[2], '流量']] })), { h: 110, div: 1048576 * 1024, tick: v => trim0((v / GIB).toFixed(1)), xs: ['30 天前', '今天'] })}<div class="note">单位 GB</div>${s.sites_today?.length ? table(['今天用量排行', { t: '', n: 1 }], s.sites_today.map(t => [esc(t.name), gb(t.down + t.up)]), { size: 5 }) : ''}`) : ''}</div></div>`);
  }
};
const vmac = () => X.v.mac;
Object.assign(DO, {
  seen: () => job('正在保存', () => statPost('ack')),
  async devname() { const mac = vmac(), c = devOf(mac), r = await sheet({ title: '重命名', fields: [{ k: 'n', label: '名称', value: c?.name || '', max: 30 }], yes: '保存', check: v => v.n.trim() ? '' : '名称不能为空' }); if (r) job('正在保存', () => control('client.rename', { mac: c.mac, hostname: r.n.trim() }), '已保存'); },
  async devblock() { const c = devOf(vmac()); if (c && await sure('屏蔽此设备', '立即断开，且之后无法连接。无线局域网将短暂断开。', '屏蔽此设备', true)) job('正在屏蔽', () => cut(() => control('client.block', { mac: c.mac })), '已屏蔽'); },
  async unblock(...m) { if (await sure('取消屏蔽', '无线局域网将短暂重新启动。', '取消屏蔽')) job('正在保存', () => cut(() => control('client.unblock', { mac: m.join(':') })), '已取消屏蔽'); },
  eg(...k) { const to = k.join(':'); if (to !== 'rule') spJob('正在保存', 'device', { mac: vmac(), to }, '已保存'); },
  lim(k, v) { const mac = vmac(), l = lanOf(mac); job('正在保存', () => lanPost('limit', { mac, down: k === 'd' ? +v : l.down || 0, up: k === 'u' ? +v : l.up || 0 }), +v ? '限速已设置' : '已取消限速'); },
  cap(i) { const [per, b] = CAPS[+i], mac = vmac(); job('正在保存', async () => { await statPost('cap', { mac, per, bytes: b }); PAGES.devices.pick('mac'); }, '已保存'); },
});

/* ------------------------------------------------------------ 上网时间 */
const WEEK = ['一', '二', '三', '四', '五', '六', '日'], mm = m => `${p2(Math.floor(m / 60) % 24)}:${p2(m % 60)}`;
const daysText = d => d === 127 ? '每天' : d === 79 ? '周日到周四' : d === 31 ? '周一到周五' : d === 96 ? '周末' : WEEK.filter((_, i) => d >> i & 1).map(x => '周' + x).join('、') || '不生效';
const winsOf = r => [0, 1].map(k => ({ on: false, days: 127, from: 1320, to: 420, ...(r?.win?.[k] || {}) }));
/* 一天里不能上网的几段。过夜的一段，第二天早上也算 */
const offs = (w, d) => { const o = []; for (const x of w) if (x.on) { if (x.from < x.to) { if (x.days >> d & 1) o.push([x.from, x.to]); } else { if (x.days >> d & 1) o.push([x.from, 1440]); if (x.days >> (d + 6) % 7 & 1) o.push([0, x.to]); } } return o; };
const dayBar = (o, now) => `<div class="day">${o.map(([a, b]) => `<i style="left:${a / 14.4}%;width:${(b - a) / 14.4}%"></i>`).join('')}${now ? `<u style="left:${(new Date().getHours() * 60 + new Date().getMinutes()) / 14.4}%"></u>` : ''}</div>`;
PAGES.hours = {
  need: ['care'], every: 15000,
  show() {
    const c = X.care; if (!c) return page('上网时间', '', '', card('', reading('care'))); const l = c.devices.filter(d => d.set || d.off), rest = c.devices.filter(d => !d.set && !d.off && d.name), wd = (new Date().getDay() + 6) % 7;
    return page('上网时间', '到时仅断开外网，局域网不受影响', btn('hadd', '添加设备', { ic: 'plus', off: !rest.length }),
      parts('hours', [['dev', '设备', l.length ? paged('hours', l.map(d => { const w = winsOf(d), q = n0(d.quota), top = q + n0(d.bonus), same = [0, 1, 2, 3, 4, 5, 6].every(i => JSON.stringify(offs(w, i)) === JSON.stringify(offs(w, 0))); return card(esc(d.name || d.mac), `${same ? `<div class="sub" style="margin-bottom:5px">每天</div>${dayBar(offs(w, wd), 1)}` : WEEK.map((n, i) => `<div class="r" style="margin-bottom:4px"><span class="xs dim" style="width:30px">周${n}</span><div style="flex:1">${dayBar(offs(w, i), i === wd)}</div></div>`).join('')}<div class="r sb xs dim" style="margin:6px 0 12px;${same ? '' : 'padding-left:40px'}"><span>0:00</span><span>6</span><span>12</span><span>18</span><span>24</span></div>
        ${kvs(kv('今天已用', `${dur(n0(d.used))}${q ? ` / ${dur(top)}` : ''}`, w.filter(x => x.on).map(x => `${daysText(x.days)} ${mm(x.from)} 至 ${mm(x.to)} 断网`).join('；') || '无时间安排'))}${q ? bar(d.used * 100 / top) : ''}<div class="acts" style="margin-top:14px">${q ? btn(`cbonus:${d.mac}:30`, '延长 30 分钟', { cls: 's' }) : ''}${d.off ? btn(`cpass:${d.mac}:60`, '放行 1 小时', { cls: 's' }) : btn(`cpause:${d.mac}:60`, '暂停 1 小时', { cls: 's' }) + btn(`cpause:${d.mac}:-1`, '暂停至次日', { cls: 's' })}${d.pause || d.pass ? btn(`cpass:${d.mac}:0`, '恢复规则', { cls: 's' }) : ''}${btn('hedit:' + d.mac, '更改时间', { cls: 's' })}</div>`, { sub: '蓝色表示可上网时段', r: tag(d.off ? '断网中：' + d.why : '当前可上网', d.off ? 'warn' : 'ok') }); }), { size: 4, unit: '台', wrap: h => `<div class="g g2">${h}</div>` }) : card('', blank('clock', '暂无受管设备', '为设备设定时间安排和时间额度。', btn('hadd', '添加设备', { cls: 'fill', off: !rest.length })))], ['log', '记录', card('记录', table(['时间', '事件'], (X.log?.log || []).filter(e => /上网|断网|暂停|放行|用尽|分钟/.test(e.text) && !/测速/.test(e.text)).map(e => [when(e.t), esc(e.text)]), { none: '暂无记录' }))]]) + '<div class="note">按有流量的分钟计时。仅断开外网，无线局域网保持连接。</div>');
  }, open() { need('log'); }
};
Object.assign(DO, {
  async hadd() { const l = X.care.devices.filter(d => !d.set && d.name), r = await sheet({ title: '添加设备', fields: [{ k: 'm', label: '选择设备', opts: l.map(d => [d.mac, d.name]) }], yes: '继续' }); if (r) DO.hedit(r.m); },
  async hedit(...a) {
    const mac = a.join(':'), d = careOf(mac), w = winsOf(d), D_ = [[127, '每天'], [79, '周日到周四（上学日前一晚）'], [31, '周一到周五'], [96, '周末'], [16, '仅周五'], [32, '仅周六']], f = [];
    w.forEach((x, k) => f.push({ k: 'o' + k, label: k ? '第二时间安排' : '时间安排', value: x.on ? x.days : '', opts: [['', '不使用'], ...D_, ...(x.on && !D_.some(y => y[0] === x.days) ? [[x.days, daysText(x.days)]] : [])] }, { k: 'f' + k, label: '断网时间', type: 'time', value: mm(x.from) }, { k: 't' + k, label: '恢复时间（早于断网时间则为次日）', type: 'time', value: mm(x.to) }));
    const r = await sheet({ title: d?.name || mac, fields: [...f, { k: 'q', label: '每天上网时长（分钟，0 表示不限）', type: 'number', value: n0(d?.quota) }], yes: '保存', check: v => [0, 1].some(k => v['o' + k] && v['f' + k] === v['t' + k]) ? '断网和恢复时间不能相同' : !(+v.q >= 0 && +v.q <= 1440) ? '每天时长须为 0 至 1440 分钟' : '' });
    if (!r) return; const p = t => +t.slice(0, 2) * 60 + +t.slice(3, 5), win = [0, 1].map(k => ({ on: !!r['o' + k], days: +r['o' + k] || w[k].days, from: p(r['f' + k]), to: p(r['t' + k]) }));
    job('正在保存', async () => { await carePost('time', { mac, win }); await carePost('time', { mac, quota: Math.round(+r.q) }); }, '已保存');
  },
  cpause(...a) { const m = +a.pop(); job('正在保存', () => carePost('pause', { mac: a.join(':'), min: m }), m < 0 ? '暂停至次日 7:00' : '暂停 ' + dur(m)); },
  cpass(...a) { const m = +a.pop(); job('正在保存', () => carePost('pass', { mac: a.join(':'), min: m }), m ? '放行 ' + dur(m) : '恢复规则'); },
  cbonus(...a) { const m = +a.pop(); job('正在保存', () => carePost('bonus', { mac: a.join(':'), min: m }), '今天延长 ' + dur(m)); },
});

/* ------------------------------------------------------------ 广告拦截 */
PAGES.block = {
  need: ['care', 'own'], every: 12000,
  show() {
    const b = X.care?.block, o = X.own || { block: [], allow: [] }; if (!b) return page('广告拦截', '', '', card('', reading('care')));
    return page('广告拦截', '对所有设备生效', `<div class="r">${sw('blk:on', b.on, '拦截')}<b>${b.on ? '已打开' : '已关闭'}</b></div>`,
      (b.error ? `<div class="alert bad">${ic('warn')}<div>${esc(b.error)}</div></div>` : '') + `<div class="g g3">${stat('今天拦截', big(b.today), '次', b.top?.[0] ? '最高： ' + esc(b.top[0].name) : '')}${stat('规则', big(b.rules), '条', b.updated ? when(b.updated) + ' 更新' : '内置')}${stat('拦截最多的设备', esc([...(b.devices || [])].sort((x, y) => y.n - x.n)[0]?.name || '-'), '', '今天')}</div>
      <div class="g g53"><div class="col">${card('最近拦截', table(['时间', '网址', '设备', { t: '', n: 1 }], (b.recent || []).slice(0, 10).map(t => [hm(t.t), `<span class="mono" style="overflow-wrap:anywhere">${esc(t.name)}</span>`, esc(t.dev || t.ip || '-'), o.allow.some(n => t.name === n || t.name.endsWith('.' + n)) ? tag('已放行') : lnk('own:allow:' + t.name, '放行')]), { none: b.on ? '今天暂无拦截' : '打开后显示' }), { sub: 'App 无法正常使用时，可在此放行' })}
      ${card('网站拦截排行', table(['网址', { t: '次数', n: 1 }, { t: '', n: 1 }], (b.top || []).map(t => [`<span class="mono">${esc(t.name)}</span>`, big(t.n), o.allow.includes(t.name) ? tag('已放行') : lnk('own:allow:' + t.name, '放行')]), { none: b.on ? '今天暂无拦截' : '打开后显示' }))}
      ${card('各设备', table(['设备', { t: '今天拦截', n: 1 }, { t: '对该设备生效', n: 1 }], X.care.devices.filter(d => d.name).map(d => { const n = (b.devices || []).find(x => x.ip === d.ip || x.name === d.name)?.n || 0, on = b.mode ? d.noblock : !d.noblock; return { n, c: [`<b>${esc(d.name)}</b>${d.online ? '' : '<span class="sub">离线</span>'}`, big(n), `<span style="display:inline-block">${sw('blkdev:' + d.mac, on, d.name + ' 拦截')}</span>`] }; }).sort((x, y) => y.n - x.n)), { r: seg('blkmode', [[0, '全部设备'], [1, '仅拦截选中的设备']], b.mode) })}</div>
      <div class="col">${card('拦截内容', kvs(swr('blk:ads', '广告与跟踪', '应用和网页中的广告、统计跟踪', b.ads), b.ads ? swr('blk:http', '防止 App 绕过拦截', '停用 App 内置的 DNS，减少开屏广告', b.http) : '', swr('blk:bad', '恶意和诈骗网站', '公开的恶意网址和钓鱼网址名单', b.bad), swr('blk:auto', '每周自动更新名单', b.updating ? '正在下载' : b.message || '下载失败时使用原名单', b.auto)), { r: btn('blkup', '立即更新', { cls: 's', off: b.updating }) })}
      ${card('自定义名单', (o.allow.length + o.block.length ? paged('own', [...o.allow.map(n => ['allow', n]), ...o.block.map(n => ['block', n])].map(([k, n]) => kv(`<span class="mono">${esc(n)}</span>`, lnk(`owndel:${k}:${n}`, '删除', 'bad'), k === 'allow' ? '放行' : '拦截')), { size: 6, unit: '个' }) : '') || '<div class="note">无法打开的网站可加入放行，需屏蔽的网站加入拦截。</div>', { sub: '包含所有子域名', r: btn('ownadd', '添加网址', { cls: 's', ic: 'plus' }) })}<div class="note">部分开屏广告与 App 内容使用同一网址，或已存入手机，无法拦截。浏览器的“安全 DNS”会绕过拦截。</div></div></div>`);
  }
};
const ownSave = async o => { await post('/admin/own', o); X.own = o; await carePost('block', { auto: X.care.block.auto }).catch(() => { }); };
Object.assign(DO, {
  async blk(k) { const b = X.care.block; if (k === 'on' && b.on && !await sure('关闭广告拦截', '广告和恶意网站将不再拦截。', '关闭')) return; job('正在保存', () => carePost('block', { [k]: !b[k] }), k === 'on' ? b.on ? '拦截已关闭' : '拦截已打开，正在下载名单' : '已保存'); },
  blkmode: v => job('正在保存', () => carePost('block', { mode: +v }), '已保存'),
  blkdev(...a) { const mac = a.join(':'), d = careOf(mac), on = X.care.block.mode ? d?.noblock : !d?.noblock; job('正在保存', () => carePost('blockdev', { mac, on: !on }), on ? '该设备已停止拦截' : '该设备已开始拦截'); },
  blkup: () => job('正在更新名单', async () => { await carePost('update'); for (let i = 0; i < 40 && X.care.block.updating; i++) { await wait(3000); await load.care(); } }, () => X.care.block.message || '更新完成'),
  own(k, n) { const o = X.own; job('正在保存', () => ownSave({ block: o.block.filter(x => x !== n), allow: o.allow.filter(x => x !== n), [k]: [...new Set([...o[k], n])] }), '已保存，1 分钟内生效'); },
  owndel(k, n) { job('正在保存', () => ownSave({ ...X.own, [k]: X.own[k].filter(x => x !== n) }), '已删除，1 分钟内生效'); },
  async ownadd() { const r = await sheet({ title: '添加网址', fields: [{ k: 'n', label: '网址', hint: 'example.com' }, { k: 'k', label: '处理方式', opts: [['block', '拦截'], ['allow', '放行']] }], yes: '保存', check: v => /^([a-z0-9_-]+\.)+[a-z0-9-]{2,}$/i.test(v.n.trim().replace(/^https?:\/\//, '').replace(/\/.*$/, '')) ? '' : '网址无效，格式如 example.com' }); if (r) DO.own(r.k, low(r.n.trim().replace(/^https?:\/\//, '').replace(/\/.*$/, ''))); },
});

/* ------------------------------------------------------------ WiFi */
const ends = g => g ? ['guest_2g', 'guest_5g'] : ['main_2g', 'main_5g'], sameAp = (a, b) => !a || !b || (a.ssid === b.ssid && a.key === b.key);
const WIFI = '正在保存，无线局域网将短暂断开';
PAGES.wifi = {
  need: ['wifi', 'radio', 'sta'], every: 15000,
  show() {
    const a = X.ap, w = X.wstate, R = b => (w?.radios || []).find(r => r.band === b), l = S.clients?.list || [], g = X.guest, gon = a?.guest_2g?.on || a?.guest_5g?.on, one = a && sameAp(a.main_2g, a.main_5g), on = w?.module?.user_enabled ?? w?.module?.enabled, left = Math.max(0, ...(g?.guests || []).map(x => n0(x.left_seconds))), ga = a?.guest_5g || a?.guest_2g;
    const pw = (k, s) => `${!k ? '无密码' : X.v.reveal ? `<span class="mono sel-t">${esc(k)}</span>` : '••••••••'} ${k ? lnk('v:reveal:' + (X.v.reveal ? '' : 1), X.v.reveal ? '隐藏' : '显示') : ''}`;
    return page('无线局域网', `${l.filter(c => c.band).length} 台已连接设备`, w ? `<div class="r">${sw('wonoff', on, '无线局域网')}<b>无线局域网${on ? '已打开' : '已关闭'}</b></div>` : '',
      parts('wifi', [['net', '网络', `<div class="g g2">${['2g', '5g'].map(b => { const r = X.radio?.[b]; return card(b === '2g' ? '2.4 GHz' : '5 GHz', r ? kvs(kv('信道', pickl('radio:ch:' + b, r.chs.map(c => [c, c || '自动']), r.ch, '信道')), kv('带宽', r.ws.length > 1 ? pickl('radio:bw:' + b, r.ws.map(x => [x, x + ' MHz']), r.w, '带宽') : r.w ? r.w + ' MHz' : '不可更改'), kv('发射功率', r.pct >= 0 ? seg('radio:pw:' + b, [[20, '低'], [50, '中'], [80, '高'], [100, '最大']], r.pct) : '无法读取'), kv('已连接设备', l.filter(c => c.band === b).length + ' 台')) : reading('radio'), { sub: b === '2g' ? '最大兼容性' : '速度快，穿墙能力弱', r: R(b) ? sw('wband:' + b, R(b).enabled, b === '2g' ? '2.4 GHz' : '5 GHz') : '' }); }).join('')}</div>
      <div class="g g53"><div class="col">${card('名称与密码', !a ? reading('wifi') : (one ? ['main_5g'] : ['main_2g', 'main_5g']).map(s => a[s] || a.main_2g ? kvs(kv(one ? '名称' : s === 'main_2g' ? '2.4 GHz 名称' : '5 GHz 名称', `${esc((a[s] || a.main_2g).ssid)} ${lnk('wset:' + s + ':ssid', '编辑')}`), kv('密码', pw((a[s] || a.main_2g).key) + lnk('wset:' + s + ':key', '编辑'), esc((a[s] || a.main_2g).enc || ''))) : '').join(''), { sub: '更改后所有设备需重新连接' })}</div>
      <div class="col">${card('扫码连接', a && (a.main_5g || a.main_2g) ? `<div class="qr">${qrSvg(wifiCode(a.main_5g || a.main_2g))}</div><div class="note" style="text-align:center">使用相机扫描二维码以加入网络</div>` : reading('wifi'))}</div></div>`], ['cli', '已连接设备', `${card('已连接设备', table(['设备', '频段', { t: '信号', n: 1 }, { t: '协商速率', n: 1 }, { t: '实时网速', n: 1 }], l.filter(c => c.band).map(c => { const t = X.sta?.find(x => low(x.mac) === low(c.mac)); return [`<b>${esc(c.name || c.mac)}</b>`, esc(bandName(c)), t ? neg(t.signal) + ' dBm' : '-', t ? big(t.rate) + ' Mbps' : '-', t ? rate(t.down) : '-']; }), { min: 460, none: '暂无已连接设备' }), { r: go('devices', '前往设备页') })}`], ['guest', '访客与快速连接', `<div class="g g2">${card('访客网络', !a ? reading('wifi') : kvs(ga ? kv('名称', `${esc(ga.ssid)} ${lnk('wset:guest_5g:ssid', '编辑')}`) : '', ga ? kv('密码', pw(ga.key) + lnk('wset:guest_5g:key', '编辑')) : '', kv('自动关闭时间', pickl('gtime', [[0, '不限'], [120, '2 小时'], [240, '4 小时'], [480, '8 小时'], [720, '12 小时']], n0(g?.active_time_minutes), '自动关闭时间'), gon && left ? '剩余 ' + long(left) : ''), kv('当前连接', (g?.guests || []).reduce((s, x) => s + n0(x.clients), 0) + ' 台')), { sub: '访客专用，与局域网设备隔离', r: a ? sw('guest', gon, '访客网络') : '' })}
      ${S.nfc ? card('快速连接', swr('nfc', 'NFC 快速连接', '手机轻触即可连接', S.nfc.enabled)) : ''}</div>`]]));
  }
};
const wifiCode = a => { const q = s => s.replace(/([\\;,:"])/g, '\\$1'); return `WIFI:T:${a.key ? 'WPA' : 'nopass'};S:${q(a.ssid)}${a.key ? ';P:' + q(a.key) : ''}${a.hidden ? ';H:true' : ''};;`; };
Object.assign(DO, {
  async wset(s, f) {
    const g = s.startsWith('guest'), key = f === 'key', A = X.ap[s] || X.ap[s.replace('5g', '2g')], t = (g ? '访客网络' : '无线局域网') + (key ? '密码' : '名称');
    const r = await sheet({ title: '编辑' + t, text: '保存后无线局域网重新启动，所有设备需重新连接，此电脑也可能断开。', fields: [{ k: 'v', label: t, value: key ? A.key : A.ssid, max: key ? 63 : 32 }], yes: '保存', check: v => key && bytes(v.v) < 8 ? '密码至少 8 位' : v.v ? '' : '名称不能为空' });
    if (!r || r.v === (key ? A.key : A.ssid)) return; const [l, h] = ends(g), to = sameAp(X.ap[l], X.ap[h]) ? [l, h].filter(x => X.ap[x]) : [s];
    job(WIFI, async () => { for (let i = 0; i < to.length; i++) { if (i && !await settle()) throw new Fail(`仅更改了 ${i} 个频段，重新连接后再次更改`); step(`正在保存 ${i + 1}/${to.length}，请勿离开此页`); const p = { section: to[i], [f]: r.v }; if (key && (!X.ap[to[i]].enc || X.ap[to[i]].enc === 'none')) p.encryption = 'psk2+ccmp'; await cut(() => control('wifi.configure', p, 40000)); } }, t + '已保存');
  },
  async radio(k, b, v) { const o = X.radio[b], c = { ch: o.ch, bw: o.w, pw: o.pct }[k]; if (+v === c) return; if (!await sure({ ch: '更改信道', bw: '更改带宽', pw: '更改发射功率' }[k], '无线局域网将断开约 30 秒。', '保存')) { lastHtml = ''; paint(); return; } job(WIFI, async () => { await cut(() => control({ ch: 'wireless.config', bw: 'wifi.bandwidth.set', pw: 'wifi.txpower.apply' }[k], { band: b, [{ ch: 'channel', bw: 'width', pw: 'percent' }[k]]: +v }, 40000)); await settle(90000); await load.radio(); }, '已保存'); },
  async wband(b) { const on = X.wstate.radios.find(r => r.band === b)?.enabled, n = b === '2g' ? '2.4 GHz' : '5 GHz'; if (!await sure((on ? '关闭 ' : '打开 ') + n, '无线局域网将重新启动。' + (on ? '仅支持此频段的设备将无法连接。' : ''), on ? '关闭' : '打开')) return; job(WIFI, async () => { await cut(() => control('wifi.radio.set', { band: b, enabled: !on }, 40000)); await settle(); }, n + (on ? ' 已关闭' : ' 已打开')); },
  async wonoff() { const on = X.wstate.module?.user_enabled ?? X.wstate.module?.enabled; if (on && !await sure('关闭无线局域网', '所有无线局域网设备将断开。如电脑也使用无线局域网，仅可在设备屏幕上重新打开。', '关闭', true)) return; job(WIFI, async () => { await cut(() => control('wifi.set_module', { enabled: !on })); if (!on) await settle(); }, on ? '无线局域网正在关闭' : '无线局域网已打开'); },
  async guest() { const on = X.ap.guest_2g?.on || X.ap.guest_5g?.on; if (!await sure(on ? '关闭访客网络' : '打开访客网络', '无线局域网将断开约 30 秒。', on ? '关闭' : '打开')) return; job(WIFI, async () => { await cut(() => control('wifi.guest.set', { enabled: !on }, 40000)); await settle(); await load.wifi(); }, on ? '访客网络已关闭' : '访客网络已打开'); },
  gtime: m => job(WIFI, async () => { await cut(() => control('wifi.guest.set', { active_time: +m }, 40000)); await settle(); await load.wifi(); }, '时限已保存'),
  nfc: () => job('正在保存', () => control('nfc.set', { enabled: !S.nfc.enabled }), S.nfc.enabled ? 'NFC 已关闭' : 'NFC 已打开'),
});

/* 二维码：字节方式，纠错 L，1 到 10 版。算法见 ISO/IEC 18004 */
const qrKeep = {};
function qrSvg(text) {
  if (qrKeep[text]) return qrKeep[text];
  const d = new TextEncoder().encode(text), CAP = [0, 19, 34, 55, 80, 108, 136, 156, 194, 232, 274], EC = [0, 7, 10, 15, 20, 26, 18, 20, 24, 30, 18], BL = [0, 1, 1, 1, 1, 1, 2, 2, 2, 2, 4]; let v = 1; while (v <= 10 && d.length + (v > 9 ? 3 : 2) > CAP[v]) v++; if (v > 10) return '<div class="note">内容过长</div>';
  const n = 17 + 4 * v, bits = [], put = (x, l) => { for (let i = l - 1; i >= 0; i--) bits.push(x >> i & 1); }; put(4, 4); put(d.length, v > 9 ? 16 : 8); d.forEach(b => put(b, 8)); put(0, Math.min(4, CAP[v] * 8 - bits.length)); while (bits.length % 8) bits.push(0);
  const data = []; for (let i = 0; i < bits.length; i += 8) data.push(parseInt(bits.slice(i, i + 8).join(''), 2)); for (let p = 0xec; data.length < CAP[v]; p ^= 0xfd) data.push(p);
  const E = [], L = []; for (let i = 0, x = 1; i < 255; i++) { E[i] = x; L[x] = i; x <<= 1; if (x > 255) x ^= 0x11d; } const mul = (a, b) => a && b ? E[(L[a] + L[b]) % 255] : 0;
  let G = [1]; for (let i = 0; i < EC[v]; i++) { const t = Array(G.length + 1).fill(0); G.forEach((c, k) => { t[k] ^= c; t[k + 1] ^= mul(c, E[i]); }); G = t; }
  const blocks = [], ecs = [], bl = BL[v], sh = Math.floor(CAP[v] / bl), lg = CAP[v] % bl; for (let b = 0, at_ = 0; b < bl; b++) { const len = sh + (b >= bl - lg ? 1 : 0), x = data.slice(at_, at_ + len); at_ += len; const r = [...x, ...Array(EC[v]).fill(0)]; for (let i = 0; i < x.length; i++) { const c = r[i]; if (c) G.forEach((g, k) => { r[i + k] ^= mul(g, c); }); } blocks.push(x); ecs.push(r.slice(x.length)); }
  const out_ = []; for (let i = 0; i <= sh; i++) blocks.forEach(b => { if (i < b.length) out_.push(b[i]); }); for (let i = 0; i < EC[v]; i++) ecs.forEach(b => out_.push(b[i]));
  const M = Array.from({ length: n }, () => Array(n).fill(0)), F = Array.from({ length: n }, () => Array(n).fill(false)), set = (x, y, b) => { if (x >= 0 && y >= 0 && x < n && y < n) { M[y][x] = +!!b; F[y][x] = true; } };
  for (const [cx, cy] of [[3, 3], [n - 4, 3], [3, n - 4]]) for (let y = -4; y <= 4; y++) for (let x = -4; x <= 4; x++) { const r = Math.max(Math.abs(x), Math.abs(y)); set(cx + x, cy + y, r !== 2 && r !== 4); }
  const AL = v === 1 ? [] : [6, ...(v < 7 ? [n - 7] : [[22, 38], [24, 42], [26, 46], [28, 50]][v - 7])]; for (const a of AL) for (const b of AL) if (!F[a][b]) for (let y = -2; y <= 2; y++) for (let x = -2; x <= 2; x++) set(b + x, a + y, Math.max(Math.abs(x), Math.abs(y)) !== 1);
  for (let i = 8; i < n - 8; i++) { if (!F[6][i]) set(i, 6, i % 2 === 0); if (!F[i][6]) set(6, i, i % 2 === 0); }
  if (v > 6) { let r = v; for (let i = 0; i < 12; i++) r = r << 1 ^ (r >> 11) * 0x1f25; r |= v << 12; for (let i = 0; i < 18; i++) { const b = r >> i & 1, a = n - 11 + i % 3, c = Math.floor(i / 3); set(a, c, b); set(c, a, b); } }
  const fmt = m => { let r = 1 << 3 | m, q = r; for (let i = 0; i < 10; i++) q = q << 1 ^ (q >> 9) * 0x537; r = (r << 10 | q) ^ 0x5412; const g = i => r >> i & 1; for (let i = 0; i < 6; i++) set(8, i, g(i)); set(8, 7, g(6)); set(8, 8, g(7)); set(7, 8, g(8)); for (let i = 9; i < 15; i++) set(14 - i, 8, g(i)); for (let i = 0; i < 8; i++) set(n - 1 - i, 8, g(i)); for (let i = 8; i < 15; i++) set(8, n - 15 + i, g(i)); set(8, n - 8, 1); }; fmt(0);
  let k = 0; for (let r = n - 1; r > 0; r -= 2) { if (r === 6) r = 5; for (let t = 0; t < n; t++) for (let j = 0; j < 2; j++) { const x = r - j, up = (r + 1 & 2) === 0, y = up ? n - 1 - t : t; if (!F[y][x] && k < out_.length * 8) { M[y][x] = out_[k >> 3] >> 7 - (k & 7) & 1; k++; } } }
  const MK = [(x, y) => (x + y) % 2, (x, y) => y % 2, x => x % 3, (x, y) => (x + y) % 3, (x, y) => (Math.floor(x / 3) + Math.floor(y / 2)) % 2, (x, y) => x * y % 2 + x * y % 3, (x, y) => (x * y % 2 + x * y % 3) % 2, (x, y) => ((x + y) % 2 + x * y % 3) % 2], flip = m => { for (let y = 0; y < n; y++) for (let x = 0; x < n; x++) if (!F[y][x] && !MK[m](x, y)) M[y][x] ^= 1; };
  const bad = () => { let s = 0, dark = 0; for (let y = 0; y < n; y++) for (const row of [M[y], M.map(r => r[y])]) { let run_ = 1; for (let x = 1; x <= n; x++) { if (x < n && row[x] === row[x - 1]) run_++; else { if (run_ > 4) s += run_ - 2; run_ = 1; } } const t = row.join(''); for (let i = 0; (i = t.indexOf('1011101', i)) >= 0; i++) if (/^0000/.test(t.slice(i + 7) + '0000') || /0000$/.test('0000' + t.slice(0, i))) s += 40; } for (let y = 0; y < n; y++) for (let x = 0; x < n; x++) { dark += M[y][x]; if (x && y && M[y][x] === M[y][x - 1] && M[y][x] === M[y - 1][x] && M[y][x] === M[y - 1][x - 1]) s += 3; } return s + Math.floor(Math.abs(dark * 20 - n * n * 10) / (n * n)) * 10; };
  let best = 0, bs = 1e9; for (let m = 0; m < 8; m++) { flip(m); fmt(m); const s = bad(); if (s < bs) { bs = s; best = m; } flip(m); } flip(best); fmt(best);
  let p = ''; for (let y = 0; y < n; y++) for (let x = 0; x < n; x++) if (M[y][x]) p += `M${x} ${y}h1v1h-1z`; return qrKeep[text] = `<svg viewBox="0 0 ${n} ${n}" role="img" aria-label="二维码" shape-rendering="crispEdges"><path d="${p}" fill="#000"/></svg>`;
}

/* ------------------------------------------------------------ 短信。三张卡的放在一起，都经过设备上的 /sms */
const CMDS = [[['剩余流量', '10086', 'CXSJLL'], ['话费余额', '10086', 'YE'], ['上月账单', '10086', 'ZD']], [['剩余流量', '10010', 'CXLL'], ['话费余额', '10010', 'KYYE'], ['上月账单', '10010', 'SYZD']], [['套餐余量', '10001', '108'], ['话费余额', '10001', '102'], ['上月账单', '10001', '103']]];
const smsKey = m => m.card + '.' + m.id, smsList = () => X.sms?.list || [], smsBy = key => smsList().find(m => smsKey(m) === key), canReply = n => /^\+?\d{3,20}$/.test(n);
const smsOp = i => { const n = own(i), mcc = n0(n?.mcc) || n0(String(n?.plmn || '').slice(0, 3)); return !n || (mcc ? mcc !== 460 : !i) ? -1 : ['中国移动', '中国联通', '中国电信'].indexOf(oper(n)); };
/* 查询用哪张卡：自己点的，不然就是正在看的那张 */
const smsWay = () => X.v.smsw ? +X.v.smsw : X.v.smsc ? +X.v.smsc : Math.max(0, exIdx(smsBy(X.v.sms)?.card));
const allCmds = () => { const o = smsOp(smsWay()); return [...(o >= 0 ? CMDS[o] : []), ...(X.prefs.cmds || [])]; };
const smsTo = m => m.failed ? '发送失败 ' : m.out ? '发送至 ' : '';
PAGES.sms = {
  need: ['sms', 'dev', 'remote'], every: 10000,
  /* 点开的那个人的新短信都算看过了 */
  pick(k) {
    if (k === 'smsc') { X.v.smsw = ''; paint(); }
    const m = k === 'sms' && smsBy(X.v.sms), ids = m ? smsList().filter(x => x.unread && x.card === m.card && x.num === m.num).map(x => x.id) : [];
    if (ids.length) smsPost('read', { card: m.card, ids }).catch(() => { }).then(paint);
  },
  show() {
    const c = X.sms?.cards; if (!c) return page('信息', '三张卡的短信', '', card('', reading('sms')));
    const f = X.v.smsc || '', all = smsList(), l = f === '' ? all : all.filter(m => m.card === SIMN[+f]), m = l.find(x => smsKey(x) === X.v.sms) || l[0], th = m ? all.filter(x => x.num === m.num && x.card === m.card) : [], w = smsWay(), q = allCmds(), own = (X.prefs.cmds || []).length, d = X.dev?.sms, n = c.reduce((a, x) => a + n0(x.unread), 0);
    const bad = c.filter(x => !x.ok && x.why !== '正在载入' && !sim(exIdx(x.card)).none && (f === '' || SIMN[+f] === x.card)), full = c.filter(x => x.max && x.total >= x.max - 5);
    return page('信息', '三张卡的短信，按时间倒序', (l.length ? btn('smsclear', f === '' ? '清空全部短信' : `清空${EXN[+f]} 的短信`, { ic: 'trash', cls: 'danger' }) : '') + (n ? btn('smsread', '全部标记为已读') : '') + btn('smsnew', '新信息', { ic: 'plus', cls: 'fill' }),
      full.map(x => `<div class="alert">${ic('warn')}<div>${cardName(x.card)} 短信容量即将用尽<br><span>容量 ${x.max} 条，已用 ${x.total} 条。存满后无法接收新短信，请清理。</span></div></div>`).join('') + bad.map(x => `<div class="alert">${ic('warn')}<div>${cardName(x.card)} 短信无法读取<br><span>${esc(x.why)}。稍后自动重试。</span></div></div>`).join('')
      + parts('sms', [['list', '短信', `<div class="mail"><div class="col">${seg('v:smsc', [['', '全部'], [0, '卡 1'], [1, '卡 2'], [2, '卡 3']], f, '选择 SIM 卡')}${card('', l.length ? paged('sms', l.map(x => ({ a: smsKey(x), on: x === m, h: `<button type="button" class="msg${x === m ? ' on' : ''}" data-a="v:sms:${smsKey(x)}"><span class="r sb"><b>${esc(smsTo(x) + x.num)}${x.unread ? ' <span class="tag sel">新</span>' : ''}</b><span class="xs dim r" style="gap:8px">${f === '' ? ex(exIdx(x.card)) : ''}${esc(x.date)}</span></span><p>${esc(x.text)}</p></button>` })), { size: 8, unit: '条', wrap: h => `<div style="margin:-8px">${h}</div>` }) : blank('mail', f === '' ? '无信息' : EXN[+f] + ' 无短信'))}</div>
      <div class="col">${m ? card(esc(m.num), paged('th' + smsKey(m), th.map(x => `<div class="kv" style="display:block"><div class="r sb"><span class="xs dim">${x.out ? `<b class="${x.failed ? 'bad' : ''}">${x.failed ? '发送失败' : '已发送'}</b>，` : ''}${esc(x.date)}</span>${lnk('smsdel:' + smsKey(x), '删除', 'bad')}</div><div style="text-align:left;user-select:text;white-space:pre-wrap;overflow-wrap:anywhere;margin-top:2px">${esc(x.text)}</div></div>`), { size: 6, unit: '条' }), { sub: ex(exIdx(m.card)), r: canReply(m.num) ? btn('smsnew:' + smsKey(m), '回复', { cls: 's' }) : '' }) : ''}</div></div>`], ['cmd', '查询与存储', `<div class="g g2">${card('常用查询', `<div style="margin-bottom:10px">${seg('v:smsw', [[0, '卡 1'], [1, '卡 2'], [2, '卡 3']], w, '查询 SIM 卡')}</div>` + table(['查询内容', '发送至', '内容', { t: '', n: 1 }], q.map((x, i) => [`<b>${esc(x[0])}</b>`, esc(x[1]), `<span class="mono">${esc(x[2])}</span>`, lnk('cmd:' + i, '发送') + (i >= q.length - own ? lnk('cmddel:' + (i - (q.length - own)), '删除', 'bad') : '')]), { none: '添加此卡的查询指令，添加后自动保存' }), { sub: `使用${EXN[w]} 发送，按资费计费`, r: btn('cmdadd', '添加指令', { cls: 's' }) })}
      ${card('存储用量', kvs(...c.map(x => { const i = exIdx(x.card), o = sim(i); return kv(`<span class="r">${ex(i)}${o.opx || ''}</span>`, x.ok || /^短信服务/.test(x.why) ? `${x.total}${x.max ? ' / ' + x.max : ''} 条` : x.why === '正在载入' ? '正在载入' : o.none ? '未安装 SIM 卡' : '无法读取', /^短信服务/.test(x.why) ? x.why : x.unread ? x.unread + ' 条未读' : ''); })), { sub: '卡 2、卡 3 的短信分别保存在各自的 4G 模块中' })}</div>`], ['set', '接收与提醒', `<div class="g g2">
      ${X.remote ? card('新短信推送提醒', rmAlert(X.remote.alert), { sub: '仅注明 SIM 卡，不含内容和号码' }) : ''}
      ${d ? card('卡 1 无法接收短信时', kvs(swr('guard', '漫游时接收短信', d.guarding ? '正在漫游，当前未使用 SA' : '部分境外 SIM 卡在 SA 漫游时无法接收短信', d.guard), kv('临时切换接收短信', d.left > 0 ? `剩余 ${Math.ceil(d.left / 60)} 分钟 ${lnk('smsnow', '恢复')}` : btn('smsnow', '切换 5 分钟', { cls: 's' }), '适用于无法接收验证码时'))) : ''}</div>`]]));
  }
};
const sendSms = (i, to, text) => job(`正在通过${EXN[i]} 发送`, () => smsPost('send', { card: SIMN[i], to, text }), '已发送');
Object.assign(DO, {
  async smsnew(...k) {
    const m = smsBy(k.join(':')), r = await sheet({ title: m ? '回复 ' + m.num : '新信息', text: '按资费计费。', fields: [{ k: 'c', label: '发送使用的 SIM 卡', value: m ? exIdx(m.card) : smsWay(), radio: [0, 1, 2].map(i => { const c = sim(i); return [i, `<span class="r">${ex(i)}${c.none ? '<span class="dim">未安装 SIM 卡</span>' : c.opx}</span>`]; }) }, { k: 'n', label: '号码', value: m?.num || '' }, { k: 't', label: '内容', rows: 4 }], yes: '发送', check: v => sim(+v.c).none ? '此卡槽未插卡' : !canReply(v.n.trim()) ? '号码无效' : !v.t ? '内容不能为空' : v.t.length > 280 ? '内容过长，最多 280 个字' : '' });
    if (r) sendSms(+r.c, r.n.trim(), r.t);
  },
  async smsdel(...k) { const m = smsBy(k.join(':')); if (m && await sure('删除此短信', '此操作无法撤销。', '删除', true)) job('正在删除', () => smsPost('delete', { card: m.card, ids: [m.id] }), '已删除'); },
  /* 先问设备现在有多少条，确认的就是这些。之后才到的不删 */
  async smsclear() {
    let s; try { s = await get('/sms/state', 9000); } catch (e) { if (e.kind !== 'login') toast('设备无响应，请重试'); return; }
    const f = X.v.smsc || '', c = s.cards.filter(x => x.mark && (f === '' || SIMN[+f] === x.card)), n = c.reduce((a, x) => a + x.total, 0), nm = x => EXN[exIdx(x.card)]; if (!n) { toast('无短信'); return; }
    if (!await sure(f === '' ? '清空全部短信' : `清空${EXN[+f]} 的短信`, `${c.length > 1 ? c.map(x => `${nm(x)}：${x.total} 条`).join('，') + `，共 ${n} 条，` : `${nm(c[0])} 的 ${n} 条短信`}将全部删除。此操作无法撤销。`, '清空', true)) return;
    job('正在清空短信', async () => {
      try {
        let k = (await post('/sms/clear', { cards: Object.fromEntries(c.map(x => [x.card, x.mark])) }, 15000)).clear; const no = k.no;
        await follow(async () => { k = (await get('/sms/state', 9000)).clear; }, () => k?.no !== no ? { error: '结果未知，请查看短信列表' } : { running: k.run, step: k.step, error: k.run || k.ok ? '' : k.text }, 300000);
        return k.text;
      } finally { await load.sms().catch(() => { }); }
    }, t => t);
  },
  smsread: () => job('正在标为已读', async () => { for (const c of SIMN) { const ids = smsList().filter(m => m.unread && m.card === c).map(m => m.id); if (ids.length) await smsPost('read', { card: c, ids }); } }, '已全部标为已读'),
  async cmd(i) { const [t, n, c] = allCmds()[+i], w = smsWay(); if (await sure(t, `使用${EXN[w]} 发送 ${c} 至 ${n}，按资费计费。`, '发送')) sendSms(w, n, c); },
  async cmdadd() { const r = await sheet({ title: '添加查询指令', fields: [{ k: 'a', label: '查询内容', hint: '剩余流量' }, { k: 'n', label: '发送至' }, { k: 'c', label: '内容' }], yes: '保存', check: v => !v.a.trim() || !v.c.trim() ? '请填写完整' : !/^\+?\d{3,20}$/.test(v.n.trim()) ? '号码无效' : '' }); if (r) job('正在保存', () => savePrefs({ cmds: [...(X.prefs.cmds || []), [r.a.trim(), r.n.trim(), r.c.trim()]].slice(-20) }), '已保存'); },
  cmddel: i => job('正在保存', () => savePrefs({ cmds: X.prefs.cmds.filter((_, k) => k !== +i) }), '已删除'),
  guard: () => job('正在保存', () => devPost('guard', { on: !X.dev.sms.guard }), '已保存'),
  smsnow: () => devJob('正在切换', 'sms', { on: !(X.dev.sms.left > 0) }, X.dev.sms.left > 0 ? '已恢复原网络' : '可接收短信，5 分钟后自动恢复'),
});

/* ------------------------------------------------------------ 远程访问：人在外面时，经过 Tailscale 的加密通道连回来 */
const rmAlert = a => kvs(swr('almsw', '收到新短信时推送至手机', a.to ? `${a.kind === 'ntfy' ? 'ntfy' : 'Bark'}${a.sent_at ? '，上次送达 ' + when(a.sent_at) : ''}` : 'iPhone 使用 Bark，安卓使用 ntfy', a.on))
  + (a.error ? `<div class="alert bad" style="margin:12px 0 0">${ic('warn')}<div>${esc(a.error)}</div></div>` : '')
  + (a.to ? `<div class="acts" style="margin-top:14px">${btn('almtest', '测试')}${btn('almto', '更换地址')}</div>` : '')
  + '<div class="note" style="margin-top:12px">提醒经由 Bark 或 ntfy 服务器，对方仅可见“卡 2 有新短信”。短信内容请在 App 或后台查看。</div>';
const RMS = { off: ['已关闭', ''], starting: ['正在连接', 'warn'], login: ['等待登录', 'warn'], approve: ['等待批准', 'warn'], on: ['已连接', 'ok'], down: ['未连接', 'bad'] };
const rmUrl = u => /^https:\/\/[\w.-]+\/a\/\w+$/.test(u || '');
PAGES.remote = {
  need: ['remote'], every: 5000, tick() { const s = X.remote?.state; if (s === 'starting' || s === 'login') load.remote().catch(() => { }); },
  show() {
    const r = X.remote; if (!r) return page('远程访问', '远程使用 App 和管理后台', '', card('', reading('remote')));
    const [t, k] = RMS[r.state] || RMS.down, soon = r.expires && r.expires - Date.now() / 1000 < 14 * 86400, here = r.ip && location.hostname === r.ip;
    const body = !r.on ? `<div class="note" style="margin-top:12px">登录同一 Tailscale 账号的手机和电脑均可远程连接。全程加密，无需公网 IP。</div>`
      : r.state === 'login' && rmUrl(r.url) ? `<div class="r" style="gap:18px;align-items:center;flex-wrap:wrap;margin-top:14px"><div class="qr" style="margin:0">${qrSvg(r.url)}</div><div style="flex:1;min-width:200px"><b>将 TopFlow 添加到 Tailscale 账号</b><div class="note" style="margin:6px 0 12px">使用手机扫码，或在电脑上打开。没有账号可免费注册个人账号。</div><a class="btn fill" href="${esc(r.url)}" target="_blank" rel="noopener noreferrer">前往登录</a></div></div>`
      : r.state === 'login' ? '<div class="note" style="margin-top:12px">正在获取登录网址，请稍候。长时间无结果时，请检查 TopFlow 是否联网。</div>'
      : r.state === 'approve' ? '<div class="note" style="margin-top:12px">新设备需管理员批准。请在 Tailscale 网站的 Machines 中批准 topflow。</div>'
      : r.state === 'on' ? kvs(kv('远程访问地址', `<span class="mono">${esc(r.ip)}</span> ${lnk('rmcopy', '复制')}`, 'App 自动保存，无需填写'), kv('网页后台', `<span class="mono wr">http://${esc(r.ip)}:9470/admin/</span>`), kv('账号', esc(r.user || '-')), kv('需重新登录', r.expires ? `<span class="${soon ? 'warn' : ''}">${when(r.expires)}</span>` : '不使用', r.expires ? '在 Tailscale 网站的 Machines 中，为 topflow 选择 Disable key expiry' : '')) + (r.why ? `<div class="note" style="margin-top:12px">${esc(r.why)}。</div>` : '') + `<div class="acts" style="margin-top:14px">${btn('rmout', '退出账号')}</div>`
      : `<div class="note" style="margin-top:12px">${esc(r.why || '正在连接 Tailscale，首次约需 15 秒')}</div>`;
    return page('远程访问', '远程使用 App 和管理后台', tag(t, k),
      `${here ? `<div class="alert ok">${ic('check')}<div>当前为远程连接。关闭远程访问后，网页立即断开。</div></div>` : ''}<div class="g g53"><div class="col">${card('加密通道', kvs(swr('rmsw', '允许远程访问', r.on ? '' : '默认关闭', r.on)) + body, { sub: '基于 Tailscale' })}
      ${card('新短信推送提醒', rmAlert(r.alert), { sub: '仅注明 SIM 卡，不含内容和号码' })}</div>
      <div class="col">${card('手机设置步骤', table(['', '操作'], [['1', '安装 Tailscale。App Store 无法搜索到时请使用境外账号；安卓请从官网下载'], ['2', '登录 TopFlow 所用的账号，允许添加 VPN 配置'], ['3', '连接设备的无线局域网后打开一次 TopFlow App，远程地址将自动保存'], ['4', '外出时打开 Tailscale，正常使用 App']]))}
      ${card('注意事项', '<div class="note">手机仅支持同时运行一个 VPN，请先关闭其他代理 App。</div><div class="note" style="margin-top:10px">远程仅可访问 App 和管理后台，且需要密码。局域网内的其他设备和端口无法访问。</div><div class="note" style="margin-top:10px">远程访问消耗设备流量。直连失败时经境外中转，速度较慢。</div>')}</div></div>`);
  }
};
const rmPost = async (p, b) => { X.remote = await post('/remote/' + p, b, 30000); };
Object.assign(DO, {
  async rmsw() {
    const on = X.remote.on; if (on && !await sure('关闭远程访问', location.hostname === X.remote.ip ? '当前为远程连接，关闭后立即断开，需连接设备的无线局域网才能重新打开。' : '关闭后无法远程连接 TopFlow。重新打开时无需再次登录。', '关闭', true)) return;
    job('正在保存', () => rmPost('set', { on: !on }), on ? '远程访问已关闭' : '已打开，请继续登录 Tailscale');
  },
  async rmout() { if (await sure('退出 Tailscale 账号', '将从 Tailscale 账号中移除 TopFlow，之后无法远程连接。', '退出', true)) job('正在退出', () => rmPost('logout'), '已退出'); },
  rmcopy: () => copy(X.remote.ip),
  almsw: () => { const a = X.remote.alert; return !a.on && !a.to ? DO.almto() : job('正在保存', () => rmPost('alert', { on: !a.on }), a.on ? '提醒已关闭' : '新短信提醒已打开'); },
  async almto() {
    const a = X.remote.alert, rnd = 'topflow-' + [...crypto.getRandomValues(new Uint8Array(10))].map(x => 'abcdefghijkmnpqrstuvwxyz23456789'[x % 32]).join('');
    const r = await sheet({ title: '新短信推送提醒', html: `<div class="note" style="margin-bottom:12px"><b>iPhone：</b>安装 Bark，复制首页显示的地址并粘贴到下方。<br><b>安卓：</b>安装 ntfy 并订阅 <span class="mono" style="user-select:all">${rnd}</span>，下方填写 <span class="mono" style="user-select:all">https://ntfy.sh/${rnd}</span>。知道该名称的人均可收到提醒。</div>`,
      fields: [{ k: 't', label: '推送地址', value: a.to, hint: 'https://api.day.app/…' }, { k: 'k', label: '推送服务', value: a.kind === 'ntfy' ? 'ntfy' : 'bark', opts: [['bark', 'Bark'], ['ntfy', 'ntfy']] }], yes: '打开提醒', check: v => /^https:\/\/[^\s/]+\/\S{4,}$/.test(v.t.trim()) ? '' : '须填写以 https:// 开头的完整地址' });
    if (!r) return;
    /* Bark 首页复制出来的，后面常带着一句示例文字：只要前两段 */
    const m = r.t.trim(), t = /^https:\/\/api\.day\.app\//.test(m) ? m.split('/').slice(0, 4).join('/') : m, k = /^https:\/\/ntfy\.sh\//.test(t) ? 'ntfy' : /^https:\/\/api\.day\.app\//.test(t) ? 'bark' : r.k;
    if (await job('正在保存', () => rmPost('alert', { on: true, to: t, kind: k }))) DO.almtest();
  },
  almtest: () => job('正在发送测试消息', async () => { try { await rmPost('test'); } finally { await load.remote().catch(() => { }); } }, '测试消息已发送，请查看手机'),
});

/* ------------------------------------------------------------ 电源和维护 */
const ZN = { 'cpuss-0': '处理器', battery: '电池', 'sys-therm-4': '机身', 'mdmss-0': '5G 基带', pmx75_tz: '电源芯片' };
/* 关闭：75° 以下不转的曲线，见 link/src/dev.c 的 fan_set */
const fanMode = () => { const c = S.cooling || {}, m = c.fan?.mode; return m === 'custom' && (c.custom_curve || []).some(p => !p.pwm && p.temperature_celsius >= 75) ? 'off' : m; };
const REC = { online: '网络正常', offline: '网络中断，正在恢复', cooldown: '刚完成重连，稍后检测', limit_reached: '重连次数已达上限，请稍后再试', waiting: '等待首次检测', waiting_cellular: '等待蜂窝网络就绪', manual_pause: '蜂窝数据已关闭，检测暂停', clock_unavailable: '等待设备校准时间', storage_failed: '设置保存失败' };
PAGES.power = {
  need: ['charge', 'rec', 'dev', 'log'], every: 12000,
  show() {
    const b = S.battery || {}, c = X.charge, d = S.power?.direct_supply, co = S.cooling, r = X.rec?.config, rb = S.reboot_schedule || {}, w = Math.abs(n0(b.bat_ua) / 1e6 * n0(b.bat_uv) / 1e6), hot = S.thermal?.protection?.active, sc = X.prefs.scenes || [];
    return page('电源与维护', '电池、散热、省电和自动恢复', tag(hot ? '过热保护中' : '温度正常', hot ? 'bad' : 'ok'),
      parts('power', [['bat', '电池', `${card('电池', `<div class="r sb"><div>${num(b.percent ?? '-', '%')}</div><span class="dim">${b.charger_connect ? '电源供电' : '电池供电'}</span></div><div style="margin:8px 0 12px">${bar(b.percent)}</div>` + kvs(d?.supported ? swr('dps', '接通电源时直接供电', '接通电源时不经电池供电，以减少电池损耗', d.enabled) : '', c?.supported ? swr('charge', '优化电池充电', c.disabled ? '接通电源时充电至 100%' : c.active ? '电量保持在约 80%' : '长时间接通电源时，电量降至 80%', !c.disabled) : '', c?.active && !c.disabled ? kv('外出前充满', btn('chargenow', '充电至 100%', { cls: 's' })) : '', kv(b.charger_connect ? '充电功率' : '放电功率', w.toFixed(1) + ' W'), kv('电池温度', b.temp != null ? b.temp + '°' : '-'), kv('电池电压', b.bat_uv ? (b.bat_uv / 1e6).toFixed(2) + ' V' : '-')))}`], ['cool', '风扇与散热', `${card('风扇与散热', co ? kvs(kv('风扇', seg('fan', [['off', '关闭'], ['automatic', '原厂'], ['custom', '曲线'], ['always_on', '常开']], fanMode()), fanMode() === 'off' ? '机身高于 75° 时自动打开' : `当前 ${n0(co.fan?.speed_percent)}%`), kv('液冷', seg('liq', [['automatic', '自动'], ['low', '低'], ['high', '高']], co.liquid?.mode)), ...(S.thermal?.zones || []).filter(z => ZN[z.name]).map(z => kv(ZN[z.name], Math.round(z.celsius) + '°'))) : '无法读取风扇')}`], ['care', '自动维护', `${card('自动维护', r ? kvs(swr('rec', '断网自动恢复', REC[X.rec.status] || '连续多次检测失败时重新连接卡 1', r.enabled), swr('recboot', '恢复失败时重新启动', '6 小时内最多一次', r.reboot_after_failures), swr('rb', '每天定时重新启动', rb.oem_conflict ? '原厂定时重新启动已打开' : '', rb.enabled), kv('重新启动时间', `${esc(rb.time || '-')} ${lnk('rbtime', '编辑')}`)) : reading('rec'))}`], ['more', '重新启动与方案', `<div class="g g2"><div class="col">${card('重新启动与关机', `<div class="acts">${btn('redial', '重新拨号', { ic: 'refresh' })}${btn('reboot', '重新启动设备')}${btn('poweroff', '关机', { cls: 'danger' })}</div><div class="note" style="margin-top:12px">关机后仅可通过电源键开机。已运行 ${long(n0(S.system?.uptime))}。</div>`)}</div>
      <div class="col">${card('SIM 卡方案', sc.map((s, i) => kv(`<b>${esc(s.name)}</b>`, btn('scene:' + i, '切换', { cls: 's' }) + lnk('scenedel:' + i, '删除', 'bad'), esc([s.lines.map((o, k) => o ? EXN[k] : '').filter(Boolean).join('、') + ' 打开', s.fan ? '风扇' + { off: '关闭', automatic: '原厂', custom: '曲线', always_on: '常开' }[s.fan] : ''].filter(Boolean).join('，')))).join('') || '<div class="note">将当前设置保存为方案，例如“在家”“外出”，点按即可切换。</div>', { sub: '同时设置多张卡的开关和风扇', r: btn('sceneadd', '添加方案', { cls: 's', ic: 'plus' }) })}
      ${card('电源键', kv('双击电源键', pickl('dbl', [['none', '无操作'], ['redial', '重新拨号'], ['node', '切换代理节点']], X.dev?.screen?.sleep_double_press || 'none', '双击电源键')))}</div></div>`]]));
  }
};
const recSave = (o, ok) => job('正在保存', async () => { const c = X.rec.config; X.rec = await post('/admin/recovery', { enabled: c.enabled, interval_seconds: c.interval_seconds, failure_threshold: c.failure_threshold, cooldown_seconds: c.cooldown_seconds, max_redials: c.max_redials, reboot_after_failures: c.reboot_after_failures, probe_urls: c.probe_urls, ...o }); }, ok);
Object.assign(DO, {
  fan: m => job('正在保存', () => devPost('fan', { mode: m }), m === 'off' ? '风扇已关闭' : '风扇已设置'), liq: m => job('正在保存', () => control('cooling.liquid.set_mode', { mode: m }), '液冷已设置'),
  charge: () => job('正在保存', async () => { await control('battery.charge_protection.set', { disabled: !X.charge.disabled }); await load.charge(); }, '已保存'), chargenow: () => job('正在保存', () => control('battery.charge_protection.release'), '本次充电至 100%'),
  dps: () => job('正在保存', () => control('power.direct_supply.set', { enabled: !S.power.direct_supply.enabled }), '已保存'),
  rec: () => recSave({ enabled: !X.rec.config.enabled }, '已保存'),
  async recboot() { const on = X.rec.config.reboot_after_failures; if (on || await sure('恢复失败时重新启动', '长时间断网时自动重新启动，6 小时内最多一次。', '打开')) recSave({ reboot_after_failures: !on }, '已保存'); },
  rb: () => job('正在保存', () => control('schedule.reboot.set', { enabled: !S.reboot_schedule?.enabled, time: S.reboot_schedule?.time || '04:00' }), '已保存'),
  async rbtime() { const r = await sheet({ title: '重新启动时间', fields: [{ k: 't', label: '时间', type: 'time', value: S.reboot_schedule?.time || '04:00' }], yes: '保存', check: v => /^([01]\d|2[0-3]):[0-5]\d$/.test(v.t) ? '' : '时间无效' }); if (r) job('正在保存', () => control('schedule.reboot.set', { enabled: !!S.reboot_schedule?.enabled, time: r.t }), '已保存'); },
  async reboot() { if (await sure('重新启动设备', `${S.clients?.list?.length || 0} 台设备将断网，约 2 分钟后恢复。`, '重新启动')) job('正在重新启动', () => cut(() => control('device.reboot')), '设备正在重新启动'); },
  async poweroff() { if (await sure('关机', '关机后仅可通过电源键开机。', '关机', true)) job('正在关机', () => cut(() => control('device.poweroff')), '设备正在关机'); },
  dbl: v => job('正在保存', () => devPost('screen', { sleep_double_press: v }), '已保存'),
  async sceneadd() { const r = await sheet({ title: '添加 SIM 卡方案', fields: [{ k: 'n', label: '名称', hint: '外出' }, ...[0, 1, 2].map(i => ({ k: 'l' + i, label: EXN[i] + ' 数据', value: use(line(i)) ? '1' : '', opts: [['1', '打开'], ['', '关闭']] })), { k: 'f', label: '风扇', value: fanMode() || '', opts: [['', '不更改'], ['off', '关闭'], ['automatic', '原厂'], ['custom', '曲线'], ['always_on', '常开']] }], yes: '保存', check: v => !v.n.trim() ? '请填写名称' : !v.l0 && !v.l1 && !v.l2 ? '至少保留一张卡' : '' }); if (r) job('正在保存', () => savePrefs({ scenes: [...(X.prefs.scenes || []), { name: r.n.trim(), lines: [!!r.l0, !!r.l1, !!r.l2], fan: r.f }].slice(-12) }), '已保存'); },
  scenedel: i => job('正在保存', () => savePrefs({ scenes: X.prefs.scenes.filter((_, k) => k !== +i) }), '已删除'),
  async scene(i) {
    const s = X.prefs.scenes[+i]; if (!await sure('切换到' + s.name, '将短暂断网。', '切换')) return;
    job('正在切换到' + s.name, async () => { for (const on of [true, false]) for (let k = 0; k < 3; k++) if (s.lines[k] === on && line(k) && line(k).on !== on) { await devPost('line', { id: SIMN[k], on }); await follow(load.dev, () => ({ running: X.dev.job.state === 'running', step: `${EXN[k]}：${X.dev.job.step}`, error: X.dev.job.state === 'failed' ? X.dev.job.error : '' }), 240000, () => post('/dev/dismiss')); } if (s.fan && fanMode() !== s.fan) await devPost('fan', { mode: s.fan }); }, '已切换到' + s.name);
  },
});
