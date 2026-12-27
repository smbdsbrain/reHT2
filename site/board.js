"use strict";

// The shared card renderer has already decoded the board payload.
const packs = document.getElementById("pack-select");
const hosts = document.getElementById("pack-platform");
const results = document.getElementById("measurements");
const money = new Intl.NumberFormat("ru", {minimumFractionDigits: 2, maximumFractionDigits: 2});

function el(tag, text, className) {
  const part = document.createElement(tag);
  if (text !== undefined) part.textContent = text;
  if (className) part.className = className;
  return part;
}

function measure(row) {
  const entries = Object.entries(row.runs).filter(([host]) => !hosts.value || host === hosts.value);
  const card = el("article", undefined, "measurement");
  const line = el("div", undefined, "summary-row");
  const title = el("div");
  title.append(el("h3", row.title), el("code", row.id));
  line.append(title);
  card.append(line);
  if (!entries.length) {
    line.append(el("p", "На этой платформе запуск не проверялся.", "no-run"));
    return card;
  }
  const sample = entries[0][1].values;
  const format = row.version === 3
    ? (row.imported ? "Импорт v3" : "Harbor v3 · Свои текстуры") + " · Объектов " + sample.files +
      ", файлов дорожной сети " + sample.maps + (sample.vehicles ? ", описаний техники " + sample.vehicles : "")
    : !row.imported
    ? (row.id === "harbor" ? "JSON v2 · Независимый набор" : "JSON v2 · Замена экономики")
    : "Импорт v2 · Файлов " + sample.files + ", файлов WAY " + sample.maps +
      (sample.vehicles ? ", моделей техники " + sample.vehicles : "");
  line.append(el("p", format));
  const behavior = el("div");
  if (sample.missing) {
    behavior.append(el("strong", "Запуск заблокирован", "attention"), el("p", "В проверенной копии нет " + sample.missing + "."));
  } else if (row.version === 3 || row.imported) {
    behavior.append(el("strong", "Запуск мира"), el("p", sample.ticks + " тактов, участников " + sample.players));
    if (new Set(entries.map(([, r]) => r.values.headless)).size > 1)
      behavior.append(el("p", "Хеши платформ различаются", "attention"));
  } else {
    behavior.append(el("strong", "Доставлено " + sample.kg + " кг"),
      el("p", sample.ticks + " такта · выплата " + money.format(sample.credit / 1e6)));
  }
  line.append(behavior);
  const modes = new Set(entries.flatMap(([, r]) => r.outputs));
  const systems = el("div");
  systems.append(el("strong", hosts.value ? data.hosts[hosts.value] : "Платформы · " + entries.length),
    el("p", sample.missing ? "Проверка импорта" : ["Без окна", ...modes].join(" · ")));
  line.append(systems);
  const details = el("details");
  details.append(el("summary", "По платформам"));
  for (const [host, run] of entries) {
    const item = el("div", undefined, "observation");
    item.append(el("b", data.hosts[host]));
    if (run.values.missing) {
      item.append(el("span", "Опись проверена. Игра не запущена."));
    } else {
      const modes = run.outputs.length ? "Сверено с " + run.outputs.join(" и ") : "Только без окна";
      item.append(el("span", modes));
      if (run.values.headless) item.append(el("code", run.values.headless));
      else item.append(el("span", "Выплата " + (run.values.credit / 1e6).toFixed(6).replace(".", ",")));
    }
    details.append(item);
  }
  if (row.version === 3 && row.id === "harbor")
    details.append(el("p", "Основа этого пакета — импорт Steam v3. Заменены текстуры, спрайты и палитра меню. Модели и карта пока общие со Steam."));
  if (row.version === 2 && row.id === "harbor") details.append(el("p", "Результат прямого рейса и продолжения с 170-го такта совпал."));
  if (row.id === "harbor+parcel")
    details.append(el("p", "Проверен отказ при попытке открыть запись базового набора."));
  card.append(details);
  return card;
}

function refresh(event) {
  results.replaceChildren(...data.sets.filter(row => !packs.value || row.id === packs.value).map(measure));
  document.getElementById("previous").replaceChildren(...data.history
    .filter(row => !packs.value || row.id === packs.value).map(measure));
  if (event) {
    const params = new URLSearchParams(location.hash.slice(1));
    for (const [key, value] of [["pack", packs.value], ["host", hosts.value]]) {
      if (value) params.set(key, value);
      else params.delete(key);
    }
    history.replaceState(null, "", "#" + (params.toString() || "runs"));
  }
}

for (const row of data.sets) packs.add(new Option(row.title, row.id));
for (const [key, name] of Object.entries(data.hosts)) hosts.add(new Option(name, key));
const saved = new URLSearchParams(location.hash.slice(1));
const [oldPack, oldHost] = location.hash.slice(1).split("/");
const pack = saved.get("pack") || oldPack, platform = saved.get("host") || oldHost;
document.getElementById("open-runs").onclick = () => document.getElementById("runs").scrollIntoView();
if (data.sets.some(row => row.id === pack)) packs.value = pack;
if (Object.hasOwn(data.hosts, platform)) hosts.value = platform;
packs.addEventListener("change", refresh);
hosts.addEventListener("change", refresh);
refresh();
