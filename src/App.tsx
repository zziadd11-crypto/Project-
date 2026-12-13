import { useEffect, useState } from 'react';
import { Play, Square, Send, FileCode2, FolderTree, Terminal } from 'lucide-react';
import netGuiImg from './assets/screenshots/network_chat_gui.png';
import shmGuiImg from './assets/screenshots/shm_chat_gui.png';

type SectionKey = 'labs' | 'guis' | 'files';

interface OverviewResponse {
  files: string[];
  binaries: string[];
  devShm: string[];
}

interface NetLogsResponse {
  serverRunning: boolean;
  serverPid: number;
  client1Pid: number;
  client2Pid: number;
  serverLogs: string[];
  client1Logs: string[];
  client2Logs: string[];
}

interface ShmLogsResponse {
  running: boolean;
  shmName: string;
  procAPid: number;
  procBPid: number;
  procALogs: string[];
  procBLogs: string[];
  devShm: string[];
}

export default function App() {
  const [section, setSection] = useState<SectionKey>('labs');
  const [overview, setOverview] = useState<OverviewResponse | null>(null);

  // System 1 Live Lab state
  const [netLogs, setNetLogs] = useState<NetLogsResponse>({
    serverRunning: false,
    serverPid: 0,
    client1Pid: 0,
    client2Pid: 0,
    serverLogs: [],
    client1Logs: [],
    client2Logs: [],
  });
  const [netBusy, setNetBusy] = useState(false);
  const [netMsg1, setNetMsg1] = useState('');
  const [netMsg2, setNetMsg2] = useState('');
  const [netError, setNetError] = useState('');

  // System 2 Live Lab state
  const [shmLogs, setShmLogs] = useState<ShmLogsResponse>({
    running: false,
    shmName: '/os_chat_web_demo',
    procAPid: 0,
    procBPid: 0,
    procALogs: [],
    procBLogs: [],
    devShm: [],
  });
  const [shmBusy, setShmBusy] = useState(false);
  const [shmMsgA, setShmMsgA] = useState('');
  const [shmMsgB, setShmMsgB] = useState('');
  const [shmError, setShmError] = useState('');

  // File Explorer state
  const [selectedFile, setSelectedFile] = useState<string>('README.md');
  const [fileContent, setFileContent] = useState<string>('');
  const [fileLoading, setFileLoading] = useState(false);

  const fetchOverview = async () => {
    try {
      const res = await fetch('/api/overview');
      if (res.ok) {
        setOverview(await res.json());
      }
    } catch {
      // ignore transient errors
    }
  };

  const fetchNetLogs = async () => {
    try {
      const res = await fetch('/api/net/logs');
      if (res.ok) setNetLogs(await res.json());
    } catch {
      // ignore
    }
  };

  const fetchShmLogs = async () => {
    try {
      const res = await fetch('/api/shm/logs');
      if (res.ok) setShmLogs(await res.json());
    } catch {
      // ignore
    }
  };

  useEffect(() => {
    fetchOverview();
    fetchNetLogs();
    fetchShmLogs();
  }, []);

  useEffect(() => {
    const timer = setInterval(() => {
      if (netLogs.serverRunning || shmLogs.running) {
        if (netLogs.serverRunning) fetchNetLogs();
        if (shmLogs.running) fetchShmLogs();
      }
    }, 900);
    return () => clearInterval(timer);
  }, [netLogs.serverRunning, shmLogs.running]);

  useEffect(() => {
    if (section !== 'files' || !selectedFile || selectedFile.endsWith('.png')) return;
    let cancelled = false;
    setFileLoading(true);
    fetch(`/api/file?path=${encodeURIComponent(selectedFile)}`)
      .then((r) => r.json())
      .then((d) => {
        if (!cancelled) {
          setFileContent(d.content ?? '');
          setFileLoading(false);
        }
      })
      .catch(() => {
        if (!cancelled) setFileLoading(false);
      });
    return () => {
      cancelled = true;
    };
  }, [section, selectedFile]);

  const handleStartNet = async () => {
    setNetBusy(true);
    setNetError('');
    try {
      await fetch('/api/net/start', { method: 'POST' });
      await fetchNetLogs();
    } catch {
      setNetError('Failed to start TCP server and clients.');
    } finally {
      setNetBusy(false);
    }
  };

  const handleStopNet = async () => {
    setNetBusy(true);
    try {
      await fetch('/api/net/stop', { method: 'POST' });
      await fetchNetLogs();
    } finally {
      setNetBusy(false);
    }
  };

  const handleSendNet = async (sender: 'client1' | 'client2') => {
    const text = sender === 'client1' ? netMsg1 : netMsg2;
    if (!text.trim()) {
      setNetError('Enter a non-empty message before sending.');
      return;
    }
    setNetError('');
    const res = await fetch('/api/net/send', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ sender, message: text }),
    });
    if (!res.ok) {
      const d = await res.json();
      setNetError(d.error || 'Send failed.');
      return;
    }
    if (sender === 'client1') setNetMsg1('');
    else setNetMsg2('');
    setTimeout(fetchNetLogs, 150);
  };

  const handleStartShm = async () => {
    setShmBusy(true);
    setShmError('');
    try {
      await fetch('/api/shm/start', { method: 'POST' });
      await fetchShmLogs();
    } catch {
      setShmError('Failed to launch independent shared memory processes.');
    } finally {
      setShmBusy(false);
    }
  };

  const handleStopShm = async () => {
    setShmBusy(true);
    try {
      await fetch('/api/shm/stop', { method: 'POST' });
      await fetchShmLogs();
    } finally {
      setShmBusy(false);
    }
  };

  const handleSendShm = async (sender: 'procA' | 'procB') => {
    const text = sender === 'procA' ? shmMsgA : shmMsgB;
    if (!text.trim()) {
      setShmError('Enter a non-empty message before writing to shared memory.');
      return;
    }
    setShmError('');
    const res = await fetch('/api/shm/send', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify({ sender, message: text }),
    });
    if (!res.ok) {
      const d = await res.json();
      setShmError(d.error || 'Write failed.');
      return;
    }
    if (sender === 'procA') setShmMsgA('');
    else setShmMsgB('');
    setTimeout(fetchShmLogs, 150);
  };

  return (
    <div className="min-h-screen bg-slate-50 text-slate-900">
      {/* Responsive Top Bar */}
      <header className="border-b border-slate-200 bg-white">
        <div className="mx-auto flex max-w-7xl flex-col gap-3 px-4 py-4 sm:flex-row sm:items-center sm:justify-between sm:gap-6 sm:px-6">
          <a
            href="#top"
            onClick={(e) => {
              e.preventDefault();
              setSection('labs');
            }}
            className="text-lg font-bold tracking-tight text-slate-900 whitespace-nowrap shrink-0"
          >
            OS Dual Chat
          </a>

          <nav
            aria-label="Primary navigation"
            className="flex flex-wrap items-center gap-x-6 gap-y-2 text-sm font-medium text-slate-600"
          >
            <button
              type="button"
              onClick={() => setSection('labs')}
              className={`whitespace-nowrap shrink-0 border-b-2 py-1 transition-colors ${
                section === 'labs'
                  ? 'border-blue-600 text-slate-900'
                  : 'border-transparent hover:text-slate-900'
              }`}
            >
              Live Process Labs
            </button>
            <button
              type="button"
              onClick={() => setSection('guis')}
              className={`whitespace-nowrap shrink-0 border-b-2 py-1 transition-colors ${
                section === 'guis'
                  ? 'border-blue-600 text-slate-900'
                  : 'border-transparent hover:text-slate-900'
              }`}
            >
              GTK+ 3 GUIs
            </button>
            <button
              type="button"
              onClick={() => setSection('files')}
              className={`whitespace-nowrap shrink-0 border-b-2 py-1 transition-colors ${
                section === 'files'
                  ? 'border-blue-600 text-slate-900'
                  : 'border-transparent hover:text-slate-900'
              }`}
            >
              Source & Docs
            </button>
          </nav>
        </div>
      </header>

      <main className="mx-auto max-w-7xl px-4 py-8 sm:px-6">
        {/* Intro Strip */}
        <section className="mb-8 flex flex-col justify-between gap-4 border-b border-slate-200 pb-6 md:flex-row md:items-end">
          <div>
            <p className="text-xs font-medium text-slate-500">
              C++17 · POSIX TCP Sockets & std::thread · POSIX shm_open, mmap & Semaphores · GTK+ 3
            </p>
            <h1 className="mt-1 text-2xl font-bold tracking-tight text-slate-900 text-balance">
              Operating Systems Dual Chat Engineering Workbench
            </h1>
          </div>
          {overview && (
            <div className="flex flex-wrap items-center gap-3 text-xs text-slate-600 font-mono">
              <span>{overview.binaries.length} compiled C++ binaries</span>
              <span aria-hidden="true">/</span>
              <span>{overview.files.length} source & doc files</span>
            </div>
          )}
        </section>

        {/* SECTION 1: LIVE PROCESS LABS */}
        {section === 'labs' && (
          <div className="space-y-8">

            <div className="grid grid-cols-1 gap-6 lg:grid-cols-2">
              {/* SYSTEM 1 LIVE LAB */}
              <section className="flex flex-col rounded-lg border border-slate-200 bg-white p-6">
                <div className="mb-4 flex items-start justify-between gap-4">
                  <div>
                    <p className="text-xs font-medium text-blue-700">System 1 · TCP Sockets & Multithreading</p>
                    <h2 className="mt-0.5 text-lg font-bold text-slate-900">
                      Live Client-Server Socket Lab
                    </h2>
                    <p className="mt-1 text-xs text-slate-600">
                      Spawns compiled C++ <span className="font-mono">network_server</span> (port 5588) and two real TCP clients (<span className="font-mono">Student1</span>, <span className="font-mono">Student2</span>).
                    </p>
                  </div>
                  <div className="flex items-center gap-2 shrink-0">
                    {!netLogs.serverRunning ? (
                      <button
                        type="button"
                        onClick={handleStartNet}
                        disabled={netBusy}
                        className="inline-flex items-center gap-1.5 rounded-md bg-blue-600 px-3.5 py-2 text-xs font-semibold text-white hover:bg-blue-700 disabled:bg-slate-300 whitespace-nowrap"
                      >
                        <Play className="h-3.5 w-3.5" />
                        Launch Processes
                      </button>
                    ) : (
                      <button
                        type="button"
                        onClick={handleStopNet}
                        disabled={netBusy}
                        className="inline-flex items-center gap-1.5 rounded-md bg-red-600 px-3.5 py-2 text-xs font-semibold text-white hover:bg-red-700 disabled:bg-slate-300 whitespace-nowrap"
                      >
                        <Square className="h-3.5 w-3.5" />
                        Stop Lab
                      </button>
                    )}
                  </div>
                </div>

                <div className="mb-4 flex flex-wrap items-center gap-3 text-xs text-slate-600 font-mono">
                  <span>State: {netLogs.serverRunning ? 'Running' : 'Stopped'}</span>
                  <span aria-hidden="true">·</span>
                  <span>Server PID: {netLogs.serverPid || '—'}</span>
                  <span aria-hidden="true">·</span>
                  <span>Client1 PID: {netLogs.client1Pid || '—'}</span>
                  <span aria-hidden="true">·</span>
                  <span>Client2 PID: {netLogs.client2Pid || '—'}</span>
                </div>

                {netError && (
                  <p className="mb-3 rounded border border-red-200 bg-red-50 px-3 py-2 text-xs text-red-700">
                    {netError}
                  </p>
                )}

                <div className="mb-4 grid grid-cols-1 gap-3 sm:grid-cols-2">
                  <div className="flex gap-2">
                    <input
                      type="text"
                      value={netMsg1}
                      onChange={(e) => setNetMsg1(e.target.value)}
                      onKeyDown={(e) => e.key === 'Enter' && handleSendNet('client1')}
                      placeholder="Student1 message..."
                      disabled={!netLogs.serverRunning}
                      className="min-w-0 flex-1 rounded-md border border-slate-300 px-3 py-1.5 text-xs focus:border-blue-600 focus:outline-none disabled:bg-slate-100"
                    />
                    <button
                      type="button"
                      onClick={() => handleSendNet('client1')}
                      disabled={!netLogs.serverRunning}
                      className="inline-flex items-center gap-1 rounded-md bg-slate-900 px-3 py-1.5 text-xs font-medium text-white hover:bg-slate-800 disabled:bg-slate-300 whitespace-nowrap"
                    >
                      <Send className="h-3 w-3" />
                      Send
                    </button>
                  </div>
                  <div className="flex gap-2">
                    <input
                      type="text"
                      value={netMsg2}
                      onChange={(e) => setNetMsg2(e.target.value)}
                      onKeyDown={(e) => e.key === 'Enter' && handleSendNet('client2')}
                      placeholder="Student2 message..."
                      disabled={!netLogs.serverRunning}
                      className="min-w-0 flex-1 rounded-md border border-slate-300 px-3 py-1.5 text-xs focus:border-blue-600 focus:outline-none disabled:bg-slate-100"
                    />
                    <button
                      type="button"
                      onClick={() => handleSendNet('client2')}
                      disabled={!netLogs.serverRunning}
                      className="inline-flex items-center gap-1 rounded-md bg-slate-900 px-3 py-1.5 text-xs font-medium text-white hover:bg-slate-800 disabled:bg-slate-300 whitespace-nowrap"
                    >
                      <Send className="h-3 w-3" />
                      Send
                    </button>
                  </div>
                </div>

                <div className="space-y-3">
                  <div>
                    <div className="mb-1 flex items-center gap-1.5 text-xs font-medium text-slate-600">
                      <Terminal className="h-3.5 w-3.5" />
                      TCP Server Log (<span className="font-mono">network_server</span>)
                    </div>
                    <pre className="h-28 overflow-auto rounded border border-slate-200 bg-slate-950 p-3 text-xs text-slate-200 font-mono">
                      {netLogs.serverLogs.length > 0
                        ? netLogs.serverLogs.join('\n')
                        : 'Click "Launch Processes" to start the real C++ TCP server.'}
                    </pre>
                  </div>
                  <div className="grid grid-cols-1 gap-3 sm:grid-cols-2">
                    <div>
                      <div className="mb-1 text-xs font-medium text-slate-600">Student1 Output</div>
                      <pre className="h-32 overflow-auto rounded border border-slate-200 bg-slate-50 p-2.5 text-xs text-slate-800 font-mono">
                        {netLogs.client1Logs.length > 0 ? netLogs.client1Logs.join('\n') : 'Waiting...'}
                      </pre>
                    </div>
                    <div>
                      <div className="mb-1 text-xs font-medium text-slate-600">Student2 Output</div>
                      <pre className="h-32 overflow-auto rounded border border-slate-200 bg-slate-50 p-2.5 text-xs text-slate-800 font-mono">
                        {netLogs.client2Logs.length > 0 ? netLogs.client2Logs.join('\n') : 'Waiting...'}
                      </pre>
                    </div>
                  </div>
                </div>
              </section>

              {/* SYSTEM 2 LIVE LAB */}
              <section className="flex flex-col rounded-lg border border-slate-200 bg-white p-6">
                <div className="mb-4 flex items-start justify-between gap-4">
                  <div>
                    <p className="text-xs font-medium text-teal-700">System 2 · POSIX Shared Memory & Semaphores</p>
                    <h2 className="mt-0.5 text-lg font-bold text-slate-900">
                      Live Multi-Process IPC Lab
                    </h2>
                    <p className="mt-1 text-xs text-slate-600">
                      Spawns two independent <span className="font-mono">shm_chat_cli</span> OS processes sharing <span className="font-mono">/os_chat_web_demo</span> via <span className="font-mono">mmap()</span> and POSIX semaphores.
                    </p>
                  </div>
                  <div className="flex items-center gap-2 shrink-0">
                    {!shmLogs.running ? (
                      <button
                        type="button"
                        onClick={handleStartShm}
                        disabled={shmBusy}
                        className="inline-flex items-center gap-1.5 rounded-md bg-teal-700 px-3.5 py-2 text-xs font-semibold text-white hover:bg-teal-800 disabled:bg-slate-300 whitespace-nowrap"
                      >
                        <Play className="h-3.5 w-3.5" />
                        Launch Processes
                      </button>
                    ) : (
                      <button
                        type="button"
                        onClick={handleStopShm}
                        disabled={shmBusy}
                        className="inline-flex items-center gap-1.5 rounded-md bg-red-600 px-3.5 py-2 text-xs font-semibold text-white hover:bg-red-700 disabled:bg-slate-300 whitespace-nowrap"
                      >
                        <Square className="h-3.5 w-3.5" />
                        Detach & Unlink
                      </button>
                    )}
                  </div>
                </div>

                <div className="mb-4 flex flex-wrap items-center gap-3 text-xs text-slate-600 font-mono">
                  <span>State: {shmLogs.running ? 'Attached' : 'Detached'}</span>
                  <span aria-hidden="true">·</span>
                  <span>ProcessA PID: {shmLogs.procAPid || '—'}</span>
                  <span aria-hidden="true">·</span>
                  <span>ProcessB PID: {shmLogs.procBPid || '—'}</span>
                </div>

                {shmError && (
                  <p className="mb-3 rounded border border-red-200 bg-red-50 px-3 py-2 text-xs text-red-700">
                    {shmError}
                  </p>
                )}

                <div className="mb-4 grid grid-cols-1 gap-3 sm:grid-cols-2">
                  <div className="flex gap-2">
                    <input
                      type="text"
                      value={shmMsgA}
                      onChange={(e) => setShmMsgA(e.target.value)}
                      onKeyDown={(e) => e.key === 'Enter' && handleSendShm('procA')}
                      placeholder="ProcessA message..."
                      disabled={!shmLogs.running}
                      className="min-w-0 flex-1 rounded-md border border-slate-300 px-3 py-1.5 text-xs focus:border-teal-700 focus:outline-none disabled:bg-slate-100"
                    />
                    <button
                      type="button"
                      onClick={() => handleSendShm('procA')}
                      disabled={!shmLogs.running}
                      className="inline-flex items-center gap-1 rounded-md bg-slate-900 px-3 py-1.5 text-xs font-medium text-white hover:bg-slate-800 disabled:bg-slate-300 whitespace-nowrap"
                    >
                      <Send className="h-3 w-3" />
                      Write
                    </button>
                  </div>
                  <div className="flex gap-2">
                    <input
                      type="text"
                      value={shmMsgB}
                      onChange={(e) => setShmMsgB(e.target.value)}
                      onKeyDown={(e) => e.key === 'Enter' && handleSendShm('procB')}
                      placeholder="ProcessB message..."
                      disabled={!shmLogs.running}
                      className="min-w-0 flex-1 rounded-md border border-slate-300 px-3 py-1.5 text-xs focus:border-teal-700 focus:outline-none disabled:bg-slate-100"
                    />
                    <button
                      type="button"
                      onClick={() => handleSendShm('procB')}
                      disabled={!shmLogs.running}
                      className="inline-flex items-center gap-1 rounded-md bg-slate-900 px-3 py-1.5 text-xs font-medium text-white hover:bg-slate-800 disabled:bg-slate-300 whitespace-nowrap"
                    >
                      <Send className="h-3 w-3" />
                      Write
                    </button>
                  </div>
                </div>

                <div className="space-y-3">
                  <div>
                    <div className="mb-1 text-xs font-medium text-slate-600">
                      Live <span className="font-mono">/dev/shm</span> Kernel Objects
                    </div>
                    <pre className="h-28 overflow-auto rounded border border-slate-200 bg-slate-950 p-3 text-xs text-slate-200 font-mono">
                      {shmLogs.devShm.length > 0
                        ? shmLogs.devShm.map((f) => `/dev/shm/${f}`).join('\n')
                        : '(empty — no residual shared memory or semaphore objects in /dev/shm)'}
                    </pre>
                  </div>
                  <div className="grid grid-cols-1 gap-3 sm:grid-cols-2">
                    <div>
                      <div className="mb-1 text-xs font-medium text-slate-600">ProcessA Output</div>
                      <pre className="h-32 overflow-auto rounded border border-slate-200 bg-slate-50 p-2.5 text-xs text-slate-800 font-mono">
                        {shmLogs.procALogs.length > 0 ? shmLogs.procALogs.join('\n') : 'Waiting...'}
                      </pre>
                    </div>
                    <div>
                      <div className="mb-1 text-xs font-medium text-slate-600">ProcessB Output</div>
                      <pre className="h-32 overflow-auto rounded border border-slate-200 bg-slate-50 p-2.5 text-xs text-slate-800 font-mono">
                        {shmLogs.procBLogs.length > 0 ? shmLogs.procBLogs.join('\n') : 'Waiting...'}
                      </pre>
                    </div>
                  </div>
                </div>
              </section>
            </div>
          </div>
        )}

        {/* SECTION 2: GTK+ 3 GUIs */}
        {section === 'guis' && (
          <div className="grid grid-cols-1 gap-8 lg:grid-cols-2">
            <article className="rounded-lg border border-slate-200 bg-white p-6">
              <p className="text-xs font-medium text-blue-700">GUI One · NetworkChat/gui/network_chat_gui.cpp</p>
              <h2 className="mt-1 text-lg font-bold text-slate-900">
                Network Chat Desktop GUI (GTK+ 3)
              </h2>
              <p className="mt-1 text-sm text-slate-600">
                Captured live under Xvfb while connected to <span className="font-mono">network_server</span> over loopback TCP.
              </p>
              <div className="mt-4 overflow-hidden rounded border border-slate-200 bg-slate-100">
                <img
                  src={netGuiImg}
                  alt="Network Chat GTK+ 3 GUI running with live TCP socket message"
                  className="w-full object-contain"
                />
              </div>
              <pre className="mt-4 overflow-auto rounded border border-slate-200 bg-slate-950 p-3 text-xs text-slate-100 font-mono">
                {`./OperatingSystemsChat/bin/network_server 5555\n./OperatingSystemsChat/bin/network_chat_gui`}
              </pre>
            </article>

            <article className="rounded-lg border border-slate-200 bg-white p-6">
              <p className="text-xs font-medium text-teal-700">GUI Two · SharedMemoryChat/gui/shm_chat_gui.cpp</p>
              <h2 className="mt-1 text-lg font-bold text-slate-900">
                Shared Memory Chat Desktop GUI (GTK+ 3)
              </h2>
              <p className="mt-1 text-sm text-slate-600">
                Captured live under Xvfb while attached to <span className="font-mono">/os_chat_shot</span> with a second OS process writing via POSIX semaphores.
              </p>
              <div className="mt-4 overflow-hidden rounded border border-slate-200 bg-slate-100">
                <img
                  src={shmGuiImg}
                  alt="Shared Memory Chat GTK+ 3 GUI receiving message from independent process"
                  className="w-full object-contain"
                />
              </div>
              <pre className="mt-4 overflow-auto rounded border border-slate-200 bg-slate-950 p-3 text-xs text-slate-100 font-mono">
                {`./OperatingSystemsChat/bin/shm_chat_gui &\n./OperatingSystemsChat/bin/shm_chat_gui &`}
              </pre>
            </article>
          </div>
        )}

        {/* SECTION 3: SOURCE & DOCS EXPLORER */}
        {section === 'files' && (
          <div className="grid grid-cols-1 gap-6 lg:grid-cols-[280px_1fr]">
            <aside className="rounded-lg border border-slate-200 bg-white p-4">
              <div className="mb-3 flex items-center gap-2 text-xs font-semibold text-slate-900">
                <FolderTree className="h-4 w-4 text-slate-500" />
                OperatingSystemsChat/
              </div>
              <div className="max-h-[600px] space-y-1 overflow-auto">
                {(overview?.files ?? []).map((file) => (
                  <button
                    key={file}
                    type="button"
                    onClick={() => setSelectedFile(file)}
                    className={`flex w-full items-center gap-2 rounded px-2.5 py-1.5 text-left text-xs font-mono transition-colors ${
                      selectedFile === file
                        ? 'bg-slate-900 text-white'
                        : 'text-slate-700 hover:bg-slate-100'
                    }`}
                  >
                    <FileCode2 className="h-3.5 w-3.5 shrink-0" />
                    <span className="truncate">{file}</span>
                  </button>
                ))}
              </div>
            </aside>

            <section className="rounded-lg border border-slate-200 bg-white p-5">
              <div className="mb-3 flex items-center justify-between border-b border-slate-200 pb-3">
                <span className="text-sm font-semibold text-slate-900 font-mono">
                  OperatingSystemsChat/{selectedFile}
                </span>
              </div>
              {selectedFile.endsWith('.png') ? (
                <img
                  src={`/api/file?path=${encodeURIComponent(selectedFile)}`}
                  alt={selectedFile}
                  className="max-w-full rounded border border-slate-200"
                />
              ) : fileLoading ? (
                <div className="space-y-2 py-4">
                  <div className="h-4 w-3/4 rounded bg-slate-100" />
                  <div className="h-4 w-2/3 rounded bg-slate-100" />
                  <div className="h-4 w-1/2 rounded bg-slate-100" />
                </div>
              ) : (
                <pre className="max-h-[600px] overflow-auto rounded border border-slate-200 bg-slate-50 p-4 text-xs leading-relaxed text-slate-800 font-mono">
                  {fileContent}
                </pre>
              )}
            </section>
          </div>
        )}
      </main>
    </div>
  );
}
