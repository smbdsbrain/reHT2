'use strict';
const $ = s => document.querySelector(s);
const $$ = s => [...document.querySelectorAll(s)];
const data = JSON.parse($('#matrix-data').textContent);
$('#matrix-data').remove();
const repo = 'https://github.com/smbdsbrain/reHT2';
const preview = ['file:', ''].includes(location.protocol) || ['localhost','127.0.0.1','[::1]'].includes(location.hostname);
const statuses = data.sets ? ['Совпало','Отличается','Не проверено'] : ['Подтверждено','Отличается','Не протестировано','Не реализовано'];
const editions = ['Steam','GOG','CD 8.0'];
const types = ['ok','diff','wait','todo'].slice(0,statuses.length);
const signs = ['check','alert','clock','cross'];
const cls = ['green','amber','grey','red'];
const fmt = n => n.toLocaleString('ru-RU').replace(/(\d)(?=(\d{3})+$)/g, '$1\u00a0');
const icons = {
  play:'M6 3.5v17L20 12z',
  up:'M6 18 18 6M6 6h12v12',
  down:'m6 9 6 6 6-6',
  arrow:'m9 5 7 7-7 7',
  back:'m15 5-7 7 7 7',
  search:'M18 10a8 8 0 1 1-16 0 8 8 0 1 1 16 0M16 16l6 6',
  filter:'M3 6h5m5 0h8M3 17h9m5 0h4M8 3v6h5V3H8Zm4 11v6h5v-6h-5Z',
  cross:'M5 5l14 14M5 19 19 5',
  check:'m4 12 5 5L20 6',
  info:'M22 12a10 10 0 1 1-20 0 10 10 0 1 1 20 0M12 11v6m0-10v.5',
  alert:'M12 4v10m0 5v.5',
  clock:'M22 12a10 10 0 1 1-20 0 10 10 0 1 1 20 0M12 6v6l4 2',
  disc:'M22 12a10 10 0 1 1-20 0 10 10 0 1 1 20 0M14 12a2 2 0 1 1-4 0 2 2 0 1 1 4 0M5.5 12A6.5 6.5 0 0 1 12 5.5M18.5 12a6.5 6.5 0 0 1-6.5 6.5',
  steam:'M1 14.5a11 11 0 1 1 3.5 6l3.2 1.2a5 5 0 0 0 6.1-3.5l4.8-3.5a6.3 6.3 0 1 0-8.5-6l-3.3 4.1-5.8-2.4zm15.3-2a3.7 3.7 0 1 1 0-7.4 3.7 3.7 0 1 1 0 7.4zM8 14l-6.8-2.8v2.6L7 16a2.1 2.1 0 1 0 1-2Z',
  gog:'M3 6h18v13H3zM6 9v7m4-7v7m4-7v7m4-7v7',
  github:'M12 1a11 11 0 0 0-3.5 21.44c.56.11.76-.24.76-.54l-.02-2.08c-3.07.65-3.72-1.3-3.72-1.3-.5-1.3-1.22-1.62-1.22-1.62-1-.7.07-.7.07-.7 1.12.09 1.7 1.16 1.7 1.16 1 1.69 2.6 1.21 3.21.93.1-.71.39-1.21.7-1.49-2.46-.28-5.03-1.21-5.03-5.44 0-1.2.42-2.17 1.13-2.94-.12-.28-.5-1.41.11-2.91 0 0 .92-.3 3.03 1.13a10.45 10.45 0 0 1 5.51 0c2.11-1.43 3.03-1.13 3.03-1.13.61 1.5.23 2.63.11 2.91a4.25 4.25 0 0 1 1.13 2.94c0 4.23-2.58 5.15-5.04 5.44.4.34.75 1.01.75 2.03l-.01 3.07c0 .3.19.65.76.54A11 11 0 0 0 12 1Z',
  truck:'M1 17V5h13v12h-4m-7 0H1m13-9h5l4 5v4h-1m-5 0h-3m3-8v4h5M9 17a2.5 2.5 0 1 1-5 0 2.5 2.5 0 0 1 5 0Zm13 0a2.5 2.5 0 1 1-5 0 2.5 2.5 0 0 1 5 0Z',
  gauge:'M4 19a10 10 0 1 1 16 0H4ZM12 6v2M5.5 12H7M17 12h1.5M7 8.5l1 1M12 15l4-7M13 15a1 1 0 1 1-2 0 1 1 0 1 1 2 0',
  radio:'M6 7h12v15H6zM8 7V1m6 6V5h2v2m-7 4h6m-6 3h6m-6 3h2m4 2v.1M19 3q3 2 2 5M3 11v3',
  people:'M13 8a4 4 0 1 1-8 0 4 4 0 1 1 8 0M2 21v-2a5 5 0 0 1 5-5h4a5 5 0 0 1 5 5v2H2ZM16 5a4 4 0 0 1 0 7m2 3q4 1 4 6h-3',
  flag:'M4 22V3m0 1c6-5 10 4 17 0v11c-8 4-11-5-17 0M5 9c6-4 10 4 16 .3M10 3v11m5-9v10',
  fuel:'M3 21V3h11v18M1 21h15M3 11h11m0 2h2q2 0 2 2v2a2 2 0 0 0 4 0V9l-5-5m2 4v3h3',
  map:'M2 5l7-3 6 3 7-3v17l-7 3-6-3-7 3zM9 2v17m6-14v17',
  sign:'M12 1v2m0 6v3m0 6v4M3 3h15l4 3-4 3H3zM21 12H6l-4 3 4 3h15z',
  save:'M3 3h14l4 4v14H3ZM7 3v7h9V3M7 21v-7h10v7',
  wheel:'M22 12a10 10 0 1 1-20 0 10 10 0 1 1 20 0M2 12Q12 6 22 12M2 13q9 0 9 9m2 0q1-9 9-9m-10 0h.1',
  menu:'M3 4h18v16H3zM7 8h10M7 12h10M7 16h6',
  cube:'M12 2 2 7v10l10 5 10-5V7ZM2 7l10 5 10-5M12 12v10',
  camera:'M2 7h5l2-3h6l2 3h5v13H2ZM16 13a4 4 0 1 1-8 0 4 4 0 1 1 8 0',
  sun:'M17 12a5 5 0 1 1-10 0 5 5 0 1 1 10 0M12 1v3m0 16v3M1 12h3m16 0h3M4 4l2 2m12 12 2 2M4 20l2-2M18 6l2-2',
  signal:'M7 2h10v20H7ZM12 6v.4m0 5.4v.4m0 5.4v.4M4 5l3 3M4 11l3 3m10-6 3-3m-3 9 3-3',
  service:'M21 6l-5 5-3-3 5-5a6 6 0 0 0-8 7L3 17a3 3 0 0 0 4 4l7-7a6 6 0 0 0 7-8Z',
  trailer:'M2 5h20v11H2ZM18 18v2M9 18a2 2 0 1 1-4 0 2 2 0 1 1 4 0',
  sound:'M3 9h4l5-5v16l-5-5H3zM16 8q4 4 0 8m3-11q7 7 0 14',
  gear:'M4 4v8h16V4M12 4v16M4 12v8M2 4h4m4 0h4m4 0h4M2 20h4m4 0h4',
  lock:'M4 10h16v11H4zM7 10V7a5 5 0 0 1 10 0v3M12 14v3',
  siren:'M3 18h18v3H3zM6 18V12a6 6 0 0 1 12 0v6M12 1v2M3 4l2 2m14 0 2-2M9 14v-2q0-2 2-3',
  network:'M9 2h6v6H9ZM2 16h6v6H2Zm14 0h6v6h-6ZM5 16v-4h14v4m-7-8v4',
  case:'M2 7h20v14H2zM8 7V3h8v4M2 12q10 5 20 0M12 13v4',
  route:'M8 5a3 3 0 1 1-6 0 3 3 0 0 1 6 0M22 19a3 3 0 1 1-6 0 3 3 0 0 1 6 0M8 5h9a3.5 3.5 0 0 1 0 7H7a3.5 3.5 0 0 0 0 7h9',
};
const esc = s => String(s).replaceAll('&', '&amp;').replaceAll('<','&lt;').replaceAll('>','&gt;').replaceAll('"','&quot;');
function icon(name) {
  const full = ['github','steam','play'].includes(name);
  return `<svg aria-hidden="true" viewBox="0 0 24 24" fill="${full?'currentColor':'none'}" stroke="${full?'none':'currentColor'}" stroke-width="1.85" stroke-linecap="round" stroke-linejoin="round"><path fill-rule="evenodd" d="${icons[name]}"/></svg>`;
}
$$('[data-icon]').forEach(x=> x.innerHTML=icon(x.dataset.icon));
function setupResources({sets,hosts,game}) {
  const pack=$('#pack-select'), host=$('#pack-platform'), program=$('#pack-program');
  if (!game.length) {
    program.options[0].disabled=true;
    program.value='sets';
  }
  $('#pack-count').textContent=fmt(sets.length);
  pack.add(new Option('Все наборы',''));
  host.add(new Option('Все платформы',''));
  for (const row of sets) pack.add(new Option(row.title,row.id));
  for (const [id,label] of Object.entries(hosts)) host.add(new Option(label,id));
  function draw() {
    const source=program.value==='game' ? game : sets;
    const records=source.filter(r=>(!pack.value || pack.value===r.id) && (!host.value || r.platforms.includes(host.value)));
    $('#pack-list').innerHTML=records.map(r=>`
      <article>
        <div><h3>${esc(r.title)}</h3><small>${esc(r.mode || r.id+' · v'+r.version)}</small></div>
        <div><b>Форматы и загрузка</b>${esc(r.format)}</div>
        <div><b>Поведение в reHT2</b>${esc(r.behavior)}</div>
        <div><b>Проверено на</b>${r.platforms.map(id=>esc(hosts[id])).join('<br>')}</div>
      </article>`).join('') || '<p>Для этой пары пока нет измерений.</p>';
  }
  program.onchange=pack.onchange=host.onchange=draw;
  draw();
}
if (data.resources) setupResources(data.resources);
const PAGE=12;
let mode='cases', edition=0, status=-1, page=1, group='', filtered=[], current='';
const query=$('#query'), dialog=$('#dialog');
const statusTag = i=>`<span class="status ${cls[i]}"><b>${icon(signs[i])}</b>${statuses[i]}</span>`;
const digitPaths=['M3 2H17','M18 4V17','M18 23V36','M17 38H3','M2 36V23','M2 17V4','M3 20H17'];
const digits=['012345','12','01643','01623','5612','05623','056234','012','0123456','012356'];
function lcd(percent) {
  const size=percent.length*26+39;
  const text=[...percent].map((c,i)=>{
    const parts= c===',' ? '<path stroke="#182216" d="M12 37l-2 5"/>' :
      digitPaths.map((d,n)=>`<path stroke="#182216" opacity="${digits[c].includes(String(n))?1:.06}" d="${d}"/>`).join('');
    return `<g transform="translate(${i*26+6},0)">${parts}</g>`;
  }).join('');
  return `<svg viewBox="0 -2 ${size} 49" stroke-width="4" fill="none" aria-hidden="true"><g transform="translate(4 0) skewX(-6)">${text}
    <g transform="translate(${size-30} 18)" stroke="#182216" stroke-width="3"><circle cx="4" cy="5" r="4"/><circle cx="19" cy="17" r="4"/><path d="M2 22 21 0"/></g></g></svg>`;
}
const code = r=>Number(r[4][edition]);
function displaySummary() {
  const rows=data[mode], total=rows.length, counts=statuses.map(()=>0);
  rows.forEach(r=> counts[code(r)]++);
  $$('[data-ed]').forEach(x=>x.setAttribute('aria-pressed',Number(x.dataset.ed)===edition));
  $$('[data-mode]').forEach(x=>{
    x.setAttribute('aria-pressed',x.dataset.mode===mode);
    x.querySelector('span').textContent=fmt(data[x.dataset.mode].length);
  });
  const percent=(100*counts[0]/total).toFixed(1).replace(/\.0$/,'').replace('.',',');
  $('#digits').innerHTML=lcd(percent);
  $('#metric').textContent='Подтверждено '+fmt(counts[0])+' из '+fmt(total)+' '+(mode==='cases'?'сценариев':'объектов');
  $('#meter').setAttribute('aria-label',percent+'% подтверждено. '+counts.map((n,i)=>statuses[i]+' '+n).join(', '));
  $('#meter').innerHTML=counts.map((n,i)=>n?`<span class="${cls[i]}" style="flex:${n}"></span>`:'').join('');
  $('#legend').innerHTML=counts.map((n,i)=>`<button class="${cls[i]}" data-status="${i}" aria-pressed="${status===i}"><i></i>${statuses[i]} <b>${fmt(n)}</b></button>`).join('');
  if (!data.sets) $('#cd-note').hidden=edition!==2;
  const groups=[...new Set(rows.map(r=>r[1]))].sort((a,b)=>data.sections[a][0].localeCompare(data.sections[b][0],'ru'));
  if (!groups.includes(group)) group='';
  $('#group').innerHTML='<option value="">Все разделы</option>'+groups.map(k=>`<option value="${k}">${esc(data.sections[k][0])}</option>`).join('');
  $('#group').value=group;
}
const normalize = s=>s.toLowerCase().replaceAll('ё','е');
const period = s=>esc(s)+(/[.?!…]$/.test(s)?'':'.');
const nameOf = row=>row[2];
function drawCards() {
  const rows=data[mode], words=normalize(query.value.trim()).split(/\s+/);
  const active=status>=0 || group || words[0];
  filtered=rows.filter(r=>{
    if ((status>=0 && code(r)!==status) || (group && r[1]!==group)) return false;
    if (!words[0]) return true;
    const title=data.sections[r[1]][0];
    const content=normalize([r[0],title, r[2], ...(mode==='objects'?[data.kinds[r[3]][0]]:[r[3],r[5],r[6],r[7]])].join(' '));
    return words.every(w=>content.includes(w));
  });
  const end=Math.ceil(filtered.length/PAGE);
  page=Math.max(1,Math.min(end,page));
  $('.result').hidden=!active;
  $('#found').textContent=(status===-1?'Найдено':statuses[status])+' · '+fmt(filtered.length);
  $$('#legend button').forEach((x,i)=>x.setAttribute('aria-pressed',i===status));
  $('#empty').hidden=!!filtered.length;
  $('#cards').innerHTML=filtered.slice((page-1)*PAGE,page*PAGE).map(r=>{
    const [label,logo]=data.sections[r[1]], title=nameOf(r);
    const summary=mode==='cases'?r[3]:data.kinds[r[3]][1]+'.';
    return `<button class="card" data-id="${esc(r[0])}" aria-haspopup="dialog">
      <span class="line"><span class="category">${icon(logo)}${esc(label)}</span>${statusTag(code(r))}</span>
      <strong>${esc(title)}</strong><span class="desc">${esc(summary)}</span><span class="arrow">${icon('arrow')}</span>
    </button>`;
  }).join('');
  const move=(n,s,attr='')=>`<button data-page="${n}" ${attr} ${n===page?'aria-current="page"':''} ${n<1||n>end?'disabled':''}>${s}</button>`;
  const indices=[...new Set([1,page-1,page,page+1,end])].filter(n=>n>0&&n<=end);
  $('#pages').innerHTML=end<2?'':move(page-1,icon('back'),'aria-label="Предыдущая страница"')+
    indices.map((n,i)=>(n-indices[i-1]>1?'<span>…</span>':'')+move(n,fmt(n))).join('')+
    move(page+1,icon('arrow'),'aria-label="Следующая страница"');
}
function save() {
  const p=new URLSearchParams();
  if (data.sets) {
    for (const [k,v] of new URLSearchParams(location.hash.slice(1))) if (k==='pack'||k==='host') p.set(k,v);
  }
  if (edition) p.set('game',['steam','gog','cd'][edition]);
  if (mode!=='cases') p.set('list',mode);
  if (status>=0) p.set('status',types[status]);
  if (group) p.set('group',group);
  if (query.value) p.set('q',query.value);
  if (page>1) p.set('page',page);
  if (current) p.set('id',current);
  history.replaceState(null,'',p.toString()?'#'+p:'#top');
}
function apply(full=false) {
  page=1;
  if (full) displaySummary();
  drawCards();
  save();
}
function reset() {query.value='';status=-1;group='';apply(true)}
function show(title,sub,content) {
  $('#detail').innerHTML=`<div class="overline">${sub}</div><h2 id="modal-heading">${esc(title)}</h2>${content}`;
  if(!dialog.open) dialog.showModal();
  dialog.scrollTop=0;
}
const verdicts={
  match:'Совпало с оригиналом', different:'Есть расхождение',internal:'Пройдены внутренние тесты',
  observed:'Есть запись оригинала', blocked:'Сравнение не завершено', absent:'Недоступно в этом режиме'
};
const names={sim:'Симулятор',arcade:'Аркада',network:'Сетевая игра',win32:'Windows 32',win64:'Windows 64',linux64:'Linux 64',...data.hosts};
function openCard(row) {
  current=row[0];
  save();
  const status=code(row), generic=mode==='objects';
  const fields=generic ? data.kinds[row[3]].slice(1) : [row[5], row[6], row[7]];
  const keys=['Как проверить','Что сравнить','Контрольный случай'];
  const notes=['Есть совпадение в указанных условиях.','Хотя бы один результат отличается от оригинала.',
    'Завершённой сверки с этой версией игры пока нет.','Полная проверка ещё не реализована. Отдельные части механики могут работать.'];
  const detail=generic ? [] : row[8][edition];
  const conditions=detail.map(([verdict,mode,hosts])=>`<li>${esc(verdicts[verdict])}<small>${names[mode]} · ${hosts.map(h=>names[h]).join(', ')}</small></li>`).join('');
  show(nameOf(row),`${esc(row[0])} &nbsp; / &nbsp; ${esc(data.sections[row[1]][0])} &nbsp; / &nbsp; ${editions[edition]}`,
    statusTag(status)+`<p>${esc((!generic && row[9]?.[edition]) || notes[status])}</p>`+
    fields.map((v,i)=>`<h3>${keys[i]}</h3><p>${period(v)}</p>`).join('')+
    (conditions?`<ul class="evidence">${conditions}</ul>`:'')+
    `<button class="copy" id="link">Скопировать ссылку на проверку</button>`);
  $('#link').onclick=async e=>{
    const button=e.currentTarget;
    try{await navigator.clipboard.writeText(location.href);button.textContent='Ссылка скопирована'}
    catch {button.textContent='Ссылка на проверку в адресной строке'}
  };
}
$('#meaning').onclick=()=>data.sets ? show('Как считаем прогресс','Сравнение с оригиналом',
  '<p>Процент показывает, в скольких сценариях reHT2 совпадает с выбранным изданием игры. Каждый сценарий учитывается один раз. Фильтры и поиск меняют только список карточек.</p>'+
  statusTag(0)+'<p>При одинаковых условиях результат совпал с оригиналом. Расхождений в других проверенных режимах нет.</p>'+
  statusTag(1)+'<p>Хотя бы в одном режиме результат отличается.</p>'+
  statusTag(2)+'<p>Сравнение ещё не завершено. Проверки запуска и внутренние тесты движка учитываются отдельно.</p>') : show('Как считаем прогресс','Сравнение с оригиналом',
  '<p>Процент показывает долю подтверждённых проверок в выбранном издании и списке. Каждый пункт учитывается один раз. Фильтры и поиск меняют только список ниже.</p>'+
  ['Есть совпадение хотя бы в одном проверенном режиме и нет известных расхождений в этом издании.',
   'Найдено расхождение хотя бы в одном сравнении. Оно имеет приоритет над совпадениями.',
   'Нет завершённого парного сравнения. Могут быть внутренние тесты движка или записи оригинала.',
   'Полная проверка ещё не реализована. Такие пункты отмечаются вручную. Отсутствие записи само по себе этого не означает.']
  .map((v,i)=>statusTag(i)+'<p>'+v+'</p>').join('')+
  '<p>Сценарии описывают действия в игре. Объекты включают модели, машины, материалы и отдельные участки дорог. Сравнение с CD 8.0 ещё не началось.</p>');
function about() {
  show('О проекте reHT2','Независимый проект',
    '<p>Цель reHT2 — перенести поведение «Дальнобойщиков 2» на открытый движок. Каждую игровую ситуацию проверяем на своих данных и сравниваем с оригиналом. Основной ориентир — Steam.</p>'+
    '<p>Движок написан на C++17. Авторский код проекта распространяется по WTFPL v2. Шрифт Oswald используется по <a href="assets/OFL.txt">SIL OFL 1.1</a>. Чужие программы, музыка и игровые ресурсы в поставку не входят.</p>'+
    (preview?'<h3>Локальный предпросмотр</h3><p>После публикации здесь откроется репозиторий smbdsbrain/reHT2 на GitHub.</p>':'<a href="'+repo+'">Исходный код на GitHub ↗</a>'));
}
if (preview) $('#github').onclick=e=>{e.preventDefault();about()};
$('#about').onclick=about;
if ($('#start')) $('#start').onclick=()=>{
  const game=['steam','gog','cd'][edition], example=game==='cd'?'путь/к/диску.iso':'путь/к/папке/игры';
  show('Как запустить reHT2',editions[edition]+' · Предварительная версия',
    `<h3>Демонстрационный рейс с отдельным набором</h3>
    <p>Для архивного рейса нужны локальный пакет в sets/archive, CMake 3.21+ и компилятор C++17. В каталоге исходников выполните</p>
    <pre>cmake --preset headless
cmake --build --preset headless --target reht2_trip
build/Linux/headless/reht2_trip --sets sets/archive --set harbor --headless</pre>
    <h3>Поездка на данных ${editions[edition]}</h3>
    <p>Для импорта нужны собственная копия игры и Python 3.9+. Для окна установите SDL2, EGL и OpenGL ES 2.0.</p>
    <h3>1. Подключите данные</h3>
    <p>В каталоге проекта укажите ${game==='cd'?'ISO русского CD 8.0 или папку диска':'корень установленной игры'}. Импорт создаст новую локальную папку.</p>
    <pre>python tools/import_game.py ${game} "${example}"</pre>
    <h3>2. Соберите движок</h3>
    <p>Пример для Linux с графическими библиотеками. Если нужно, замените python на python3.</p>
    <pre>cmake --preset gles
cmake --build --preset gles --parallel 4</pre>
    <h3>3. Откройте свободную поездку</h3>
    <pre>build/Linux/gles/reht2_trip --sets .local/game --set ${game} --menu</pre>
    <p>Режим карьеры дополнительно требует внешних таблиц и ассортимента складов. Инструкции для Windows и Linux — ${preview?'в README проекта':'в <a href="'+repo+'#readme">README проекта</a>'}.</p>`);
};
dialog.addEventListener('click',e=>{
  if (e.target===dialog && !$('#detail').contains(e.target)) {
    const b=dialog.getBoundingClientRect();
    if(e.clientY<b.top||e.clientX<b.left||e.clientX>b.right||e.clientY>b.bottom)dialog.close();
  }
});
dialog.addEventListener('close',()=>{if(current){current='';save()}});
$$('[data-ed]').forEach(x=> x.onclick=()=>{edition=Number(x.dataset.ed);apply(true)});
$$('[data-mode]').forEach(x=> x.onclick=()=>{if(mode!==x.dataset.mode){mode=x.dataset.mode;reset()}});
$$('[data-reset]').forEach(x=> x.onclick=reset);
$('#legend').onclick=e=>{
  const b=e.target.closest('button');
  if(b){const i=Number(b.dataset.status);status=status===i?-1:i;apply()}
};
$('#group').onchange=e=>{group=e.target.value;apply()};
query.oninput=()=>apply();
document.addEventListener('keydown',e=>{
  if (e.key==='/'&&!dialog.open&&e.target!==query&&!e.metaKey&&!e.ctrlKey&&!e.altKey) {
    e.preventDefault();query.focus();query.select();
  }
});
$('#cards').onclick=e=>{
  const key=e.target.closest('button')?.dataset.id;
  if (key) openCard(filtered.find(r=>r[0]===key));
};
$('#pages').onclick=e=>{
  const b=e.target.closest('button');
  if (!b || b.disabled) return;
  page=Number(b.dataset.page);drawCards();save();
  $('.tools').scrollIntoView({block:'start'});
  $('.card')?.focus({preventScroll:true});
};
function load() {
  const p=new URLSearchParams(location.hash.slice(1));
  edition=Math.max(0,['steam','gog','cd'].indexOf(p.get('game')));
  mode=data.objects && p.get('list')==='objects'?'objects':'cases';
  status=types.indexOf(p.get('status'));
  group=p.get('group')||'';
  page=Math.floor(Number(p.get('page')))||1;
  query.value=(p.get('q')||'').slice(0,96);
  displaySummary();
  drawCards();
  const picked=data[mode].find(r=>r[0]===p.get('id'));
  if(picked) openCard(picked);
  else if(dialog.open) dialog.close();
}
// Jump links should keep the selected edition and filters, even after reloading.
$$('a[href="#top"],a[href="#matrix"]').forEach(a=>a.onclick=e=>{
  e.preventDefault();
  const target=$(a.hash);
  target.tabIndex=-1;
  target.focus({preventScroll:true});
  target.scrollIntoView();
});
window.addEventListener('hashchange',load);
load();
