import express, { Request, Response } from 'express';
import { ChildProcessWithoutNullStreams, spawn } from 'child_process';
import fs from 'fs';
import http from 'http';
import path from 'path';
import { fileURLToPath } from 'url';
import { createServer as createViteServer } from 'vite';

const __filename = fileURLToPath(import.meta.url);
const __dirname = path.dirname(__filename);
const OS_CHAT_DIR = path.resolve(__dirname, 'OperatingSystemsChat');
const BIN_DIR = path.join(OS_CHAT_DIR, 'bin');

interface ManagedProc {
  proc: ChildProcessWithoutNullStreams;
  logs: string[];
  pid: number;
  running: boolean;
}

const netState: {
  server: ManagedProc | null;
  client1: ManagedProc | null;
  client2: ManagedProc | null;
} = {
  server: null,
  client1: null,
  client2: null,
};

const shmState: {
  procA: ManagedProc | null;
  procB: ManagedProc | null;
  shmName: string;
} = {
  procA: null,
  procB: null,
  shmName: '/os_chat_web_demo',
};

function appendLog(target: ManagedProc, chunk: Buffer) {
  const lines = chunk.toString('utf8').split(/\r?\n/);
  for (const line of lines) {
    if (line.trim().length > 0) {
      target.logs.push(line);
      if (target.logs.length > 200) {
        target.logs.shift();
      }
    }
  }
}

function attachProcess(binaryPath: string, args: string[]): ManagedProc {
  const child = spawn(binaryPath, args, { cwd: OS_CHAT_DIR });
  const entry: ManagedProc = {
    proc: child,
    logs: [],
    pid: child.pid ?? 0,
    running: true,
  };
  child.stdout.on('data', (d: Buffer) => appendLog(entry, d));
  child.stderr.on('data', (d: Buffer) => appendLog(entry, d));
  child.on('exit', (code) => {
    entry.running = false;
    entry.logs.push(`[process exited with code ${code ?? 0}]`);
  });
  return entry;
}

function stopManagedProc(entry: ManagedProc | null, quitCmd = false): Promise<void> {
  return new Promise((resolve) => {
    if (!entry || !entry.running) {
      resolve();
      return;
    }
    const timer = setTimeout(() => {
      if (entry.running) {
        entry.proc.kill('SIGTERM');
      }
      resolve();
    }, 800);

    entry.proc.once('exit', () => {
      clearTimeout(timer);
      resolve();
    });

    if (quitCmd && entry.proc.stdin.writable) {
      entry.proc.stdin.write('/quit\n');
      entry.proc.stdin.end();
    } else {
      entry.proc.kill('SIGTERM');
    }
  });
}

function listFilesRecursive(dir: string, base: string): string[] {
  if (!fs.existsSync(dir)) return [];
  const results: string[] = [];
  for (const item of fs.readdirSync(dir, { withFileTypes: true })) {
    if (item.name === 'build' || item.name === 'bin') continue;
    const full = path.join(dir, item.name);
    const rel = path.relative(base, full);
    if (item.isDirectory()) {
      results.push(...listFilesRecursive(full, base));
    } else {
      results.push(rel);
    }
  }
  return results.sort();
}

function listDevShm(): string[] {
  try {
    return fs.readdirSync('/dev/shm').sort();
  } catch {
    return [];
  }
}

function sanitizeLine(raw: unknown): string {
  if (typeof raw !== 'string') return '';
  return raw.replace(/[\r\n\0]/g, ' ').trim().slice(0, 400);
}

async function main() {
  const app = express();
  const httpServer = http.createServer(app);
  app.use(express.json({ limit: '64kb' }));

  app.get('/api/overview', (_req: Request, res: Response) => {
    const files = listFilesRecursive(OS_CHAT_DIR, OS_CHAT_DIR);
    const binaries = fs.existsSync(BIN_DIR) ? fs.readdirSync(BIN_DIR).sort() : [];
    res.json({
      files,
      binaries,
      devShm: listDevShm(),
    });
  });

  app.get('/api/file', (req: Request, res: Response) => {
    const rel = typeof req.query.path === 'string' ? req.query.path : '';
    const resolved = path.resolve(OS_CHAT_DIR, rel);
    if (!resolved.startsWith(OS_CHAT_DIR + path.sep) || !fs.existsSync(resolved) || fs.statSync(resolved).isDirectory()) {
      res.status(404).json({ error: 'File not found.' });
      return;
    }
    if (resolved.endsWith('.png')) {
      res.sendFile(resolved);
      return;
    }
    const content = fs.readFileSync(resolved, 'utf8');
    res.json({ path: rel, content });
  });

  app.post('/api/tests/run', (_req: Request, res: Response) => {
    const testProc = spawn('make', ['test'], { cwd: OS_CHAT_DIR });
    let output = '';
    testProc.stdout.on('data', (d: Buffer) => {
      output += d.toString('utf8');
    });
    testProc.stderr.on('data', (d: Buffer) => {
      output += d.toString('utf8');
    });
    testProc.on('close', (code) => {
      res.json({
        exitCode: code ?? 1,
        output,
        devShm: listDevShm(),
      });
    });
  });

  // System 1: Real TCP Server + 2 TCP Clients
  app.post('/api/net/start', async (_req: Request, res: Response) => {
    await stopManagedProc(netState.client1, true);
    await stopManagedProc(netState.client2, true);
    await stopManagedProc(netState.server, false);

    netState.server = attachProcess(path.join(BIN_DIR, 'network_server'), ['5588']);
    await new Promise((r) => setTimeout(r, 350));

    netState.client1 = attachProcess(path.join(BIN_DIR, 'network_client_cli'), ['127.0.0.1', '5588', 'Student1']);
    netState.client2 = attachProcess(path.join(BIN_DIR, 'network_client_cli'), ['127.0.0.1', '5588', 'Student2']);
    await new Promise((r) => setTimeout(r, 350));

    res.json({
      running: true,
      serverPid: netState.server.pid,
      client1Pid: netState.client1.pid,
      client2Pid: netState.client2.pid,
    });
  });

  app.post('/api/net/send', (req: Request, res: Response) => {
    const sender = req.body?.sender === 'client2' ? netState.client2 : netState.client1;
    const message = sanitizeLine(req.body?.message);
    if (!sender || !sender.running) {
      res.status(400).json({ error: 'Network lab is not running.' });
      return;
    }
    if (!message || message.startsWith('/')) {
      res.status(400).json({ error: 'Enter a non-empty message.' });
      return;
    }
    sender.proc.stdin.write(message + '\n');
    res.json({ ok: true });
  });

  app.get('/api/net/logs', (_req: Request, res: Response) => {
    res.json({
      serverRunning: Boolean(netState.server?.running),
      serverPid: netState.server?.pid ?? 0,
      client1Pid: netState.client1?.pid ?? 0,
      client2Pid: netState.client2?.pid ?? 0,
      serverLogs: netState.server?.logs ?? [],
      client1Logs: netState.client1?.logs ?? [],
      client2Logs: netState.client2?.logs ?? [],
    });
  });

  app.post('/api/net/stop', async (_req: Request, res: Response) => {
    await stopManagedProc(netState.client1, true);
    await stopManagedProc(netState.client2, true);
    await stopManagedProc(netState.server, false);
    netState.client1 = null;
    netState.client2 = null;
    netState.server = null;
    res.json({ ok: true });
  });

  // System 2: Real Independent Shared Memory Processes
  app.post('/api/shm/start', async (_req: Request, res: Response) => {
    await stopManagedProc(shmState.procA, true);
    await stopManagedProc(shmState.procB, true);

    shmState.procA = attachProcess(path.join(BIN_DIR, 'shm_chat_cli'), ['ProcessA', shmState.shmName]);
    await new Promise((r) => setTimeout(r, 300));
    shmState.procB = attachProcess(path.join(BIN_DIR, 'shm_chat_cli'), ['ProcessB', shmState.shmName]);
    await new Promise((r) => setTimeout(r, 300));

    res.json({
      running: true,
      shmName: shmState.shmName,
      procAPid: shmState.procA.pid,
      procBPid: shmState.procB.pid,
      devShm: listDevShm(),
    });
  });

  app.post('/api/shm/send', (req: Request, res: Response) => {
    const sender = req.body?.sender === 'procB' ? shmState.procB : shmState.procA;
    const message = sanitizeLine(req.body?.message);
    if (!sender || !sender.running) {
      res.status(400).json({ error: 'Shared Memory lab is not running.' });
      return;
    }
    if (!message || message.startsWith('/')) {
      res.status(400).json({ error: 'Enter a non-empty message.' });
      return;
    }
    sender.proc.stdin.write(message + '\n');
    res.json({ ok: true });
  });

  app.get('/api/shm/logs', (_req: Request, res: Response) => {
    res.json({
      running: Boolean(shmState.procA?.running || shmState.procB?.running),
      shmName: shmState.shmName,
      procAPid: shmState.procA?.pid ?? 0,
      procBPid: shmState.procB?.pid ?? 0,
      procALogs: shmState.procA?.logs ?? [],
      procBLogs: shmState.procB?.logs ?? [],
      devShm: listDevShm(),
    });
  });

  app.post('/api/shm/stop', async (_req: Request, res: Response) => {
    await stopManagedProc(shmState.procA, true);
    await stopManagedProc(shmState.procB, true);
    shmState.procA = null;
    shmState.procB = null;
    res.json({ ok: true, devShm: listDevShm() });
  });

  if (process.env.NODE_ENV === 'production') {
    const distDir = path.resolve(__dirname, 'dist');
    app.use(express.static(distDir));
    app.get('*', (_req: Request, res: Response) => {
      res.sendFile(path.join(distDir, 'index.html'));
    });
  } else {
    const vite = await createViteServer({
      server: {
        middlewareMode: true,
        hmr: false,
        ws: {
          server: httpServer,
        },
        allowedHosts: true,
      },
      appType: 'spa',
    });
    app.use(vite.middlewares);
  }

  const cleanupAll = async () => {
    await stopManagedProc(netState.client1, true);
    await stopManagedProc(netState.client2, true);
    await stopManagedProc(netState.server, false);
    await stopManagedProc(shmState.procA, true);
    await stopManagedProc(shmState.procB, true);
    process.exit(0);
  };
  process.on('SIGINT', cleanupAll);
  process.on('SIGTERM', cleanupAll);

  httpServer.listen(3000, '0.0.0.0', () => {
    console.log('OS Dual Chat Workbench server listening on http://0.0.0.0:3000');
  });
}

main().catch((err) => {
  console.error(err);
  process.exit(1);
});
