#include "TrackerHttpServer.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef _WINSOCKAPI_
#include <winsock2.h>
#endif
#pragma comment(lib, "ws2_32.lib")
using SocketType = SOCKET;
constexpr SocketType kInvalidSocket = INVALID_SOCKET;
using SockLenType = int;
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#include <unistd.h>
using SocketType = int;
constexpr SocketType kInvalidSocket = -1;
using SockLenType = socklen_t;
#endif

#include "ItemTracker/ItemTracker.h"
#include "2s2h/Rando/CheckTracker/CheckTracker.h"

#include <atomic>
#include <chrono>
#include <mutex>
#include <string>
#include <thread>
#include <nlohmann/json.hpp>

namespace TrackerHttpServer {

namespace {

std::atomic<bool> sRunning{ false };
std::thread sServerThread;
SocketType sListenSocket = kInvalidSocket;

std::mutex sStateMutex;
std::string sCachedJson = R"({"items":{"saveLoaded":false,"groups":[]},"checks":{"randoActive":false,"scenes":[],"totalChecks":0,"obtainedChecks":0}})";
std::chrono::steady_clock::time_point sLastUpdate{};

const char* kIndexHtml = R"HTML(<!DOCTYPE html>
<html lang="es">
<head>
<meta charset="UTF-8">
<meta name="viewport" content="width=device-width, initial-scale=1.0, maximum-scale=1.0, user-scalable=no">
<title>2Ship2Harkinian Tracker</title>
<style>
  :root {
    --bg: #0f111a;
    --card: #191c2b;
    --card-border: #2a2f45;
    --text: #e6e9f2;
    --muted: #7f86a3;
    --accent: #a855f7;
    --green: #22c55e;
    --purple: #c084fc;
    --amber: #f59e0b;
  }
  * { box-sizing: border-box; margin: 0; padding: 0; }
  body {
    font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Roboto, sans-serif;
    background: var(--bg);
    color: var(--text);
    padding-bottom: 24px;
  }
  header {
    position: sticky;
    top: 0;
    z-index: 20;
    background: rgba(15, 17, 26, 0.95);
    backdrop-filter: blur(8px);
    border-bottom: 1px solid var(--card-border);
    padding: 10px 12px 0;
  }
  .top-bar {
    display: flex;
    justify-content: space-between;
    align-items: center;
    margin-bottom: 10px;
  }
  .title { font-size: 16px; font-weight: 700; letter-spacing: 0.3px; }
  .status {
    font-size: 12px;
    color: var(--muted);
    display: flex;
    align-items: center;
    gap: 6px;
  }
  .dot {
    width: 8px;
    height: 8px;
    border-radius: 50%;
    background: var(--green);
  }
  .dot.offline { background: #ef4444; }
  .tabs {
    display: flex;
    gap: 6px;
  }
  .tab {
    flex: 1;
    text-align: center;
    padding: 10px 8px;
    font-size: 14px;
    font-weight: 600;
    color: var(--muted);
    border: none;
    background: transparent;
    border-bottom: 2px solid transparent;
    cursor: pointer;
  }
  .tab.active {
    color: var(--text);
    border-bottom-color: var(--accent);
  }
  main { padding: 12px; max-width: 720px; margin: 0 auto; }
  .panel { display: none; }
  .panel.active { display: block; }
  .controls {
    display: flex;
    flex-wrap: wrap;
    gap: 8px;
    margin-bottom: 12px;
  }
  input[type="search"] {
    flex: 1;
    min-width: 180px;
    padding: 9px 12px;
    border-radius: 8px;
    border: 1px solid var(--card-border);
    background: var(--card);
    color: var(--text);
    font-size: 14px;
  }
  .toggle-btn {
    padding: 8px 12px;
    border-radius: 8px;
    border: 1px solid var(--card-border);
    background: var(--card);
    color: var(--muted);
    font-size: 13px;
    font-weight: 600;
    cursor: pointer;
  }
  .toggle-btn.on {
    border-color: var(--accent);
    color: var(--text);
    background: rgba(168, 85, 247, 0.16);
  }
  .group {
    background: var(--card);
    border: 1px solid var(--card-border);
    border-radius: 10px;
    padding: 10px;
    margin-bottom: 12px;
  }
  .group-title {
    font-size: 13px;
    font-weight: 700;
    color: var(--muted);
    text-transform: uppercase;
    margin-bottom: 8px;
    display: flex;
    justify-content: space-between;
  }
  .items-grid {
    display: grid;
    grid-template-columns: repeat(auto-fill, minmax(110px, 1fr));
    gap: 6px;
  }
  .item-chip {
    padding: 7px 8px;
    border-radius: 7px;
    font-size: 12px;
    line-height: 1.25;
    border: 1px solid var(--card-border);
    background: #121521;
    color: var(--muted);
    opacity: 0.45;
  }
  .item-chip.obtained {
    opacity: 1;
    color: var(--text);
    border-color: rgba(34, 197, 94, 0.55);
    background: rgba(34, 197, 94, 0.12);
    font-weight: 600;
  }
  .progress-wrap {
    background: var(--card);
    border: 1px solid var(--card-border);
    border-radius: 10px;
    padding: 10px 12px;
    margin-bottom: 12px;
  }
  .progress-text {
    display: flex;
    justify-content: space-between;
    font-size: 13px;
    margin-bottom: 6px;
    font-weight: 600;
  }
  .progress-bar {
    height: 8px;
    background: #10131e;
    border-radius: 999px;
    overflow: hidden;
  }
  .progress-fill {
    height: 100%;
    background: linear-gradient(90deg, var(--accent), var(--green));
    width: 0%;
    transition: width 0.25s ease;
  }
  .scene {
    background: var(--card);
    border: 1px solid var(--card-border);
    border-radius: 10px;
    margin-bottom: 10px;
    overflow: hidden;
  }
  .scene.current {
    border-color: var(--amber);
  }
  .scene-header {
    width: 100%;
    text-align: left;
    background: transparent;
    border: none;
    color: var(--text);
    padding: 11px 12px;
    font-size: 14px;
    font-weight: 700;
    display: flex;
    justify-content: space-between;
    align-items: center;
    cursor: pointer;
  }
  .scene-count { font-size: 12px; color: var(--muted); }
  .scene-count.complete { color: var(--green); }
  .check-list {
    border-top: 1px solid var(--card-border);
    padding: 6px 12px;
  }
  .check-row {
    padding: 7px 0;
    border-bottom: 1px solid rgba(42, 47, 69, 0.45);
    font-size: 13px;
    display: flex;
    justify-content: space-between;
    gap: 8px;
  }
  .check-row:last-child { border-bottom: none; }
  .check-row.obtained { color: var(--green); }
  .check-row.skipped { color: var(--purple); }
  .check-row.out-of-logic { color: var(--muted); opacity: 0.6; }
  .badge {
    font-size: 11px;
    padding: 2px 6px;
    border-radius: 5px;
    background: rgba(255, 255, 255, 0.06);
    white-space: nowrap;
  }
  .empty {
    text-align: center;
    color: var(--muted);
    padding: 28px 12px;
    font-size: 14px;
  }
</style>
</head>
<body>
<header>
  <div class="top-bar">
    <div class="title">2Ship2Harkinian Tracker</div>
    <div class="status"><span id="dot" class="dot"></span><span id="statusText">Conectado</span></div>
  </div>
  <div class="tabs">
    <button class="tab active" data-tab="items">Item Tracker</button>
    <button class="tab" data-tab="checks">Check Tracker</button>
  </div>
</header>
<main>
  <section id="items" class="panel active">
    <div class="controls">
      <input id="itemSearch" type="search" placeholder="Buscar item...">
      <button id="onlyObtainedBtn" class="toggle-btn">Solo obtenidos</button>
    </div>
    <div id="itemsContainer"></div>
  </section>

  <section id="checks" class="panel">
    <div class="progress-wrap">
      <div class="progress-text">
        <span>Progreso Randomizer</span>
        <span id="checksSummary">0 / 0</span>
      </div>
      <div class="progress-bar"><div id="checksFill" class="progress-fill"></div></div>
    </div>
    <div class="controls">
      <input id="checkSearch" type="search" placeholder="Buscar check o escena...">
      <button id="hideCollectedBtn" class="toggle-btn on">Ocultar completados</button>
      <button id="onlyLogicBtn" class="toggle-btn">Solo en lógica</button>
    </div>
    <div id="checksContainer"></div>
  </section>
</main>
<script>
  let state = null;
  let onlyObtained = false;
  let hideCollected = true;
  let onlyLogic = false;
  const collapsedScenes = new Set();

  document.querySelectorAll('.tab').forEach(btn => {
    btn.addEventListener('click', () => {
      document.querySelectorAll('.tab').forEach(t => t.classList.remove('active'));
      document.querySelectorAll('.panel').forEach(p => p.classList.remove('active'));
      btn.classList.add('active');
      document.getElementById(btn.dataset.tab).classList.add('active');
    });
  });

  document.getElementById('onlyObtainedBtn').addEventListener('click', e => {
    onlyObtained = !onlyObtained;
    e.target.classList.toggle('on', onlyObtained);
    render();
  });
  document.getElementById('hideCollectedBtn').addEventListener('click', e => {
    hideCollected = !hideCollected;
    e.target.classList.toggle('on', hideCollected);
    render();
  });
  document.getElementById('onlyLogicBtn').addEventListener('click', e => {
    onlyLogic = !onlyLogic;
    e.target.classList.toggle('on', onlyLogic);
    render();
  });
  document.getElementById('itemSearch').addEventListener('input', render);
  document.getElementById('checkSearch').addEventListener('input', render);

  function esc(str) {
    return String(str).replace(/[&<>"']/g, s => ({
      '&':'&amp;','<':'&lt;','>':'&gt;','"':'&quot;',"'":'&#39;'
    }[s]));
  }

  function renderItems() {
    const container = document.getElementById('itemsContainer');
    if (!state || !state.items || !state.items.saveLoaded) {
      container.innerHTML = '<div class="empty">Cargá una partida en 2Ship2Harkinian para ver los items.</div>';
      return;
    }
    const q = document.getElementById('itemSearch').value.trim().toLowerCase();
    let html = '';
    for (const g of state.items.groups) {
      const filtered = g.items.filter(it => {
        if (onlyObtained && !it.obtained) return false;
        if (q && !it.name.toLowerCase().includes(q)) return false;
        return true;
      });
      if (!filtered.length) continue;
      const got = g.items.filter(i => i.obtained).length;
      html += `<div class="group"><div class="group-title"><span>${esc(g.name)}</span><span>${got}/${g.items.length}</span></div><div class="items-grid">`;
      for (const it of filtered) {
        html += `<div class="item-chip ${it.obtained ? 'obtained' : ''}">${esc(it.name)}</div>`;
      }
      html += '</div></div>';
    }
    container.innerHTML = html || '<div class="empty">No hay items que coincidan con el filtro.</div>';
  }

  function renderChecks() {
    const container = document.getElementById('checksContainer');
    const summary = document.getElementById('checksSummary');
    const fill = document.getElementById('checksFill');
    if (!state || !state.checks || !state.checks.randoActive) {
      summary.textContent = '0 / 0';
      fill.style.width = '0%';
      container.innerHTML = '<div class="empty">Cargá una partida Randomizer para ver los checks.</div>';
      return;
    }
    const c = state.checks;
    summary.textContent = `${c.obtainedChecks} / ${c.totalChecks}`;
    fill.style.width = c.totalChecks ? `${(c.obtainedChecks / c.totalChecks) * 100}%` : '0%';

    const q = document.getElementById('checkSearch').value.trim().toLowerCase();
    let html = '';
    for (const sc of c.scenes) {
      const sceneMatches = sc.name.toLowerCase().includes(q);
      const checks = sc.checks.filter(ch => {
        if (hideCollected && (ch.obtained || ch.skipped)) return false;
        if (onlyLogic && !ch.inLogic) return false;
        if (q && !sceneMatches && !ch.name.toLowerCase().includes(q)) return false;
        return true;
      });
      if (!checks.length) continue;

      const isCurrent = sc.id === c.currentSceneId;
      const isCollapsed = collapsedScenes.has(sc.id);
      const complete = sc.obtained === sc.total;
      html += `<div class="scene ${isCurrent ? 'current' : ''}">
        <button class="scene-header" onclick="toggleScene(${sc.id})">
          <span>${isCurrent ? '📍 ' : ''}${esc(sc.name)}</span>
          <span class="scene-count ${complete ? 'complete' : ''}">${sc.obtained}/${sc.total}</span>
        </button>`;
      if (!isCollapsed) {
        html += '<div class="check-list">';
        for (const ch of checks) {
          let cls = '';
          let badge = 'En lógica';
          if (ch.obtained) { cls = 'obtained'; badge = 'Obtenido'; }
          else if (ch.skipped) { cls = 'skipped'; badge = 'Saltado'; }
          else if (!ch.inLogic) { cls = 'out-of-logic'; badge = 'Fuera de lógica'; }
          html += `<div class="check-row ${cls}"><span>${esc(ch.name)}</span><span class="badge">${badge}</span></div>`;
        }
        html += '</div>';
      }
      html += '</div>';
    }
    container.innerHTML = html || '<div class="empty">No hay checks pendientes con este filtro.</div>';
  }

  window.toggleScene = function(id) {
    if (collapsedScenes.has(id)) collapsedScenes.delete(id);
    else collapsedScenes.add(id);
    renderChecks();
  };

  function render() {
    renderItems();
    renderChecks();
  }

  async function poll() {
    try {
      const res = await fetch('/api/trackers', { cache: 'no-store' });
      if (!res.ok) throw new Error('HTTP ' + res.status);
      state = await res.json();
      document.getElementById('dot').classList.remove('offline');
      document.getElementById('statusText').textContent = 'En vivo';
      render();
    } catch (e) {
      document.getElementById('dot').classList.add('offline');
      document.getElementById('statusText').textContent = 'Sin conexión';
    }
  }

  poll();
  setInterval(poll, 1500);
</script>
</body>
</html>)HTML";

void CloseSocket(SocketType sock) {
    if (sock == kInvalidSocket) {
        return;
    }
#ifdef _WIN32
    closesocket(sock);
#else
    close(sock);
#endif
}

void SendResponse(SocketType client, const char* status, const char* contentType, const std::string& body) {
    std::string header = "HTTP/1.1 " + std::string(status) +
                         "\r\nContent-Type: " + std::string(contentType) +
                         "\r\nAccess-Control-Allow-Origin: *"
                         "\r\nCache-Control: no-store"
                         "\r\nConnection: close"
                         "\r\nContent-Length: " +
                         std::to_string(body.size()) + "\r\n\r\n";

    std::string full = header + body;
    size_t totalSent = 0;
    while (totalSent < full.size()) {
        int sent = send(client, full.data() + totalSent, static_cast<int>(full.size() - totalSent), 0);
        if (sent <= 0) {
            break;
        }
        totalSent += static_cast<size_t>(sent);
    }
}

void ServerLoop(uint16_t port) {
#ifdef _WIN32
    WSADATA wsaData;
    if (WSAStartup(MAKEWORD(2, 2), &wsaData) != 0) {
        sRunning = false;
        return;
    }
#endif

    sListenSocket = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    if (sListenSocket == kInvalidSocket) {
        sRunning = false;
#ifdef _WIN32
        WSACleanup();
#endif
        return;
    }

    int opt = 1;
    setsockopt(sListenSocket, SOL_SOCKET, SO_REUSEADDR, reinterpret_cast<const char*>(&opt), sizeof(opt));

    sockaddr_in addr{};
    addr.sin_family = AF_INET;
    addr.sin_addr.s_addr = INADDR_ANY;
    addr.sin_port = htons(port);

    if (bind(sListenSocket, reinterpret_cast<sockaddr*>(&addr), sizeof(addr)) != 0 ||
        listen(sListenSocket, 8) != 0) {
        CloseSocket(sListenSocket);
        sListenSocket = kInvalidSocket;
        sRunning = false;
#ifdef _WIN32
        WSACleanup();
#endif
        return;
    }

    while (sRunning) {
        sockaddr_in clientAddr{};
        SockLenType clientLen = sizeof(clientAddr);
        SocketType client = accept(sListenSocket, reinterpret_cast<sockaddr*>(&clientAddr), &clientLen);
        if (client == kInvalidSocket) {
            if (!sRunning) {
                break;
            }
            continue;
        }

        char buf[1024]{};
        int received = recv(client, buf, sizeof(buf) - 1, 0);
        if (received > 0) {
            std::string req(buf, received);
            if (req.rfind("GET /api/trackers", 0) == 0) {
                std::string payload;
                {
                    std::lock_guard<std::mutex> lock(sStateMutex);
                    payload = sCachedJson;
                }
                SendResponse(client, "200 OK", "application/json; charset=utf-8", payload);
            } else if (req.rfind("GET /", 0) == 0) {
                SendResponse(client, "200 OK", "text/html; charset=utf-8", kIndexHtml);
            } else {
                SendResponse(client, "404 Not Found", "text/plain", "Not Found");
            }
        }
        CloseSocket(client);
    }

    CloseSocket(sListenSocket);
    sListenSocket = kInvalidSocket;
#ifdef _WIN32
    WSACleanup();
#endif
}

} // namespace

void Start(uint16_t port) {
    if (sRunning.exchange(true)) {
        return;
    }
    sServerThread = std::thread(ServerLoop, port);
}

void Stop() {
    if (!sRunning.exchange(false)) {
        return;
    }
    CloseSocket(sListenSocket);
    sListenSocket = kInvalidSocket;
    if (sServerThread.joinable()) {
        sServerThread.join();
    }
}

void Update() {
    if (!sRunning) {
        return;
    }
    auto now = std::chrono::steady_clock::now();
    if (now - sLastUpdate < std::chrono::milliseconds(500)) {
        return;
    }
    sLastUpdate = now;

    nlohmann::json payload;
    payload["items"] = GetItemTrackerStateJson();
    payload["checks"] = Rando::CheckTracker::GetCheckTrackerStateJson();

    std::string serialized = payload.dump();
    std::lock_guard<std::mutex> lock(sStateMutex);
    sCachedJson = std::move(serialized);
}

} // namespace TrackerHttpServer
