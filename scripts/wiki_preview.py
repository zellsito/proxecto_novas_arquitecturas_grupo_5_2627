#!/usr/bin/env python3
import http.server
import json
import mimetypes
import os
import sys
import urllib.parse

WIKI_DIR = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else os.environ.get("WIKI_DIR", "/wiki"))
PORT = int(sys.argv[2] if len(sys.argv) > 2 else os.environ.get("PORT", "8080"))
HOST = os.environ.get("HOST", "0.0.0.0")
WIKI_URL_PREFIX = os.environ.get(
    "WIKI_URL_PREFIX",
    "https://github.com/zellsito/proxecto_novas_arquitecturas_grupo_5_2627/wiki/",
)

HTML_TEMPLATE = """<!doctype html>
<html lang="es" data-theme="dark">
<head>
  <meta charset="utf-8" />
  <meta name="viewport" content="width=device-width, initial-scale=1" />
  <title>BunkerOS Wiki Preview — __TITLE__</title>
  <link id="md-css" rel="stylesheet" href="https://cdnjs.cloudflare.com/ajax/libs/github-markdown-css/5.6.1/github-markdown-dark.min.css" />
  <script src="https://cdn.jsdelivr.net/npm/marked/marked.min.js"></script>
  <style>
    :root {
      --bg: #0d1117;
      --bg-subtle: #161b22;
      --border: #30363d;
      --fg: #e6edf3;
      --fg-muted: #8b949e;
      --accent: #58a6ff;
      --badge-bg: rgba(56, 139, 253, 0.15);
      --badge-border: rgba(56, 139, 253, 0.4);
    }
    html[data-theme="light"] {
      --bg: #ffffff;
      --bg-subtle: #f6f8fa;
      --border: #d0d7de;
      --fg: #1f2328;
      --fg-muted: #57606a;
      --accent: #0969da;
      --badge-bg: #ddf4ff;
      --badge-border: rgba(84, 174, 255, 0.4);
    }
    body { margin: 0; font-family: -apple-system, BlinkMacSystemFont, "Segoe UI", Helvetica, Arial, sans-serif; background: var(--bg); color: var(--fg); }
    .topbar { background: var(--bg-subtle); border-bottom: 1px solid var(--border); padding: 12px 24px; display: flex; align-items: center; justify-content: space-between; gap: 12px; }
    .topbar a { color: var(--accent); text-decoration: none; font-weight: 600; }
    .topbar-right { display: flex; align-items: center; gap: 10px; }
    .badge { background: var(--badge-bg); color: var(--accent); border: 1px solid var(--badge-border); border-radius: 999px; padding: 3px 10px; font-size: 12px; }
    .btn { background: var(--bg); color: var(--fg); border: 1px solid var(--border); border-radius: 6px; padding: 4px 10px; font-size: 12px; cursor: pointer; }
    .btn:hover { border-color: var(--accent); }
    .layout { max-width: 1280px; margin: 24px auto; padding: 0 24px; display: grid; grid-template-columns: minmax(0, 1fr) 296px; gap: 24px; align-items: start; }
    .main-col { min-width: 0; }
    .markdown-body { background: transparent !important; }
    .sidebar { border: 1px solid var(--border); border-radius: 6px; padding: 16px; background: var(--bg-subtle); font-size: 14px; }
    .sidebar .markdown-body { font-size: 14px; }
    .sidebar .markdown-body h3 { margin-top: 12px; margin-bottom: 8px; font-size: 15px; }
    .sidebar .markdown-body ul { padding-left: 1.2em; }
    .footer-box { margin-top: 32px; padding-top: 16px; border-top: 1px solid var(--border); font-size: 13px; color: var(--fg-muted); }
    .markdown-body img { max-width: 100%; height: auto; }
    @media (max-width: 900px) { .layout { grid-template-columns: 1fr; } }
  </style>
</head>
<body>
  <div class="topbar">
    <div><a href="/Home">🛡️ BunkerOS Wiki</a> / <span>__TITLE__</span></div>
    <div class="topbar-right">
      <span class="badge">Live-reload activo (Ctrl+S)</span>
      <button id="theme-toggle" class="btn" type="button">☀️ Claro</button>
    </div>
  </div>
  <div class="layout">
    <main class="main-col">
      <article id="content" class="markdown-body"></article>
      <div id="footer" class="footer-box markdown-body"></div>
    </main>
    <aside class="sidebar">
      <div id="sidebar" class="markdown-body"></div>
    </aside>
  </div>
  <script>
    const DATA = __DATA_JSON__;
    const WIKI_PREFIX = __WIKI_PREFIX_JSON__;
    const CSS_DARK = "https://cdnjs.cloudflare.com/ajax/libs/github-markdown-css/5.6.1/github-markdown-dark.min.css";
    const CSS_LIGHT = "https://cdnjs.cloudflare.com/ajax/libs/github-markdown-css/5.6.1/github-markdown-light.min.css";

    function applyTheme(theme) {
      document.documentElement.setAttribute('data-theme', theme);
      document.getElementById('md-css').href = theme === 'dark' ? CSS_DARK : CSS_LIGHT;
      document.getElementById('theme-toggle').textContent = theme === 'dark' ? '☀️ Claro' : '🌙 Oscuro';
      localStorage.setItem('wiki_preview_theme', theme);
    }

    const savedTheme = localStorage.getItem('wiki_preview_theme') || 'dark';
    applyTheme(savedTheme);
    document.getElementById('theme-toggle').addEventListener('click', () => {
      const cur = document.documentElement.getAttribute('data-theme');
      applyTheme(cur === 'dark' ? 'light' : 'dark');
    });

    marked.setOptions({ gfm: true, breaks: false });

    function fixLinks(container) {
      container.querySelectorAll('a[href]').forEach(a => {
        const href = a.getAttribute('href');
        if (!href) return;
        if (href.startsWith(WIKI_PREFIX)) {
          a.setAttribute('href', '/' + href.slice(WIKI_PREFIX.length));
        } else if (!href.startsWith('http://') && !href.startsWith('https://') && !href.startsWith('#') && !href.startsWith('/')) {
          a.setAttribute('href', '/' + href);
        }
      });
    }

    document.getElementById('content').innerHTML = marked.parse(DATA.page);
    document.getElementById('sidebar').innerHTML = marked.parse(DATA.sidebar);
    document.getElementById('footer').innerHTML = marked.parse(DATA.footer);
    fixLinks(document.getElementById('content'));
    fixLinks(document.getElementById('sidebar'));
    fixLinks(document.getElementById('footer'));

    let lastMtime = null;
    setInterval(async () => {
      try {
        const res = await fetch('/__mtime', { cache: 'no-store' });
        if (!res.ok) return;
        const mtime = await res.text();
        if (lastMtime === null) {
          lastMtime = mtime;
        } else if (mtime !== lastMtime) {
          location.reload();
        }
      } catch (_) {}
    }, 1000);
  </script>
</body>
</html>
"""


def get_wiki_mtime():
    latest = 0.0
    for root, _, files in os.walk(WIKI_DIR):
        if ".git" in root.split(os.sep):
            continue
        for name in files:
            if name.endswith(".md"):
                try:
                    m = os.path.getmtime(os.path.join(root, name))
                    if m > latest:
                        latest = m
                except OSError:
                    pass
    return f"{latest:.6f}"


class WikiHandler(http.server.BaseHTTPRequestHandler):
    def log_message(self, format, *args):
        pass

    def _read_text(self, filename):
        path = os.path.join(WIKI_DIR, filename)
        if os.path.isfile(path):
            with open(path, "r", encoding="utf-8") as f:
                return f.read()
        return ""

    def do_GET(self):
        parsed = urllib.parse.urlparse(self.path)
        if parsed.path == "/__mtime":
            body = get_wiki_mtime().encode("utf-8")
            self.send_response(200)
            self.send_header("Content-Type", "text/plain; charset=utf-8")
            self.send_header("Cache-Control", "no-store")
            self.send_header("Content-Length", str(len(body)))
            self.end_headers()
            self.wfile.write(body)
            return

        req_path = urllib.parse.unquote(parsed.path).lstrip("/")
        if not req_path:
            req_path = "Home"

        asset_path = os.path.abspath(os.path.join(WIKI_DIR, req_path))
        if asset_path.startswith(WIKI_DIR) and os.path.isfile(asset_path) and not asset_path.endswith(".md"):
            ctype, _ = mimetypes.guess_type(asset_path)
            with open(asset_path, "rb") as f:
                data = f.read()
            self.send_response(200)
            self.send_header("Content-Type", ctype or "application/octet-stream")
            self.send_header("Content-Length", str(len(data)))
            self.end_headers()
            self.wfile.write(data)
            return

        page_name = req_path[:-3] if req_path.endswith(".md") else req_path
        md_file = os.path.abspath(os.path.join(WIKI_DIR, page_name + ".md"))
        if not md_file.startswith(WIKI_DIR) or not os.path.isfile(md_file):
            self.send_response(404)
            self.send_header("Content-Type", "text/plain; charset=utf-8")
            self.end_headers()
            self.wfile.write(f"Página no encontrada: {page_name}.md".encode("utf-8"))
            return

        with open(md_file, "r", encoding="utf-8") as f:
            page_md = f.read()

        payload = {
            "page": page_md,
            "sidebar": self._read_text("_Sidebar.md"),
            "footer": self._read_text("_Footer.md"),
        }
        html = (
            HTML_TEMPLATE
            .replace("__TITLE__", page_name)
            .replace("__DATA_JSON__", json.dumps(payload, ensure_ascii=False))
            .replace("__WIKI_PREFIX_JSON__", json.dumps(WIKI_URL_PREFIX))
        )
        encoded = html.encode("utf-8")
        self.send_response(200)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.send_header("Content-Length", str(len(encoded)))
        self.end_headers()
        self.wfile.write(encoded)


if __name__ == "__main__":
    http.server.ThreadingHTTPServer.allow_reuse_address = True
    server = http.server.ThreadingHTTPServer((HOST, PORT), WikiHandler)
    print(f"Wiki preview serving {WIKI_DIR} at http://{HOST}:{PORT}/Home", flush=True)
    server.serve_forever()
