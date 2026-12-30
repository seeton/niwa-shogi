'use strict';

// Run one bounded shard. Supply fresh output paths for new experiments.
// Reuse the same inputs and directory to resume after the last complete game.
const { spawn } = require('node:child_process');
const { createHash } = require('node:crypto');
const fs = require('node:fs');
const { dirname, join, resolve, sep } = require('node:path');
const { createInterface } = require('node:readline');
const { setTimeout: sleep } = require('node:timers/promises');
const { Position, Square, handPieceTypes } = require('tsshogi');

// On the final allowed ply there is no next "go" to elicit a resignation.
// Check every legal evasion, including promotions and interpositions in hand.
function matedAtLimit(position) {
  if (!position.checked) return false;
  const pieces = position.board.listSquaresByColor(position.color);
  const drops = handPieceTypes.filter(type => position.hand(position.color).count(type));
  for (const to of Square.all) {
    for (const from of pieces) {
      const move = position.createMove(from, to);
      if (move && (position.isValidMove(move) || position.isValidMove(move.withPromote()))) return false;
    }
    for (const from of drops) {
      const move = position.createMove(from, to);
      if (move && position.isValidMove(move)) return false;
    }
  }
  return true;
}

// Re-adjudicate an archived limit without changing the raw timing records.
if (process.argv.length === 3 && process.argv[2] === '--check-limit') {
  const position = new Position();
  for (const text of fs.readFileSync(0, 'utf8').trim().split(/\s+/)) {
    const move = position.createMoveByUSI(text);
    if (!move || !position.isValidMove(move) || !position.doMove(move)) throw Error('Invalid move: ' + text);
  }
  console.log(matedAtLimit(position) ? 'mate' : 'limit');
  return;
}

const [, , y, k, evalPath, output, shardArg, flag, msArg] = process.argv;
if (!/^[0-3]$/.test(shardArg) ||
    !(process.argv.length === 7 ||
      (process.argv.length === 9 && flag === '--ms' && /^(100|140|1400)$/.test(msArg)))) {
  throw Error('Usage: node bench/match.cjs YANEURAOU NIWA EVAL_DIR OUTPUT_DIR SHARD_0_TO_3 [--ms 100|140|1400]');
}
const playMs = Number(msArg ?? 100);
const shard = Number(shardArg);
const build = resolve(output);
const run = join(build, 'shard-' + shard);
const evalDir = resolve(evalPath);
const engines = [
  { id: 'Y', name: 'yaneuraou', dir: join(run, 'baseline'), source: resolve(y) },
  { id: 'K', name: 'shogiai', dir: join(run, 'candidate'), source: resolve(k) },
];
const options = 'Threads 1\nUSI_Hash 16\nBookFile no_book\nPvInterval 0\n';
const allOpenings = fs.readFileSync(join(__dirname, 'openings-50.usi'), 'utf8').trim().split('\n');
if (allOpenings.length !== 50 || new Set(allOpenings).size !== 50) throw Error('expected 50 openings');
const openings = allOpenings.filter((_, i) => i % 4 === shard);
const maxPlies = 200;
const sha256 = file => createHash('sha256').update(fs.readFileSync(file)).digest('hex');

function directory(path) {
  fs.mkdirSync(path, { recursive: true });
  if (!fs.lstatSync(path).isDirectory()) throw new Error('Expected a local directory: ' + path);
}

// Keep the old checkpoint intact if the process is interrupted during a write.
function save(path, data) {
  const tmp = path + '.tmp-' + process.pid;
  fs.writeFileSync(tmp, data, { flag: 'wx', flush: true });
  fs.renameSync(tmp, path);
}

function lockTrial() {
  directory(build);
  directory(run);
  const lock = join(run, 'active.pid');
  if (fs.existsSync(lock)) {
    const pid = Number(fs.readFileSync(lock, 'utf8'));
    if (!Number.isSafeInteger(pid) || pid < 1) throw new Error('Invalid trial lock: ' + lock);
    try {
      process.kill(pid, 0); // Check existence only. Never signal a previous run.
      throw new Error('Trial already running with PID ' + pid);
    } catch (error) {
      if (error.code !== 'ESRCH') throw error;
      fs.unlinkSync(lock);
    }
  }
  fs.writeFileSync(lock, String(process.pid), { flag: 'wx' });
  process.once('exit', () => fs.unlinkSync(lock));
}

// Publish a complete manifest once, even when multiple shards start at once.
// A single output directory must never hold games from different trials.
function checkTrial(inputs) {
  const path = join(build, 'trial.json');
  const data = JSON.stringify({ ...inputs, shard: undefined, openings: allOpenings }, null, 2) + '\n';
  if (!fs.existsSync(path)) {
    // Older runs only have individual shard manifests.
    for (let i = 0; i < 4; i++) {
      const old = join(build, 'shard-' + i, 'inputs.json');
      if (!fs.existsSync(old)) continue;
      const expected = { ...inputs, shard: i, openings: allOpenings.filter((_, j) => j % 4 === i) };
      if (fs.readFileSync(old, 'utf8') !== JSON.stringify(expected, null, 2) + '\n') {
        throw Error('Inputs changed. Choose a fresh trial ID to keep the previous results.');
      }
    }
    const tmp = path + '.tmp-' + process.pid;
    fs.writeFileSync(tmp, data, { flag: 'wx', flush: true });
    try {
      fs.linkSync(tmp, path);
    } catch (error) {
      if (error.code !== 'EEXIST') throw error;
    } finally {
      fs.unlinkSync(tmp);
    }
  }
  if (fs.readFileSync(path, 'utf8') !== data) {
    throw Error('Inputs changed. Choose a fresh trial ID to keep the previous results.');
  }
}

function prepare() {
  lockTrial();
  const library = dirname(require.resolve('tsshogi')) + sep;
  const modules = Object.keys(require.cache).filter(file => file.startsWith(library)).sort();
  const inputs = {
    script: sha256(__filename), node: process.version,
    tsshogi: Object.fromEntries(modules.map(file => [file.slice(library.length), sha256(file)])),
    options, openings, playMs, maxPlies, shard,
    engines: Object.fromEntries(engines.map(e => [e.id, sha256(e.source)])),
    eval: Object.fromEntries(['nn.bin', 'progress.bin', 'eval_options.txt'].map(
      name => [name, sha256(join(evalDir, name))])),
  };
  const manifest = join(run, 'inputs.json');
  checkTrial(inputs);
  const data = JSON.stringify(inputs, null, 2) + '\n';
  if (fs.existsSync(manifest)) {
    if (fs.readFileSync(manifest, 'utf8') !== data) {
      throw new Error('Inputs changed. Choose a fresh trial ID to keep the previous results.');
    }
  } else {
    if (fs.readdirSync(run).some(name => name !== 'active.pid' && !name.startsWith('inputs.json.tmp-'))) {
      throw new Error('Missing manifest in nonempty trial directory: ' + run);
    }
    save(manifest, data);
  }
  for (const { id, name, dir, source } of engines) {
    directory(dir);
    const exe = join(dir, name);
    if (!fs.existsSync(exe)) fs.copyFileSync(source, exe, fs.constants.COPYFILE_EXCL);
    if (!fs.lstatSync(exe).isFile() || sha256(exe) !== inputs.engines[id]) {
      throw new Error('Unexpected executable: ' + exe);
    }
    const link = join(dir, 'eval');
    if (!fs.existsSync(link)) fs.symlinkSync(evalDir, link, 'dir');
    if (fs.readlinkSync(link) !== evalDir) throw new Error('Unexpected eval link: ' + link);
    const config = join(dir, 'engine_options.txt');
    if (id === 'Y') save(config, options);
    else if (fs.existsSync(config)) throw new Error('Unexpected candidate options: ' + config);
  }

}

class Engine {
  constructor({ id, dir, name }) {
    this.id = id;
    this.proc = spawn('./' + name, [], { cwd: dir, stdio: ['pipe', 'pipe', 'inherit'] });
    this.proc.on('error', error => { this.error = error; });
    this.proc.stdin.on('error', error => { this.error = error; });
    this.lines = createInterface({ input: this.proc.stdout })[Symbol.asyncIterator]();
  }

  send(command) {
    if (this.error) throw this.error;
    this.proc.stdin.write(command + '\n');
  }

  async until(word) {
    const output = [];
    const timeout = setTimeout(() => {
      this.error = new Error(this.id + ' timed out waiting for ' + word);
      this.proc.kill('SIGKILL');
    }, 8000);
    try {
      while (output.length < 1600) {
        const { done, value } = await this.lines.next();
        if (this.error) throw this.error;
        if (done) break;
        output.push(value);
        if (value === word || value.startsWith(word + ' ')) return output;
      }
      throw new Error(this.id + ' missing ' + word + ': ' + output.slice(-3).join('\n'));
    } finally {
      clearTimeout(timeout);
    }
  }

  async init() {
    this.send('usi');
    await this.until('usiok');
    this.send('setoption name Threads value 1\nsetoption name USI_Hash value 16\nsetoption name FV_SCALE value 24\nisready');
    const status = (await this.until('readyok')).join('\n');
    save(join(run, this.id + '-status.txt'), status + '\n');
    if (!status.includes('nn.bin') || !status.includes('progress.bin') || /fallback|error/i.test(status)) {
      throw new Error(this.id + ' failed to load evaluation files:\n' + status);
    }
    this.send('usinewgame');
  }

  async go(position, ms) {
    const start = performance.now();
    this.send('position ' + position + '\ngo infinite');
    await sleep(ms);
    this.send('stop');
    const output = await this.until('bestmove');
    const info = output.findLast(line => line.includes('score ') && line.includes(' pv ')) || '';
    const move = output.at(-1).split(/\s+/)[1];
    if (!move || output.some(line => /^info string error/i.test(line))) {
      throw new Error(this.id + ' invalid response: ' + output.slice(-3).join('\n'));
    }
    return { move, elapsed: Math.round(performance.now() - start), info };
  }

  close() {
    this.proc.stdin.end('quit\n');
    setTimeout(() => { if (this.proc.exitCode === null) this.proc.kill('SIGKILL'); }, 1500).unref();
  }
}

async function match(players, id) {
  const board = new Position(), history = [], times = [[], []], tail = [];
  const counts = new Map(), checks = [];
  const side = ply => (ply + id) % 2;
  let reason = 'limit', winner = '-';

  function record() {
    const key = board.sfen.split(' ', 3).join(' '); // pieces, turn, hands, no move number
    const seen = counts.get(key) || [];
    seen.push(history.length);
    counts.set(key, seen);
    if (seen.length < 4) return false;
    const continuous = [true, true];
    for (let ply = seen[0]; ply < history.length; ply++) {
      if (!checks[ply]) continuous[side(ply)] = false;
    }
    if (continuous[0] !== continuous[1]) {
      reason = 'perpetual-check';
      winner = players[continuous[0] ? 1 : 0].id;
    } else reason = 'repetition';
    return true;
  }

  function play(text) {
    const move = board.createMoveByUSI(text);
    if (!move || !board.isValidMove(move) || !board.doMove(move)) return false;
    history.push(text);
    checks.push(board.checked);
    return true;
  }

  record();
  for (const text of openings[id >> 1].split(' ')) {
    if (!play(text) || record()) throw new Error('Invalid opening: ' + history.join(' '));
  }
  for (let ply = 0; ply < maxPlies; ply++) {
    const i = side(history.length);
    const result = await players[i].go('startpos moves ' + history.join(' '), playMs);
    times[i].push(result.elapsed);
    tail.push(result);
    if (tail.length > 3) tail.shift();
    if (result.move === 'resign' || result.move === 'win') {
      reason = result.move;
      winner = players[reason === 'win' ? i : 1 - i].id;
      break;
    }
    if (!play(result.move)) {
      reason = 'illegal ' + result.move;
      winner = players[1 - i].id;
      break;
    }
    if (record()) break;
    if (ply + 1 === maxPlies && matedAtLimit(board)) {
      reason = 'mate';
      winner = players[i].id;
    }
  }
  console.log('match', id, history.length, winner, reason);
  return { id, first: players[side(0)].id, winner, reason, history, times, tail };
}

async function main() {
  prepare();
  const players = [];
  const games = Array.from({ length: openings.length * 2 }, (_, id) => id);
  async function series(file, ids, task) {
    const path = join(run, file);
    const rows = fs.existsSync(path)
      ? fs.readFileSync(path, 'utf8').split('\n').filter(Boolean).map(JSON.parse) : [];
    if (rows.length > ids.length || rows.some((row, i) => row.id !== ids[i])) {
      throw new Error('Inconsistent checkpoint: ' + file);
    }
    for (const id of ids.slice(rows.length)) {
      for (const player of players) {
        player.send('isready');
        await player.until('readyok');
        player.send('usinewgame');
      }
      rows.push(await task(id));
      save(path, rows.map(row => JSON.stringify(row)).join('\n') + '\n');
    }
    return rows;
  }

  try {
    for (const spec of engines) {
      const player = new Engine(spec);
      players.push(player);
      await player.init();
    }
    const mate = await players[1].go('sfen 3lkl3/3p1p3/4S4/9/9/9/9/9/4K4 b G 1', playMs);
    console.log('mate-in-one', mate);
    const results = await series('match100.jsonl', games, id => match(players, id));
    const counts = { Y: 0, K: 0, '-': 0 };
    for (const game of results) counts[game.winner]++;
    console.log('completed', shard, results.length, counts);
  } finally {
    for (const player of players) player.close();
  }
}

main().catch(error => {
  console.error(error);
  process.exitCode = 1;
});
