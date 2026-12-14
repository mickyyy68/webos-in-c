'use strict';

const fs = require('fs');
const path = require('path');
const https = require('https');
const Service = require('webos-service');

const service = new Service('com.webosinc.launcher.service');

const TOKEN_PATH = '/var/lib/webosbrew/webosinc-tmdb.token';
const CACHE_DIR = '/var/lib/webosbrew/webosinc-cache';
const APP_CACHE_DIR = '/media/developer/apps/usr/palm/applications/com.webosinc.launcher/assets/cache';
const CATALOG_PATH = path.join(CACHE_DIR, 'catalog.json');
const CACHE_TTL_MS = 6 * 60 * 60 * 1000; // 6 hours
const ITEMS_PER_PROVIDER = 5;

const TMDB_PROVIDERS = [
  {
    key: 'netflix',
    label: 'Netflix',
    accent: '#d93829',
    query: '/3/discover/tv?with_networks=213&language=it-IT&sort_by=popularity.desc&vote_count.gte=400&page=1'
  },
  {
    key: 'prime',
    label: 'Prime Video',
    accent: '#3ca9d8',
    query: '/3/discover/tv?with_networks=1024&language=it-IT&sort_by=popularity.desc&vote_count.gte=300&page=1'
  },
  {
    key: 'disney',
    label: 'Disney+',
    accent: '#6f93ff',
    query: '/3/discover/tv?with_networks=2739&language=it-IT&sort_by=popularity.desc&vote_count.gte=300&page=1'
  },
  {
    key: 'mediaset',
    label: 'Mediaset Infinity',
    accent: '#7a88ff',
    query: '/3/discover/tv?with_watch_providers=359&watch_region=IT&language=it-IT&sort_by=popularity.desc&vote_count.gte=30&page=1'
  },
  {
    key: 'raiplay',
    label: 'RaiPlay',
    accent: '#4da6ff',
    query: '/3/discover/tv?with_watch_providers=222&watch_region=IT&language=it-IT&sort_by=popularity.desc&vote_count.gte=30&page=1'
  }
];

let refreshPromise = null;

function lunaCall(uri, params) {
  return new Promise((resolve) => {
    service.call(uri, params || {}, (res) => {
      resolve(res && res.payload ? res.payload : { returnValue: false, errorText: 'Empty response' });
    });
  });
}

function readTmdbToken() {
  try {
    const raw = fs.readFileSync(TOKEN_PATH, 'utf8').trim();
    return raw || null;
  } catch (_) {
    return null;
  }
}

function httpsGetBuffer(hostname, reqPath, headers, timeoutMs) {
  return new Promise((resolve, reject) => {
    const req = https.request({
      hostname: hostname,
      path: reqPath,
      method: 'GET',
      headers: headers || {}
    }, (res) => {
      if (res.statusCode >= 300 && res.statusCode < 400 && res.headers.location) {
        try {
          const next = new URL(res.headers.location);
          res.resume();
          resolve(httpsGetBuffer(next.hostname, next.pathname + next.search, headers, timeoutMs));
          return;
        } catch (err) {
          res.resume();
          reject(err);
          return;
        }
      }
      if (res.statusCode >= 400) {
        res.resume();
        reject(new Error('HTTP ' + res.statusCode + ' for ' + hostname + reqPath));
        return;
      }
      const chunks = [];
      res.on('data', (c) => chunks.push(c));
      res.on('end', () => resolve(Buffer.concat(chunks)));
    });
    req.setTimeout(timeoutMs || 8000, () => {
      req.destroy(new Error('Request timeout'));
    });
    req.on('error', reject);
    req.end();
  });
}

async function fetchTmdbJson(token, apiPath) {
  const isBearer = token.length > 40;
  const sep = apiPath.indexOf('?') >= 0 ? '&' : '?';
  const fullPath = isBearer ? apiPath : (apiPath + sep + 'api_key=' + encodeURIComponent(token));
  const headers = isBearer
    ? { Authorization: 'Bearer ' + token, Accept: 'application/json' }
    : { Accept: 'application/json' };
  const buf = await httpsGetBuffer('api.themoviedb.org', fullPath, headers, 8000);
  return JSON.parse(buf.toString('utf8'));
}

function ensureCacheDir() {
  for (const dir of [CACHE_DIR, APP_CACHE_DIR]) {
    try {
      fs.mkdirSync(dir, { recursive: true, mode: 0o755 });
      try { fs.chmodSync(dir, 0o755); } catch (_) {}
    } catch (_) {}
  }
}

function mirrorToAppCache(srcPath) {
  ensureCacheDir();
  const base = path.basename(srcPath);
  const appDest = path.join(APP_CACHE_DIR, base);
  try {
    if (!fs.existsSync(appDest) || fs.statSync(appDest).size !== fs.statSync(srcPath).size) {
      fs.copyFileSync(srcPath, appDest);
      try { fs.chmodSync(appDest, 0o644); } catch (_) {}
    }
    return 'assets/cache/' + base;
  } catch (_) {
    return null;
  }
}

function readCachedCatalog() {
  try {
    const raw = fs.readFileSync(CATALOG_PATH, 'utf8');
    const data = JSON.parse(raw);
    if (!data || !data.providers || typeof data.providers !== 'object') return null;

    // Filter to entries whose local JPEG still exists, and ensure mirrored into app sandbox
    const cleaned = {};
    let total = 0;
    for (const key of Object.keys(data.providers)) {
      const arr = Array.isArray(data.providers[key]) ? data.providers[key] : [];
      cleaned[key] = arr.filter((item) => item && item.localPath && fs.existsSync(item.localPath)).map((item) => {
        const relUrl = mirrorToAppCache(item.localPath);
        return Object.assign({}, item, {
          imageUrl: relUrl || item.remoteUrl || ''
        });
      });
      total += cleaned[key].length;
    }
    if (total === 0) return null;
    return {
      updatedAt: Number(data.updatedAt) || 0,
      providers: cleaned
    };
  } catch (_) {
    return null;
  }
}

async function downloadBackdrop(tmdbId, backdropPath) {
  ensureCacheDir();
  const safeName = 'show-' + String(tmdbId).replace(/[^0-9a-zA-Z_-]/g, '') + '.jpg';
  const dest = path.join(CACHE_DIR, safeName);
  if (fs.existsSync(dest)) {
    try {
      const st = fs.statSync(dest);
      if (st.size > 4096) return dest;
    } catch (_) {}
  }
  const buf = await httpsGetBuffer('image.tmdb.org', '/t/p/w780' + backdropPath, {}, 10000);
  if (!buf || buf.length < 2048) {
    throw new Error('Image too small');
  }
  fs.writeFileSync(dest, buf, { mode: 0o644 });
  try { fs.chmodSync(dest, 0o644); } catch (_) {}
  return dest;
}

function pruneCacheFiles(keepPaths) {
  try {
    const files = fs.readdirSync(CACHE_DIR);
    for (const f of files) {
      if (!f.endsWith('.jpg')) continue;
      const full = path.join(CACHE_DIR, f);
      if (!keepPaths.has(full)) {
        try { fs.unlinkSync(full); } catch (_) {}
      }
    }
  } catch (_) {}
}

function refreshBackdropCatalog() {
  if (refreshPromise) return refreshPromise;

  refreshPromise = (async () => {
    const token = readTmdbToken();
    if (!token) {
      return readCachedCatalog();
    }

    ensureCacheDir();
    const seenIds = new Set();
    const providersOut = {};
    const keepPaths = new Set();

    const rawResults = await Promise.all(
      TMDB_PROVIDERS.map(async (spec) => {
        try {
          const json = await fetchTmdbJson(token, spec.query);
          return { spec: spec, results: Array.isArray(json.results) ? json.results : [] };
        } catch (_) {
          return { spec: spec, results: [] };
        }
      })
    );

    for (const entry of rawResults) {
      const spec = entry.spec;
      const picked = [];
      for (const item of entry.results) {
        if (!item || !item.id || !item.backdrop_path) continue;
        if (seenIds.has(item.id)) continue;
        seenIds.add(item.id);
        picked.push(item);
        if (picked.length >= ITEMS_PER_PROVIDER) break;
      }

      const hydrated = [];
      for (const item of picked) {
        try {
          const localPath = await downloadBackdrop(item.id, item.backdrop_path);
          const relUrl = mirrorToAppCache(localPath);
          const remoteUrl = 'https://image.tmdb.org/t/p/w780' + item.backdrop_path;
          keepPaths.add(localPath);
          hydrated.push({
            id: item.id,
            title: item.name || item.original_name || '',
            year: (item.first_air_date || '').slice(0, 4),
            providerLabel: spec.label,
            accent: spec.accent,
            localPath: localPath,
            imageUrl: relUrl || remoteUrl,
            remoteUrl: remoteUrl
          });
        } catch (_) {
          // Skip individual image download failure cleanly
        }
      }
      providersOut[spec.key] = hydrated;
    }

    if (keepPaths.size > 0) {
      const catalog = {
        updatedAt: Date.now(),
        providers: providersOut
      };
      try {
        fs.writeFileSync(CATALOG_PATH, JSON.stringify(catalog), { mode: 0o644 });
        try { fs.chmodSync(CATALOG_PATH, 0o644); } catch (_) {}
      } catch (_) {}
      pruneCacheFiles(keepPaths);
      return catalog;
    }

    return readCachedCatalog();
  })().finally(() => {
    refreshPromise = null;
  });

  return refreshPromise;
}

service.register('ping', (message) => {
  message.respond({
    returnValue: true,
    service: 'com.webosinc.launcher.service',
    uid: typeof process.getuid === 'function' ? process.getuid() : -1
  });
});

service.register('backdrops', async (message) => {
  try {
    const payload = message.payload || {};
    const force = Boolean(payload.force);
    const cached = readCachedCatalog();
    const hasAllProviders = Boolean(
      cached &&
      TMDB_PROVIDERS.every((p) => Array.isArray(cached.providers[p.key]) && cached.providers[p.key].length > 0)
    );
    const isFresh = cached && hasAllProviders && (Date.now() - cached.updatedAt) < CACHE_TTL_MS;

    if (cached && !force) {
      if (!isFresh) {
        // Refresh silently in background; return cached data immediately
        refreshBackdropCatalog().catch(() => {});
      }
      message.respond({
        returnValue: true,
        cached: true,
        updatedAt: cached.updatedAt,
        providers: cached.providers
      });
      return;
    }

    const fresh = await refreshBackdropCatalog();
    if (fresh && fresh.providers) {
      message.respond({
        returnValue: true,
        cached: false,
        updatedAt: fresh.updatedAt,
        providers: fresh.providers
      });
      return;
    }

    message.respond({
      returnValue: true,
      cached: false,
      updatedAt: 0,
      providers: {}
    });
  } catch (err) {
    message.respond({
      returnValue: false,
      errorText: err && err.message ? err.message : String(err),
      providers: {}
    });
  }
});

service.register('state', async (message) => {
  try {
    const [lpRes, appsRes, eimRes] = await Promise.all([
      lunaCall('luna://com.webos.applicationManager/listLaunchPoints', {}),
      lunaCall('luna://com.webos.applicationManager/listApps', {}),
      lunaCall('luna://com.webos.service.eim/getAllInputStatus', {})
    ]);

    const launchPoints = Array.isArray(lpRes.launchPoints) ? lpRes.launchPoints : [];
    const allApps = Array.isArray(appsRes.apps) ? appsRes.apps : [];
    const devices = Array.isArray(eimRes.devices) ? eimRes.devices : [];

    // Build compact installed-app index from both launchPoints and listApps
    const seen = new Set();
    const apps = [];

    for (const lp of launchPoints) {
      if (!lp || !lp.id || lp.hidden) continue;
      seen.add(lp.id);
      apps.push({
        id: lp.id,
        title: lp.title || lp.id,
        icon: lp.largeIcon || lp.extraLargeIcon || lp.icon || '',
        iconColor: lp.iconColor || lp.bgColor || '#1e2740',
        systemApp: Boolean(lp.systemApp),
        removable: Boolean(lp.removable),
        lptype: lp.lptype || 'default'
      });
    }

    const installedIds = new Set(seen);
    for (const a of allApps) {
      if (a && a.id) installedIds.add(a.id);
    }

    const inputs = devices.map((d) => {
      const cec = Array.isArray(d.subList)
        ? d.subList.find((s) => s && (s.osdName || s.labelName || s.brandName))
        : null;
      const friendlyName = (cec && (cec.osdName || cec.labelName || cec.brandName)) || d.label || ('HDMI ' + d.port);
      return {
        id: d.id,
        port: d.port,
        appId: d.appId || ('com.webos.app.hdmi' + d.port),
        label: d.label || ('HDMI ' + d.port),
        friendlyName: friendlyName,
        connected: Boolean(d.connected || d.hdmiPlugIn),
        active: Boolean(d.activate || d.hdmiSignalExist)
      };
    });

    message.respond({
      returnValue: true,
      apps: apps,
      installedIds: Array.from(installedIds),
      inputs: inputs
    });
  } catch (err) {
    message.respond({
      returnValue: false,
      errorText: err && err.message ? err.message : String(err)
    });
  }
});

service.register('launch', async (message) => {
  const payload = message.payload || {};
  const id = payload.id;
  if (!id || typeof id !== 'string') {
    message.respond({ returnValue: false, errorText: 'Missing app id' });
    return;
  }

  const req = { id: id };
  if (payload.params && typeof payload.params === 'object') {
    req.params = payload.params;
  }

  const res = await lunaCall('luna://com.webos.applicationManager/launch', req);
  if (res && res.returnValue) {
    message.respond({ returnValue: true, id: id });
    return;
  }

  // Fallback: if requested app is not installed and fallbackStore is set, open LG Apps
  if (payload.fallbackStore) {
    const storeRes = await lunaCall('luna://com.webos.applicationManager/launch', {
      id: 'com.webos.app.discovery',
      params: payload.storeQuery ? { query: payload.storeQuery } : {}
    });
    message.respond({
      returnValue: Boolean(storeRes && storeRes.returnValue),
      openedStore: true,
      originalError: res && res.errorText ? res.errorText : 'Launch failed'
    });
    return;
  }

  message.respond({
    returnValue: false,
    errorText: (res && res.errorText) || 'Unable to launch ' + id
  });
});
