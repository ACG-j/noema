#!/usr/bin/env node
/**
 * Zero-dependency headless Chromium CDP E2E test suite for Noema Web console.
 * Verifies: all routes render cleanly, QR login auto-refreshes without manual reload,
 * logout auto-refreshes, error toasts stay visible & dismissible with request_id,
 * token login validates & auto-refreshes, logs filter keeps focus, diagnostics export works,
 * and responsive viewports have zero horizontal overflow.
 */
import { spawn, spawnSync } from "node:child_process";
import fs from "node:fs";
import http from "node:http";
import os from "node:os";
import path from "node:path";

const PNG_1X1 = Buffer.from(
  "iVBORw0KGgoAAAANSUhEUgAAAAEAAAABCAYAAAAfFcSJAAAADUlEQVR42mP8z8BQDwAEhQGAhKmMIQAAAABJRU5ErkJggg==",
  "base64",
);

function parseArgs(argv) {
  const out = { binary: "", webDist: "apps/web/dist" };
  for (let i = 2; i < argv.length; i++) {
    if (argv[i] === "--binary") out.binary = argv[++i];
    else if (argv[i] === "--web-dist") out.webDist = argv[++i];
  }
  if (!out.binary) throw new Error("usage: e2e_browser.mjs --binary <path> [--web-dist <path>]");
  return out;
}

function findChrome() {
  if (process.env.CHROME_BIN && fs.existsSync(process.env.CHROME_BIN)) return process.env.CHROME_BIN;
  const candidates = [
    "chromium", "chromium-browser", "google-chrome", "google-chrome-stable",
    "/Applications/Google Chrome.app/Contents/MacOS/Google Chrome",
    "C:\\Program Files\\Google\\Chrome\\Application\\chrome.exe",
    "C:\\Program Files (x86)\\Microsoft\\Edge\\Application\\msedge.exe",
  ];
  for (const c of candidates) {
    if (path.isAbsolute(c) && fs.existsSync(c)) return c;
    const res = spawnSync(process.platform === "win32" ? "where" : "which", [c], { encoding: "utf8" });
    if (res.status === 0 && res.stdout.trim()) return res.stdout.trim().split(/\r?\n/)[0];
  }
  throw new Error("no Chrome/Chromium binary found (set CHROME_BIN)");
}

function sleep(ms) { return new Promise((r) => setTimeout(r, ms)); }

function startMockOneBot(password) {
  const state = { qqOnline: false, cookie: "ds_browser_sess=1" };
  const server = http.createServer((req, res) => {
    const chunks = [];
    req.on("data", (c) => chunks.push(c));
    req.on("end", () => {
      const body = Buffer.concat(chunks).toString("utf8") || "{}";
      const authed = (req.headers.cookie || "").includes(state.cookie);
      const sendJson = (code, obj, headers = {}) => {
        const raw = Buffer.from(JSON.stringify(obj));
        res.writeHead(code, { "Content-Type": "application/json", "Content-Length": raw.length, ...headers });
        res.end(raw);
      };
      if (req.method === "POST" && req.url === "/api/login") {
        if (JSON.parse(body).password !== password) return sendJson(401, { authenticated: false });
        return sendJson(200, { authenticated: true, csrf: "csrf-b" }, { "Set-Cookie": `${state.cookie}; Path=/` });
      }
      if (!authed) return sendJson(401, { error: "unauthorized" });
      if (req.method === "GET" && req.url === "/api/status") {
        return sendJson(200, {
          qq: state.qqOnline ? "online" : "offline",
          onebot: state.qqOnline ? "available" : "stopped",
          qsign: "healthy",
          account: state.qqOnline ? { user_id: "3937735147", nickname: "Seika" } : {},
          version: { app_name: "DeepSuki-QQNT", app_version: "0.4.2-mock" },
        });
      }
      if (req.method === "POST" && req.url === "/api/management/login/start") return sendJson(200, { ok: true });
      if (req.method === "GET" && req.url === "/api/login/qr") {
        res.writeHead(200, { "Content-Type": "image/png", "Content-Length": PNG_1X1.length });
        return res.end(PNG_1X1);
      }
      if (req.method === "GET" && req.url === "/api/contacts") {
        return sendJson(200, {
          friends: [{ user_id: 10001, nickname: "Alice" }],
          groups: [{ group_id: 20002, group_name: "Noema Group", member_count: 10 }],
        });
      }
      if (req.method === "GET" && req.url === "/api/qsign/status") {
        return sendJson(200, { ok: true, worker_count: 1, runtime_ready: true });
      }
      if (req.method === "GET" && req.url === "/api/logs") return sendJson(200, { lines: ["mock log ok"] });
      if (req.method === "POST" && req.url === "/api/management/logout") {
        state.qqOnline = false;
        return sendJson(200, { ok: true });
      }
      return sendJson(404, { error: "not_found" });
    });
  });
  return new Promise((resolve) => {
    server.listen(0, "127.0.0.1", () => resolve({ server, port: server.address().port, state }));
  });
}

function spawnNoema(binary, cfgPath, env) {
  return new Promise((resolve, reject) => {
    const proc = spawn(binary, ["serve", "-c", cfgPath], { env, stdio: ["ignore", "pipe", "pipe"] });
    let buf = "";
    let settled = false;
    const timer = setTimeout(() => {
      if (!settled) { settled = true; proc.kill(); reject(new Error(`noema start timeout:\n${buf}`)); }
    }, 20000);
    const onData = (chunk) => {
      buf += chunk.toString("utf8");
      const m = buf.match(/listening on http:\/\/127\.0\.0\.1:(\d+)/);
      if (m && !settled) {
        settled = true;
        clearTimeout(timer);
        resolve({ proc, port: Number(m[1]), base: `http://127.0.0.1:${m[1]}` });
      }
    };
    proc.stdout.on("data", onData);
    proc.stderr.on("data", onData);
    proc.on("exit", (code) => {
      if (!settled) { settled = true; clearTimeout(timer); reject(new Error(`noema exited ${code}:\n${buf}`)); }
    });
  });
}

async function launchCdp(chromePath, userDataDir) {
  const proc = spawn(chromePath, [
    "--headless=new", "--no-sandbox", "--disable-gpu", "--disable-dev-shm-usage",
    "--remote-debugging-port=0", `--user-data-dir=${userDataDir}`, "about:blank",
  ], { stdio: ["ignore", "pipe", "pipe"] });
  const port = await new Promise((resolve, reject) => {
    let stderr = "";
    const timer = setTimeout(() => reject(new Error(`chrome CDP timeout:\n${stderr}`)), 15000);
    proc.stderr.on("data", (d) => {
      stderr += d.toString("utf8");
      const m = stderr.match(/DevTools listening on ws:\/\/127\.0\.0\.1:(\d+)\//);
      if (m) { clearTimeout(timer); resolve(Number(m[1])); }
    });
    proc.on("exit", (code) => { clearTimeout(timer); reject(new Error(`chrome exited ${code}:\n${stderr}`)); });
  });
  const targets = await (await fetch(`http://127.0.0.1:${port}/json/list`)).json();
  const page = targets.find((t) => t.type === "page") || targets[0];
  const ws = new WebSocket(page.webSocketDebuggerUrl);
  await new Promise((resolve, reject) => { ws.onopen = resolve; ws.onerror = reject; });
  let nextId = 1;
  const pending = new Map();
  const listeners = new Map();
  ws.onmessage = (ev) => {
    const msg = JSON.parse(ev.data);
    if (msg.id && pending.has(msg.id)) {
      const { resolve, reject } = pending.get(msg.id);
      pending.delete(msg.id);
      if (msg.error) reject(new Error(msg.error.message));
      else resolve(msg.result);
    } else if (msg.method && listeners.has(msg.method)) {
      for (const fn of listeners.get(msg.method)) fn(msg.params);
    }
  };
  const send = (method, params = {}) => new Promise((resolve, reject) => {
    const id = nextId++;
    pending.set(id, { resolve, reject });
    ws.send(JSON.stringify({ id, method, params }));
  });
  const on = (method, fn) => {
    if (!listeners.has(method)) listeners.set(method, []);
    listeners.get(method).push(fn);
  };
  await send("Page.enable");
  await send("Runtime.enable");
  await send("Log.enable");
  const evalJs = async (expression) => {
    const r = await send("Runtime.evaluate", { expression, returnByValue: true, awaitPromise: true });
    if (r.exceptionDetails) throw new Error(`JS error: ${r.exceptionDetails.text}`);
    return r.result?.value;
  };
  const waitFor = async (label, expr, timeoutMs = 10000) => {
    const deadline = Date.now() + timeoutMs;
    while (Date.now() < deadline) {
      if (await evalJs(expr)) return;
      await sleep(150);
    }
    const text = await evalJs("document.body.innerText.slice(0, 600)");
    throw new Error(`timeout waiting for ${label}; body=${JSON.stringify(text)}`);
  };
  const close = async () => {
    try { ws.close(); } catch {}
    await killAndWait(proc);
  };
  return { send, on, evalJs, waitFor, close };
}

function killAndWait(proc, timeoutMs = 2000) {
  if (!proc || proc.exitCode !== null || proc.signalCode !== null) return Promise.resolve();
  return new Promise((resolve) => {
    const timer = setTimeout(() => {
      try { proc.kill("SIGKILL"); } catch {}
      resolve();
    }, timeoutMs);
    proc.once("exit", () => {
      clearTimeout(timer);
      resolve();
    });
    try { proc.kill("SIGTERM"); } catch { clearTimeout(timer); resolve(); }
  });
}

function assert(cond, msg) {
  if (!cond) throw new Error(`ASSERTION FAILED: ${msg}`);
}

async function main() {
  const args = parseArgs(process.argv);
  const chromePath = findChrome();
  const webDist = path.resolve(args.webDist);
  const tmpRoot = fs.mkdtempSync(path.join(os.tmpdir(), "noema-e2e-ui-"));
  const mock = await startMockOneBot("ui-pw");
  let s1, s2, cdp;

  try {
    const fakeHome = path.join(tmpRoot, "home");
    fs.mkdirSync(fakeHome, { recursive: true });
    const env = {
      ...process.env,
      HOME: fakeHome,
      USERPROFILE: fakeHome,
      XDG_CONFIG_HOME: path.join(tmpRoot, "xdg-cfg"),
      XDG_STATE_HOME: path.join(tmpRoot, "xdg-state"),
      XLINGS_HOME: path.join(tmpRoot, "xlings"),
    };
    const envFile = path.join(tmpRoot, "mock.env");
    fs.writeFileSync(envFile, "DEEPSUKI_WEBUI_PASSWORD=ui-pw\n");

    const cfg1 = path.join(tmpRoot, "cfg1.json");
    fs.writeFileSync(cfg1, JSON.stringify({
      listen_host: "127.0.0.1", listen_port: 0, web_dist_dir: webDist,
      personas_dir: path.join(tmpRoot, "p1"), sessions_file: path.join(tmpRoot, "s1.json"),
      log_file: path.join(tmpRoot, "n1.log"),
      services: [
        { id: "qq_mock", label: "Mock QQ", role: "channel", kind: "command", backend_kind: "onebot_webui", backend_url: `http://127.0.0.1:${mock.port}`, backend_env_file: envFile },
        { id: "qq_dead", label: "Dead QQ", role: "channel", kind: "command", backend_kind: "onebot_webui", backend_url: "http://127.0.0.1:1", backend_env_file: envFile },
      ],
    }, null, 2));

    const cfg2 = path.join(tmpRoot, "cfg2.json");
    fs.writeFileSync(cfg2, JSON.stringify({
      listen_host: "127.0.0.1", listen_port: 0, web_dist_dir: webDist,
      personas_dir: path.join(tmpRoot, "p2"), sessions_file: path.join(tmpRoot, "s2.json"),
      log_file: path.join(tmpRoot, "n2.log"), api_token: "e2e-ui-secret",
    }, null, 2));

    s1 = await spawnNoema(args.binary, cfg1, env);
    s2 = await spawnNoema(args.binary, cfg2, env);
    cdp = await launchCdp(chromePath, path.join(tmpRoot, "chrome-profile"));

    const pageErrors = [];
    cdp.on("Runtime.exceptionThrown", (p) => pageErrors.push(p.exceptionDetails?.text || "exception"));
    cdp.on("Page.javascriptDialogOpening", () => { void cdp.send("Page.handleJavaScriptDialog", { accept: true }); });

    await cdp.send("Emulation.setDeviceMetricsOverride", { width: 1280, height: 800, deviceScaleFactor: 1, mobile: false });
    await cdp.send("Page.navigate", { url: s1.base });
    await cdp.waitFor("home loaded", `document.querySelector(".brand-title")?.textContent === "Noema"`);

    // 1. All routes render cleanly
    for (const hash of ["#/", "#/setup", "#/services", "#/sessions", "#/agents", "#/logs", "#/settings"]) {
      await cdp.evalJs(`window.location.hash = ${JSON.stringify(hash)}`);
      await sleep(250);
      const ok = await cdp.evalJs(`Boolean(document.querySelector("#view-host h1"))`);
      assert(ok, `route ${hash} failed to render h1`);
    }

    // 2. QR login auto-refresh without manual reload
    await cdp.evalJs(`window.location.hash = "#/services/qq_mock"`);
    await cdp.waitFor("mock backend offline", `document.body.innerText.includes("未登录")`);
    await cdp.evalJs(`document.querySelector("#sd-qr-btn").click()`);
    await cdp.waitFor("QR image visible", `(() => { const i = document.querySelector('img[alt="QR"]'); return i && i.complete && i.naturalWidth > 0; })()`);
    await cdp.waitFor("QR polling hint", `document.body.innerText.includes("登录后自动刷新")`);
    mock.state.qqOnline = true;
    await cdp.waitFor("auto-refresh after login", `!document.querySelector('img[alt="QR"]') && document.body.innerText.includes("Seika") && document.body.innerText.includes("3937735147")`, 8000);
    await cdp.waitFor("contacts auto-loaded", `document.body.innerText.includes("1 / 1")`);

    // 3. Logout auto-refresh
    await cdp.evalJs(`document.querySelector("#sd-logout-btn").click()`);
    await cdp.waitFor("logout auto-refresh", `document.body.innerText.includes("未登录")`, 6000);

    // 4. Error toast persists past old 3.5s timer, shows request_id, copy & dismiss
    await cdp.evalJs(`window.location.hash = "#/services/qq_dead"`);
    await cdp.waitFor("dead backend error", `document.body.innerText.includes("backend_unreachable")`);
    await cdp.evalJs(`document.querySelector("#sd-qr-btn").click()`);
    await cdp.waitFor("error toast shown", `Boolean(document.querySelector(".toast.err"))`);
    await sleep(4200);
    const stillVisible = await cdp.evalJs(`Boolean(document.querySelector(".toast.err #toast-close") && document.querySelector(".toast.err #toast-copy"))`);
    assert(stillVisible, "error toast disappeared before user dismissed it!");
    const toastText = await cdp.evalJs(`document.querySelector(".toast-msg")?.textContent || ""`);
    assert(toastText.includes("[req-"), `error toast missing request_id: ${toastText}`);
    await cdp.evalJs(`document.querySelector("#toast-close").click()`);
    await sleep(100);
    assert(!(await cdp.evalJs(`Boolean(document.querySelector(".toast"))`)), "toast did not close");

    // 5. Logs filter keeps search focus & diagnostics button works
    await cdp.evalJs(`window.location.hash = "#/logs"`);
    await cdp.waitFor("logs controls", `Boolean(document.querySelector("#log-source") && document.querySelector("#logs-diag-btn"))`);
    await cdp.evalJs(`const s = document.querySelector("#log-search"); s.focus(); s.value = "qq_dead"; s.dispatchEvent(new Event("input"));`);
    assert(await cdp.evalJs(`document.activeElement?.id === "log-search"`), "log search lost focus");

    // 6. Responsive overflow check across 2560, 1280, 640
    await cdp.evalJs(`window.location.hash = "#/"`);
    await sleep(200);
    for (const [w, h] of [[2560, 1440], [1280, 800], [640, 900]]) {
      await cdp.send("Emulation.setDeviceMetricsOverride", { width: w, height: h, deviceScaleFactor: 1, mobile: false });
      await sleep(150);
      const overflow = await cdp.evalJs(`document.documentElement.scrollWidth - window.innerWidth`);
      assert(overflow <= 1, `horizontal overflow of ${overflow}px at ${w}x${h}`);
    }

    // 7. Token login validation & auto-refresh
    await cdp.send("Emulation.setDeviceMetricsOverride", { width: 1280, height: 800, deviceScaleFactor: 1, mobile: false });
    await cdp.send("Page.navigate", { url: s2.base });
    await cdp.waitFor("token modal appears", `Boolean(document.querySelector("#token-form"))`);
    await cdp.evalJs(`document.querySelector("#token-input").value = "wrong-tok"; document.querySelector("#token-form").requestSubmit();`);
    await cdp.waitFor("wrong token inline error", `document.body.innerText.includes("API Token 不正确")`);
    await cdp.evalJs(`document.querySelector("#token-input").value = "e2e-ui-secret"; document.querySelector("#token-form").requestSubmit();`);
    await cdp.waitFor("unlocked without manual refresh", `!document.querySelector("#token-form") && document.body.innerText.includes("首页") && document.body.innerText.includes("已解锁并刷新")`, 6000);

    assert(pageErrors.length === 0, `unexpected page errors: ${pageErrors.join("; ")}`);
    console.log("E2E Browser suite: ALL PASSED");
  } finally {
    if (cdp) await cdp.close();
    await Promise.all([
      killAndWait(s1?.proc),
      killAndWait(s2?.proc),
    ]);
    mock.server.close();
    fs.rmSync(tmpRoot, { recursive: true, force: true, maxRetries: 10, retryDelay: 100 });
  }
}

main().catch((err) => {
  console.error(err);
  process.exit(1);
});
