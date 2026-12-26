'use strict';
/* TopFlow 管理后台：升级。安装包传到设备上，设备自己检查、安装；中途服务会换成新的，所以做到哪一步每次都去问。SPDX-License-Identifier: MIT */
const UP = { pct: -1 };          /* 正在传：0 到 100 */
const upFail = j => ({ failed: '未安装，版本未变更', undone: `安装失败，已自动回退 ${j.from || '原版本'}`, broken: '安装中断' }[j.state]);
const fotaSay = f => f.installing ? '正在安装系统更新，请勿断电' : !f.block ? '' : f.ok ? '自动更新和手动更新均停用' : '部分未生效，稍后自动重试';
PAGES.update = {
  need: ['update', 'sys', 'dev'], every: 15000,
  show() {
    const u = X.update, j = u?.job || {}, look = j.what === 'look', b = S.battery, going = busy && UP.on;
    if (!u) return page('软件更新', '', '', card('', reading('update')));
    const end = !going && j.state && !(look && j.state !== 'failed') ? (j.state === 'done'
      ? `<div class="alert ok">${ic('check')}<div><b>${j.what === 'back' ? '已回退' : '安装完成'} ${esc(j.to)}</b><span>${when(j.at)}，原版本 ${esc(j.from || '-')}</span></div>${lnk('updrop', '好')}</div>`
      : j.state === 'running' ? `<div class="alert">${ic('refresh', 18, 'spin')}<div>${esc(j.text || '正在更新')}</div></div>`
      : `<div class="alert bad">${ic('warn')}<div><b>${look ? '此安装包不可用' : esc(upFail(j))}</b><span>${esc(j.text)}${j.state === 'broken' ? '。屏幕或网络异常时请重新安装；后台无法打开时请使用数据线安装' : ''}</span></div>${lnk('updrop', '好')}</div>`) : '';
    const ready = !going && look && j.state === 'ready';
    return page('软件更新', `当前版本 ${esc(u.version)}${u.app ? '，配套 App ' + esc(u.app) : ''}`, '',
      `${UP.err && !going ? `<div class="alert bad">${ic('warn')}<div><b>未上传</b><span>${esc(UP.err)}</span></div>${lnk('uperr', '好')}</div>` : ''}${end}<div class="g g53"><div class="col">${card(ready ? `${esc(j.to)} 已上传并通过检查` : '安装新版本', `${going ? `<div class="gauge" role="progressbar" aria-label="上传进度" aria-valuemin="0" aria-valuemax="100" aria-valuenow="${Math.max(0, UP.pct)}"><i style="width:${UP.pct < 0 ? 100 : UP.pct}%"></i></div><div class="note" style="margin:12px 0">${esc(busy)}。请勿关闭网页或断开电源。</div>` : ''}
        <div class="acts">${ready ? btn('upgo', `安装 ${j.to}`, { cls: 'fill', ic: 'check' }) + btn('updrop', '取消安装') : btn('uppick', '选择安装包', { cls: 'fill', ic: 'save' })}</div>
        <div class="note" style="margin-top:12px">选择 topflow-screen-版本号.tar.gz（或 .tar），无需解压。安装约 1 分钟，期间屏幕短暂黑屏，网页和网络短暂中断。设置保留。</div>`)}
      ${u.log ? card('安装记录', `<pre class="mono wr" tabindex="0">${esc(u.log)}</pre>`, { r: btn('upcopy', '复制') }) : ''}</div>
      <div class="col">${card('上一版本', u.prev ? kvs(kv('版本', esc(u.prev.version)), kv('替换时间', when(u.prev.at))) + `<div class="acts" style="margin-top:14px">${btn('upback', `回退 ${u.prev.version}`)}</div><div class="note" style="margin-top:12px">仅替换程序，设置不变。回退后可再次恢复。</div>` : blank('save', '暂无上一版本', '更新后，旧版本保留在此处。'))}
      ${X.dev?.fota ? card('中兴系统更新', swr('fota', '阻止系统更新', fotaSay(X.dev.fota), X.dev.fota.block) + '<div class="note">系统更新由中兴提供，可能移除 TopFlow。TopFlow 更新不受影响。</div>') : ''}
      ${card('安装失败处理', '<div class="note">新版本无法启动时自动回退。安装前自动备份设置，见“备份与安全”。安装包可完全控制设备，仅安装本项目提供的文件。</div>')}
      ${card('', kvs(kv('设备剩余空间', u.free ? gb(u.free) : '-'), b ? kv('电量', `${n0(b.percent)}%${b.charger_connect ? '，已接电源' : ''}`) : ''))}</div></div>`);
  }
};
/* 用 XMLHttpRequest：fetch 不说传了多少 */
const upSend = f => new Promise((yes, no) => {
  const x = new XMLHttpRequest(); x.open('POST', '/admin/update/package'); x.setRequestHeader('authorization', 'Bearer ' + token); x.setRequestHeader('content-type', 'application/octet-stream');
  x.upload.onprogress = e => { used = Date.now(); UP.pct = Math.floor(e.loaded / f.size * 100); step(UP.pct < 100 ? `正在上传到设备，${UP.pct}%` : '正在写入设备'); };
  x.onload = () => { let j = null; try { j = JSON.parse(x.responseText); } catch (e) { /* 不是 */ } if (x.status === 401) { out('登录已过期，请重新登录'); no(new Fail('', 'login')); } else if (x.status !== 200) no(new Fail(reason(j))); else yes(j); };
  x.onerror = () => no(new Fail('传输中断，请重试')); x.send(f);
});
/* 问到做完为止。中途连不上是正常的；退回到没有这一页的旧版时，只会得到“没有这个功能” */
async function upFollow(most) {
  const end = Date.now() + most; let old = 0;
  while (Date.now() < end) {
    await wait(1000); fails = 0; used = Date.now();
    try { const r = await http('GET', '/admin/update', undefined, 5000); if (r.status === 200) { X.update = r.j; old = 0; if (r.j.job.state !== 'running') return r.j.job; step(r.j.job.text); } else if (r.status === 404 && ++old > 5) return { state: 'done', old: 1 }; }
    catch (e) { step('正在等待设备恢复'); }
  }
  throw new Fail('长时间无结果，稍后重新打开此页');
}
const upWeak = () => { const b = S.battery; return b && n0(b.percent) < 20 && !b.charger_connect ? '电量过低，请连接电源后更新' : ''; };
async function upDo(what, to) {
  if (upWeak()) return toast(upWeak());
  UP.on = 1; UP.pct = -1; let r = null;
  await job(what === 'back' ? '正在回退' : '正在准备', async () => { await cut(() => post('/admin/update', { do: what, to }, 30000)); r = await upFollow(420000); if (r.state !== 'done') throw new Fail(upFail(r) || '安装失败'); }, what === 'back' ? '已回退，正在重新打开' : '安装完成，正在重新打开');
  UP.on = 0; paint(); if (r?.state === 'done') { await wait(1200); location.reload(); }
}
const upAsk = async j => { if (await sure(`安装 ${j.to}`, `当前版本 ${X.update.version}。安装约 1 分钟，期间屏幕短暂黑屏，网页断开数秒。设置保留。`, '安装')) upDo('install', j.to); };
addEventListener('beforeunload', e => { if (busy && UP.on && UP.pct >= 0) e.preventDefault(); });
Object.assign(DO, {
  uppick() {
    UP.err = '';
    pickFile('.gz,.tgz,.tar,application/gzip,application/x-gzip,application/x-tar', async f => {
      let j = null, u = X.update; const no = t => { UP.err = t; paint(); };
      if (/source/i.test(f.name)) return no('此文件为源码包，请选择名称不含 source 的文件');
      if (f.size < 1e6 || f.size > (u?.max || 2e8)) return no('非 TopFlow 安装包');
      UP.on = 1; UP.pct = 0;
      await job('正在上传到设备，0%', async () => {
        try {
          u = X.update = await get('/admin/update');        /* 先问一声：登录过期、空间不足，不用等传完 */
          if (u.free && u.free < f.size * 1.2 + 9e7) throw new Fail('存储空间不足，请先清理数据');
          await upSend(f); UP.pct = -1; step('正在检查安装包'); j = await upFollow(180000); if (j.state !== 'ready') throw new Fail(j.text || '此安装包不可用');
        } catch (e) { if (e.kind !== 'login' && !j) UP.err = e.message; throw e; }
      });
      UP.on = 0; paint(); if (j?.state === 'ready') upAsk(j);
    });
  },
  async fota() { const f = X.dev.fota; if (f.installing) return toast('正在安装系统更新，请勿断电'); if (f.block && !await sure('允许系统更新', '中兴可能自动更新系统，更新后 TopFlow 可能被移除。', '允许', true)) return; job('正在保存', () => devPost('fota', { on: !f.block }), f.block ? '已允许系统更新' : '已阻止系统更新'); },
  uperr() { UP.err = ''; paint(); },
  upgo: () => upAsk(X.update.job),
  updrop: () => job('正在清除', () => post('/admin/update', { do: 'drop' })),
  async upback() { const v = X.update.prev.version; if (await sure(`回退 ${v}`, `当前的 ${X.update.version} 将替换为 ${v}，设置不变。约 1 分钟，期间屏幕短暂黑屏，网页断开数秒。${X.update.prev.web ? '' : v + ' 不支持网页更新，之后需使用数据线安装新版本。'}`, '回退', true)) upDo('back', v); },
  upcopy: () => copy(X.update.log),
});
