/* InTend /m debug page (zero framework, works in any modern browser). */
(function () {
  'use strict';

  var token = '';
  var currentSessionId = '';
  var currentMessages = [];
  var liveState = null; // { messageId, text, reasoning, actions }
  var eventsAbort = null;
  var pollTimer = null;

  function $(id) { return document.getElementById(id); }

  function loadToken() {
    var fromUrl = new URLSearchParams(location.search).get('t') || '';
    if (fromUrl) {
      token = fromUrl;
      try { localStorage.setItem('intend.token', token); } catch (e) {}
    } else {
      try { token = localStorage.getItem('intend.token') || ''; } catch (e) { token = ''; }
    }
    $('token').value = token;
  }

  function headers(extra) {
    var h = Object.assign({}, extra || {});
    if (token) h['Authorization'] = 'Bearer ' + token;
    return h;
  }

  function api(path, opts) {
    opts = opts || {};
    opts.headers = headers(opts.headers);
    return fetch(path, opts).then(function (resp) {
      return resp.text().then(function (text) {
        var data = null;
        try { data = JSON.parse(text); } catch (e) {}
        if (!resp.ok) {
          var msg = data && data.error ? data.error : ('HTTP ' + resp.status);
          var err = new Error(msg);
          err.status = resp.status;
          err.code = data && data.code;
          err.data = data;
          throw err;
        }
        return data;
      });
    });
  }

  function show(el, value) {
    $(el).textContent = typeof value === 'string' ? value : JSON.stringify(value, null, 2);
  }

  function randomId() {
    var bytes = new Uint8Array(8);
    crypto.getRandomValues(bytes);
    var out = '';
    for (var i = 0; i < bytes.length; i++) out += bytes[i].toString(16).padStart(2, '0');
    return out;
  }

  function fmtSize(n) {
    if (n < 1024) return n + ' B';
    if (n < 1048576) return (n / 1024).toFixed(1) + ' KB';
    if (n < 1073741824) return (n / 1048576).toFixed(1) + ' MB';
    return (n / 1073741824).toFixed(2) + ' GB';
  }

  // ---- messages ---------------------------------------------------------

  function renderMessages() {
    var box = $('messages');
    box.innerHTML = '';
    currentMessages.forEach(function (m) { box.appendChild(bubbleFor(m, false)); });
    if (liveState) {
      box.appendChild(liveBubble());
    }
    box.scrollTop = box.scrollHeight;
  }

  function bubbleFor(m, isLive) {
    var div = document.createElement('div');
    var isSystem = m.via === 'system';
    div.className = 'bubble ' + (isSystem ? 'system' : (m.sender === 'peer' ? 'peer' : 'me'));
    var text = document.createElement('span');
    text.textContent = m.text || '';
    if (isLive) text.className = 'live';
    div.appendChild(text);
    if (m.via === 'courier') {
      var tag = document.createElement('span');
      tag.className = 'meta';
      tag.textContent = '信使';
      div.appendChild(tag);
    }
    if (m.reasoning) {
      var r = document.createElement('details');
      r.className = 'meta';
      var s = document.createElement('summary');
      s.textContent = '思维链';
      r.appendChild(s);
      var rt = document.createElement('span');
      rt.textContent = m.reasoning;
      r.appendChild(rt);
      div.appendChild(r);
    }
    (m.actions || []).forEach(function (a) {
      var line = document.createElement('span');
      line.className = 'meta';
      line.textContent = (a.ok === false ? '✗ ' : '✓ ') + (a.op || '') + ' ' + (a.path || '') +
        (a.error ? ' — ' + a.error : '');
      div.appendChild(line);
    });
    (m.transfers || []).forEach(function (t) {
      var line = document.createElement('span');
      line.className = 'meta';
      line.textContent = (t.direction === 'out' ? '已发送 ' : '已接收 ') + t.name +
        ' (' + fmtSize(t.size || 0) + ') ' + (t.status || '');
      div.appendChild(line);
    });
    (m.tickets || []).forEach(function (t) {
      var card = document.createElement('span');
      card.className = 'filecard';
      card.textContent = '📎 ' + t.name + ' (' + fmtSize(t.size || 0) + ')';
      card.onclick = function () { downloadTicket(t.id, t.name); };
      div.appendChild(card);
    });
    if (m.at) {
      var at = document.createElement('span');
      at.className = 'meta';
      at.textContent = m.at;
      div.appendChild(at);
    }
    return div;
  }

  function liveBubble() {
    var div = document.createElement('div');
    div.className = 'bubble me';
    var text = document.createElement('span');
    text.className = 'live';
    text.textContent = (liveState.text || '') || '对方信使正在生成…';
    div.appendChild(text);
    var tag = document.createElement('span');
    tag.className = 'meta';
    tag.textContent = '对方信使 · 生成中';
    div.appendChild(tag);
    (liveState.actions || []).forEach(function (a) {
      var line = document.createElement('span');
      line.className = 'meta';
      line.textContent = (a.ok === false ? '✗ ' : '✓ ') + (a.op || '') + ' ' + (a.path || '');
      div.appendChild(line);
    });
    return div;
  }

  function appendMessage(m) {
    if (currentMessages.some(function (x) { return x.id === m.id; })) return;
    currentMessages.push(m);
    renderMessages();
  }

  function loadSession(id) {
    currentSessionId = id || '';
    currentMessages = [];
    liveState = null;
    haltEvents();
    renderMessages();
    if (!id) return;
    api('/session?id=' + encodeURIComponent(id) + '&after=0').then(function (data) {
      currentMessages = data.messages || [];
      renderMessages();
      startEvents(id);
      startPolling(id);
    }).catch(function (err) { show('eventLog', '加载会话失败：' + err.message); });
  }

  function startPolling(id) {
    clearInterval(pollTimer);
    pollTimer = setInterval(function () {
      if (document.hidden || currentSessionId !== id) return;
      api('/session?id=' + encodeURIComponent(id) + '&after=' + currentMessages.length)
        .then(function (data) {
          var fresh = data.messages || [];
          if (!fresh.length) return;
          fresh.forEach(function (m) {
            if (!currentMessages.some(function (x) { return x.id === m.id; })) currentMessages.push(m);
          });
          renderMessages();
        }).catch(function () {});
    }, 3000);
  }

  function haltEvents() {
    if (eventsAbort) { try { eventsAbort.abort(); } catch (e) {} eventsAbort = null; }
    if (pollTimer) { clearInterval(pollTimer); pollTimer = null; }
  }

  function startEvents(sessionId) {
    if (eventsAbort) { try { eventsAbort.abort(); } catch (e) {} }
    eventsAbort = new AbortController();
    var controller = eventsAbort;
    var log = $('eventLog');
    log.textContent = '';
    fetch('/events?sessionId=' + encodeURIComponent(sessionId), {
      headers: headers(),
      signal: controller.signal
    }).then(function (resp) {
      if (!resp.ok || !resp.body) throw new Error('events HTTP ' + resp.status);
      var reader = resp.body.getReader();
      var decoder = new TextDecoder('utf-8');
      var buffer = '';
      function pump() {
        return reader.read().then(function (res) {
          if (res.done) return;
          buffer += decoder.decode(res.value, { stream: true });
          var idx;
          while ((idx = buffer.indexOf('\n')) >= 0) {
            var line = buffer.slice(0, idx).trim();
            buffer = buffer.slice(idx + 1);
            if (!line) continue;
            try { handleEvent(JSON.parse(line)); } catch (e) {}
          }
          return pump();
        });
      }
      return pump();
    }).catch(function (err) {
      if (err && err.name === 'AbortError') return;
      log.textContent += '流中断：' + err.message + '\n';
    });
  }

  function handleEvent(ev) {
    var log = $('eventLog');
    if (!ev || !ev.type) return;
    if (ev.type === 'sessionId') { log.textContent += 'sessionId: ' + ev.content + '\n'; return; }
    if (ev.type === 'live' && ev.content) {
      liveState = ev.content;
      renderMessages();
      return;
    }
    if (ev.type === 'message' && ev.content) {
      liveState = null;
      appendMessage(ev.content);
      return;
    }
    if (ev.type === 'error') {
      log.textContent += 'error: ' + ev.content + '\n';
      return;
    }
    if (ev.type === 'done') {
      liveState = null;
      renderMessages();
      log.textContent += 'done\n';
      // Refresh once to be sure no final message was missed.
      if (currentSessionId) loadSessionQuiet(currentSessionId);
      return;
    }
  }

  function loadSessionQuiet(id) {
    api('/session?id=' + encodeURIComponent(id) + '&after=0').then(function (data) {
      if (currentSessionId !== id) return;
      currentMessages = data.messages || [];
      renderMessages();
    }).catch(function () {});
  }

  // ---- sessions ---------------------------------------------------------

  function refreshSessions(selectId) {
    return api('/sessions').then(function (data) {
      var select = $('sessionSelect');
      var current = selectId || currentSessionId;
      select.innerHTML = '';
      var placeholder = document.createElement('option');
      placeholder.value = '';
      placeholder.textContent = '（新建会话）';
      select.appendChild(placeholder);
      (data.sessions || []).forEach(function (s) {
        var opt = document.createElement('option');
        opt.value = s.id;
        var name = s.peerName || '我的手机';
        var preview = s.lastText ? ' — ' + s.lastText.slice(0, 24) : '';
        opt.textContent = name + ' · ' + s.messageCount + ' 条' + (s.unreadCount ? ' · 未读 ' + s.unreadCount : '') + preview;
        select.appendChild(opt);
      });
      select.value = current || '';
    }).catch(function (err) { show('eventLog', '会话列表失败：' + err.message); });
  }

  function sendMessage() {
    var text = $('msgText').value.trim();
    if (!text) return;
    var body = { text: text, msgId: randomId() };
    if (currentSessionId) body.sessionId = currentSessionId;
    $('msgText').value = '';
    api('/messages', {
      method: 'POST',
      headers: { 'Content-Type': 'application/json' },
      body: JSON.stringify(body)
    }).then(function (data) {
      currentSessionId = data.sessionId;
      refreshSessions(data.sessionId);
      appendMessage({
        id: data.messageId, sender: 'peer', via: 'human', text: text,
        at: new Date().toISOString(), status: 'delivered'
      });
      if (data.courier) {
        startEvents(data.sessionId);
        startPolling(data.sessionId);
      }
    }).catch(function (err) { show('eventLog', '发送失败：' + err.message); });
  }

  // ---- file download ----------------------------------------------------

  function downloadWithHeaders(path, name) {
    return fetch(path, { headers: headers() }).then(function (resp) {
      if (!resp.ok) {
        return resp.text().then(function (t) {
          var d = null; try { d = JSON.parse(t); } catch (e) {}
          throw new Error((d && d.error) || ('HTTP ' + resp.status));
        });
      }
      return resp.blob().then(function (blob) {
        var url = URL.createObjectURL(blob);
        var a = document.createElement('a');
        a.href = url;
        a.download = name || 'download.bin';
        document.body.appendChild(a);
        a.click();
        a.remove();
        setTimeout(function () { URL.revokeObjectURL(url); }, 5000);
        return blob.size;
      });
    });
  }

  function downloadTicket(id, name) {
    show('downloadOut', '下载票据 ' + id + ' …');
    downloadWithHeaders('/files/' + encodeURIComponent(id), name).then(function (size) {
      show('downloadOut', '完成：' + name + '（' + fmtSize(size) + '）');
    }).catch(function (err) { show('downloadOut', '票据下载失败：' + err.message); });
  }

  function queryMeta() {
    var path = $('downloadPath').value.trim();
    if (!path) return;
    api('/download?path=' + encodeURIComponent(path) + '&meta=1').then(function (data) {
      show('downloadOut', data);
    }).catch(function (err) { show('downloadOut', '查询失败：' + err.message); });
  }

  function downloadDirect() {
    var path = $('downloadPath').value.trim();
    if (!path) return;
    show('downloadOut', '下载中…');
    var name = path.split(/[\\/]/).pop() || 'file.bin';
    downloadWithHeaders('/download?path=' + encodeURIComponent(path), name).then(function (size) {
      show('downloadOut', '完成：' + name + '（' + fmtSize(size) + '）');
    }).catch(function (err) { show('downloadOut', '下载失败：' + err.message); });
  }

  // ---- upload (windowed) ------------------------------------------------

  var PART_MIN = 4 * 1024 * 1024;
  var PART_CONCURRENCY = 4;
  var PART_TRIES = 3;
  var PART_ROUNDS = 3;

  function uploadFile(file) {
    var out = $('uploadOut');
    var progress = $('uploadProgress');
    var sid = randomId() + randomId();
    var total = file.size;
    var sentBytes = 0;
    var done = false;
    progress.max = 100;
    progress.value = 0;
    out.textContent = '探测上传能力…';

    function windowCount() {
      var windows = [];
      for (var offset = 0; offset < total; offset += PART_MIN) {
        windows.push({ offset: offset, size: Math.min(PART_MIN, total - offset) });
      }
      return windows;
    }

    function sendWindow(w) {
      var attempt = 0;
      function once() {
        attempt++;
        var blob = file.slice(w.offset, w.offset + w.size);
        var h = headers({
          'Content-Type': 'application/octet-stream',
          'X-Intend-Filename': encodeURIComponent(file.name)
        });
        if (currentSessionId) h['X-Session-Id'] = currentSessionId;
        return fetch('/upload?sid=' + encodeURIComponent(sid) +
                     '&offset=' + w.offset + '&size=' + total, {
          method: 'POST', headers: h, body: blob
        }).then(function (resp) {
          return resp.json().then(function (data) {
            if (!resp.ok) {
              var err = new Error(data.error || ('HTTP ' + resp.status));
              err.status = resp.status;
              throw err;
            }
            return data;
          });
        }).catch(function (err) {
          if (attempt < PART_TRIES && !(err.status >= 400 && err.status < 500)) return once();
          throw err;
        });
      }
      return once().then(function (data) {
        sentBytes += w.size;
        progress.value = total > 0 ? Math.min(100, Math.round(sentBytes * 100 / total)) : 100;
        return data;
      });
    }

    function runWindows(windows) {
      var index = 0;
      var last = null;
      var failed = null;
      function worker() {
        if (failed) return Promise.resolve();
        if (index >= windows.length) return Promise.resolve();
        var w = windows[index++];
        return sendWindow(w).then(function (data) {
          last = data;
          if (data.done) done = true;
          return worker();
        }).catch(function (err) {
          failed = err;
        });
      }
      var workers = [];
      for (var i = 0; i < Math.min(PART_CONCURRENCY, windows.length); i++) workers.push(worker());
      return Promise.all(workers).then(function () {
        if (failed) throw failed;
        return last;
      });
    }

    api('/upload').then(function (probe) {
      if (!probe.parts) throw new Error('服务端不支持分窗上传');
      return runWindows(windowCount());
    }).then(function (last) {
      if (last && last.done) return last;
      // Repair rounds: ask the server what is missing and resend only that.
      var round = 0;
      function repair() {
        return api('/upload?sid=' + encodeURIComponent(sid)).then(function (status) {
          if (status.done) return status;
          var missing = status.missing || [];
          if (!missing.length) return status;
          round++;
          if (round > PART_ROUNDS) throw new Error('缺段修复超过轮数上限');
          var wins = [];
          missing.forEach(function (g) {
            var lo = g[0], hi = g[1];
            for (var o = lo; o < hi; o += PART_MIN) {
              wins.push({ offset: o, size: Math.min(PART_MIN, hi - o) });
            }
          });
          return runWindows(wins).then(function () { return repair(); });
        });
      }
      return repair();
    }).then(function (finalStatus) {
      if (!finalStatus || !finalStatus.done) {
        show('uploadOut', '未完成：' + JSON.stringify(finalStatus));
        return;
      }
      progress.value = 100;
      show('uploadOut', '已存到电脑：' + (finalStatus.path || finalStatus.name || '?'));
      if (currentSessionId) loadSessionQuiet(currentSessionId);
    }).catch(function (err) {
      show('uploadOut', '上传失败：' + err.message);
    });
  }

  // ---- relay requests ---------------------------------------------------

  function refreshPeers() {
    return api('/peers').then(function (data) {
      var select = $('peerSelect');
      select.innerHTML = '';
      (data.peers || []).forEach(function (p) {
        var opt = document.createElement('option');
        opt.value = p.deviceId || p.name;
        opt.textContent = (p.name || p.deviceId) + (p.deviceId ? ' (' + p.deviceId + ')' : '');
        select.appendChild(opt);
      });
      if (!(data.peers || []).length) {
        var opt = document.createElement('option');
        opt.value = '';
        opt.textContent = '（没有已信任的 PC）';
        select.appendChild(opt);
      }
    }).catch(function (err) { show('requestOut', '获取已信任 PC 失败：' + err.message); });
  }

  function sendRelayRequest() {
    var peer = $('peerSelect').value;
    var text = $('requestText').value.trim();
    if (!peer || !text) return;
    var out = $('requestOut');
    out.textContent = '';
    fetch('/requests', {
      method: 'POST',
      headers: headers({ 'Content-Type': 'application/json' }),
      body: JSON.stringify({ peer: peer, text: text })
    }).then(function (resp) {
      if (!resp.ok) {
        return resp.text().then(function (t) {
          var d = null; try { d = JSON.parse(t); } catch (e) {}
          throw new Error((d && d.error) || ('HTTP ' + resp.status));
        });
      }
      var reader = resp.body.getReader();
      var decoder = new TextDecoder('utf-8');
      var buffer = '';
      function pump() {
        return reader.read().then(function (res) {
          if (res.done) return;
          buffer += decoder.decode(res.value, { stream: true });
          var idx;
          while ((idx = buffer.indexOf('\n')) >= 0) {
            var line = buffer.slice(0, idx).trim();
            buffer = buffer.slice(idx + 1);
            if (!line) continue;
            try {
              var ev = JSON.parse(line);
              if (ev.type === 'status') out.textContent += '状态：' + ev.content + '\n';
              else if (ev.type === 'result') {
                out.textContent += '结果：' + (ev.content.ok ? '成功' : '失败') + '\n' +
                  (ev.content.summary || '') + (ev.content.error ? '\n错误：' + ev.content.error : '') + '\n';
              } else if (ev.type === 'error') out.textContent += '错误：' + ev.content + '\n';
              else if (ev.type === 'done') out.textContent += '（结束）\n';
            } catch (e) {}
          }
          return pump();
        });
      }
      return pump();
    }).catch(function (err) { out.textContent += '请求失败：' + err.message + '\n'; });
  }

  // ---- wiring -----------------------------------------------------------

  function updateNet(text) { $('net').textContent = text; }

  function doPing() {
    token = $('token').value.trim();
    try { localStorage.setItem('intend.token', token); } catch (e) {}
    api('/ping').then(function (data) {
      show('pingOut', data);
      updateNet((data.name || 'PC') + ' · ' + (data.awayEnabled ? '离开一下开' : '离开一下关') +
        (data.apiConfigured ? '' : ' · 未配 API') + ' · 端口 ' + data.port);
      refreshSessions();
      refreshPeers();
    }).catch(function (err) {
      updateNet('连接失败');
      show('pingOut', '连接失败：' + err.message + (err.status ? '（HTTP ' + err.status + '）' : ''));
    });
  }

  document.addEventListener('DOMContentLoaded', function () {
    loadToken();
    $('saveToken').onclick = function () {
      token = $('token').value.trim();
      try { localStorage.setItem('intend.token', token); } catch (e) {}
      doPing();
    };
    $('ping').onclick = doPing;
    $('refreshSessions').onclick = function () { refreshSessions(); };
    $('newSession').onclick = function () {
      loadSession('');
      refreshSessions('');
    };
    $('sessionSelect').onchange = function () { loadSession(this.value); };
    $('sendMsg').onclick = sendMessage;
    $('msgText').addEventListener('keydown', function (e) { if (e.key === 'Enter') sendMessage(); });
    $('doUpload').onclick = function () {
      var f = $('uploadFile').files[0];
      if (f) uploadFile(f);
    };
    $('metaBtn').onclick = queryMeta;
    $('downloadBtn').onclick = downloadDirect;
    $('refreshPeers').onclick = function () { refreshPeers(); };
    $('sendRequest').onclick = sendRelayRequest;
    if (token) doPing();
  });
})();
