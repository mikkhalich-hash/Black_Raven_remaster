// z80ref.mjs — эталонный прогон .mus на независимом Z80-ядре
// (@dcorp80/z80cpu, полутактная модель, валидированная по нетлисту).
//
// Задача: получить поток записей в AY и сравнить с нашим C++-ядром.
//
// Запуск:
//   node z80ref.mjs --mus путь.mus [--frames 200] [--out writes.json]

import fs from 'node:fs';
import { Z80Cpu, StepId } from '../../toolchain/npm/package/dist/index.js';

let LOAD = 0xEC77;
let ENTRY = LOAD;        // WMUSIC
let PLAY = LOAD + 6;     // WMUSIC+6
const SENTINEL = 0xFFFE;

const argv = process.argv.slice(2);
const arg = (name, def) => {
  const i = argv.indexOf('--' + name);
  return i >= 0 && i + 1 < argv.length ? argv[i + 1] : def;
};

const musPath = arg('mus', null);
// Крупные треки не влезают по 0xEC77 (до конца памяти ровно 5001 байт)
const loadArg = arg('load', null);
if (loadArg) {
  LOAD = parseInt(loadArg, 16);
  ENTRY = LOAD;
  PLAY = LOAD + 6;
}
const frames = Number(arg('frames', '200'));
const outPath = arg('out', null);
const traceFrame = Number(arg('trace-frame', '-1'));
const traceOut = arg('trace-out', null);
const trace = [];
const memOut = arg('dump-mem', null);
const watchOut = arg('watch-out', null);
const memWrites = [];
let prevMemWrite = false;
if (!musPath) {
  console.error('нужен --mus <файл>');
  process.exit(1);
}

const image = fs.readFileSync(musPath);
const mem = new Uint8Array(0x10000);
mem.set(image, LOAD);

// Стек-ловушка: любой лишний RET попадает в SENTINEL.
for (let a = 0xE000; a + 1 < LOAD; a += 2) {
  mem[a] = SENTINEL & 0xFF;
  mem[a + 1] = SENTINEL >> 8;
}

const cpu = new Z80Cpu();

let frame = 0;
const writes = [];   // [frame, register, value]
let selected = 0;
let ioWrites = 0;
let prevIoWrite = false;

function resolveBus() {
  const b = cpu.bus;
  if (b.nMREQ === 0) {
    const wrNow = b.nWR === 0;
    if (b.nRD === 0) {
      b.data = mem[b.addr & 0xFFFF];
    } else if (wrNow) {
      mem[b.addr & 0xFFFF] = b.data;
      // фронт nWR: одна запись = одно событие
      if (!prevMemWrite) memWrites.push([frame, b.addr & 0xFFFF, b.data & 0xFF]);
    }
    prevMemWrite = wrNow;
    prevIoWrite = false;
    return;
  }
  prevMemWrite = false;
  // Цикл ввода-вывода длится несколько тактов: фиксируем только фронт nWR,
  // иначе одна и та же запись посчитается 4-5 раз.
  const ioWriteNow = b.nIORQ === 0 && b.nWR === 0;
  if (ioWriteNow && !prevIoWrite) {
    const port = b.addr & 0xFFFF;
    const value = b.data & 0xFF;
    ioWrites++;
    if (ioWrites <= 12) console.log(`  out 0x${port.toString(16).toUpperCase().padStart(4, '0')} <- 0x${value.toString(16).toUpperCase().padStart(2, '0')}`);
    if ((port & 0xFF) === 0xFD) {
      if (port & 0x4000) {
        selected = value & 0x0F;
      } else {
        writes.push([frame, selected, value]);
      }
    }
  }
  prevIoWrite = ioWriteNow;
}

function edge() {
  resolveBus();
  cpu.clockEdge();
}

// Вызов подпрограммы с ловушкой возврата
function call(addr, maxEdges) {
  cpu.regs.sp = (LOAD - 2) & 0xFFFE;  // как в C++: чётный SP
  cpu.regs.pc = addr;
  cpu.ctl.haltLatch = false;
  for (let i = 0; i < maxEdges; i++) {
    if (cpu.regs.pc === SENTINEL) return true;
    if (mem[cpu.regs.pc] === 0x76) return true;  // HALT: стоп до выполнения
    if (traceFrame >= 0 && frame === traceFrame && cpu.nextStep === StepId.M1_T1_0) {
      const f = cpu.regs.file;
      trace.push([
        cpu.regs.pc,
        f[7] & 0xFF,
        (cpu.regs.f && cpu.regs.f[0]) || 0,
        ((f[4] << 8) | f[5]) & 0xFFFF,
        ((f[2] << 8) | f[3]) & 0xFFFF,
        ((f[0] << 8) | f[1]) & 0xFFFF,
      ]);
    }
    edge();
  }
  return false;
}

const EDGES_PER_FRAME = 200000 * 2;

console.log(`файл ${musPath} (${image.length} байт), загрузка 0x${LOAD.toString(16).toUpperCase()}`);
const initOk = call(ENTRY, EDGES_PER_FRAME);
console.log(`init: ${initOk ? 'вернулся' : 'НЕ вернулся'}, записей в порты ${ioWrites}`);

let framesOk = 0;
for (frame = 0; frame < frames; frame++) {
  // Не полагаемся на корректный возврат: прерывание на реальной машине
  // всё равно передаёт управление кадровой процедуре.
  call(PLAY, 60000);
  framesOk++;
}
console.log(`кадров: ${framesOk}, AY-записей: ${writes.length}, всего в порты: ${ioWrites}`);

if (watchOut) {
  fs.writeFileSync(watchOut, JSON.stringify(memWrites));
  console.log(`журнал памяти: ${memWrites.length} записей -> ${watchOut}`);
}

if (memOut) {
  fs.writeFileSync(memOut, Buffer.from(mem));
  console.log(`память 64K сохранена в ${memOut}`);
}

if (traceOut && trace.length) {
  fs.writeFileSync(traceOut, JSON.stringify(trace));
  console.log(`трасса кадра ${traceFrame}: ${trace.length} инструкций -> ${traceOut}`);
}

if (outPath) {
  fs.writeFileSync(outPath, JSON.stringify(writes));
  console.log(`поток записан в ${outPath}`);
}

// Первые кадры — для сверки с нашим ядром
const head = writes.filter((w) => w[0] < 2);
console.log(`записей в первых двух кадрах: ${head.length}`);
for (const [f, r, v] of head.slice(0, 22)) {
  console.log(`  кадр ${f}: R${r} <- 0x${v.toString(16).toUpperCase().padStart(2, '0')}`);
}
