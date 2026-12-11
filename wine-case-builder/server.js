import express from 'express';
import path from 'node:path';
import { fileURLToPath } from 'node:url';
import { PNG } from 'pngjs';
import { createCanvas, loadImage } from '@napi-rs/canvas';
import { initializeCanvas, writePsdBuffer } from 'ag-psd';

initializeCanvas(createCanvas, loadImage);

const __dirname = path.dirname(fileURLToPath(import.meta.url));
const publicDir = path.join(__dirname, 'public');
const app = express();
const port = Number(process.env.PORT || 3000);

app.disable('x-powered-by');
app.use(express.json({ limit: '50mb' }));
app.use(express.static(publicDir, {
  etag: true,
  maxAge: '1h'
}));

// Public product endpoints are restricted to the original six brand hosts.
// This is an allowlisted image/BOM proxy, not a general-purpose URL proxy.
const BRANDS = {
  WP:  { name: 'winepeople', host: 'www.laithwaites.com.au', market: 'au' },
  ADC: { name: 'theaustralianwine', host: 'www.theaustralianwine.com.au', market: 'au' },
  VIR: { name: 'virginwine', host: 'www.virginwines.com.au', market: 'au' },
  VWS: { name: 'Velocitywine', host: 'redemption.virginwines.com.au', market: 'au' },
  NZ:  { name: 'new zealand', host: 'www.laithwaites.co.nz', market: 'nz' },
  N24: { name: 'News24wine', host: 'www.news24wine.com.au', market: 'au' }
};

function getBrand(abbreviation) {
  const brand = BRANDS[String(abbreviation || '').toUpperCase()];
  if (!brand) {
    const error = new Error('Unknown brand selection.');
    error.status = 400;
    throw error;
  }
  return brand;
}

function safeCode(value, label = 'SKU') {
  const code = String(value || '').trim();
  if (!/^[A-Za-z0-9][A-Za-z0-9._-]{0,63}$/.test(code)) {
    const error = new Error(`${label} contains unsupported characters.`);
    error.status = 400;
    throw error;
  }
  return code;
}

async function fetchWithTimeout(url, accept) {
  return fetch(url, {
    signal: AbortSignal.timeout(12000),
    headers: {
      'User-Agent': 'WineCaseBuilder/2.1',
      'Accept': accept
    }
  });
}

app.get('/api/health', (_req, res) => {
  res.json({
    ok: true,
    app: 'Wine Case Builder',
    version: '2.1.0',
    templateCount: 29,
    renderer: 'template-sized PNG + editable layered PSD'
  });
});

app.get('/api/me', (_req, res) => res.json({ canViewStats: false }));
app.get('/api/accolades', (_req, res) => res.json({}));
app.post('/api/log-download', (_req, res) => res.status(204).end());

app.get('/api/bottle-image', async (req, res, next) => {
  try {
    const brand = getBrand(req.query.brandAbbreviation);
    const sku = safeCode(req.query.sku);
    const filename = sku === 'MYSTERY_WRAPPED' ? '0000000-g.png' : `${sku}b.png`;
    const imageUrl = `https://${brand.host}/images/${brand.market}/en/product/${encodeURIComponent(filename)}`;
    const upstream = await fetchWithTimeout(imageUrl, 'image/avif,image/webp,image/png,image/*,*/*;q=0.5');
    if (!upstream.ok) {
      return res.status(upstream.status === 404 ? 404 : 502).json({
        error: upstream.status === 404
          ? `No product image found for SKU ${sku}.`
          : 'The product image host did not return an image.'
      });
    }
    const contentType = upstream.headers.get('content-type') || 'image/png';
    if (!contentType.startsWith('image/')) {
      return res.status(502).json({ error: 'Product image endpoint returned a non-image response.' });
    }
    const bytes = Buffer.from(await upstream.arrayBuffer());
    if (bytes.length > 12 * 1024 * 1024) {
      return res.status(413).json({ error: 'Product image is too large.' });
    }
    res.setHeader('Content-Type', contentType);
    res.setHeader('Cache-Control', 'public, max-age=86400');
    res.setHeader('Access-Control-Allow-Origin', '*');
    return res.send(bytes);
  } catch (error) {
    next(error);
  }
});

app.get('/api/product-case/:brand/:bom', async (req, res, next) => {
  try {
    const brand = getBrand(req.params.brand);
    const bom = safeCode(req.params.bom, 'BOM');
    const url = `https://${brand.host}/api/product/case/${encodeURIComponent(bom)}`;
    const upstream = await fetchWithTimeout(url, 'application/json');
    const body = await upstream.text();
    res.status(upstream.status);
    res.setHeader('Content-Type', upstream.headers.get('content-type') || 'application/json');
    return res.send(body);
  } catch (error) {
    next(error);
  }
});

// The downloadable frontend names additional template scene/prop files, but
// those original source images were not present in the supplied package.
// Return a transparent pixel instead of a broken-image HTML response. The UI
// warns whenever a selected template needs those unavailable scene assets.
const emptyPixel = new PNG({ width: 1, height: 1 });
emptyPixel.data = Buffer.alloc(4);
const emptyPixelPng = PNG.sync.write(emptyPixel);
app.get('/templates/*', (_req, res) => {
  res.setHeader('Cache-Control', 'public, max-age=300');
  res.type('png').send(emptyPixelPng);
});

app.post('/api/render-case-psd', (req, res, next) => {
  try {
    const { width, height, layers } = req.body || {};
    if (!Number.isInteger(width) || !Number.isInteger(height) || width < 1 || height < 1 || width > 6000 || height > 6000) {
      return res.status(400).json({ error: 'Invalid PSD canvas dimensions.' });
    }
    if (!Array.isArray(layers) || layers.length < 1 || layers.length > 250) {
      return res.status(400).json({ error: 'The PSD needs between 1 and 250 image layers.' });
    }

    const children = [];
    const composite = createCanvas(width, height);
    const compositeContext = composite.getContext('2d');

    for (let index = 0; index < layers.length; index++) {
      const layer = layers[index];
      if (!layer || typeof layer.png !== 'string' || layer.png.length > 8 * 1024 * 1024) {
        throw new Error(`Layer ${index + 1} has invalid or oversized PNG data.`);
      }
      const decoded = PNG.sync.read(Buffer.from(layer.png, 'base64'));
      if (decoded.width < 1 || decoded.height < 1 || decoded.width > 6000 || decoded.height > 6000) {
        throw new Error(`Layer ${index + 1} has invalid dimensions.`);
      }
      const left = Number.isInteger(layer.left) ? layer.left : 0;
      const top = Number.isInteger(layer.top) ? layer.top : 0;
      if (Math.abs(left) > 6000 || Math.abs(top) > 6000) {
        throw new Error(`Layer ${index + 1} is outside the allowed canvas range.`);
      }

      const layerCanvas = createCanvas(decoded.width, decoded.height);
      const layerContext = layerCanvas.getContext('2d');
      const imageData = layerContext.createImageData(decoded.width, decoded.height);
      imageData.data.set(decoded.data);
      layerContext.putImageData(imageData, 0, 0);

      children.push({
        name: String(layer.name || `Bottle layer ${index + 1}`).slice(0, 120),
        left,
        top,
        canvas: layerCanvas
      });
      compositeContext.drawImage(layerCanvas, left, top);
    }

    const psdBuffer = writePsdBuffer({
      width,
      height,
      channels: 4,
      canvas: composite,
      children: [...children].reverse()
    });
    const filename = String(req.body.filename || 'wine-case')
      .replace(/[^A-Za-z0-9._-]/g, '_')
      .slice(0, 80);
    res.setHeader('Content-Type', 'application/octet-stream');
    res.setHeader('Content-Disposition', `attachment; filename="${filename}.psd"`);
    res.setHeader('Cache-Control', 'no-store');
    return res.send(psdBuffer);
  } catch (error) {
    next(error);
  }
});

app.get('*', (_req, res) => res.sendFile(path.join(publicDir, 'index.html')));
app.use((error, _req, res, _next) => {
  const status = Number(error.status) || 500;
  if (status >= 500) console.error('[Wine Case Builder]', error.message);
  res.status(status).json({ error: status >= 500 ? 'The request could not be completed.' : error.message });
});

app.listen(port, () => console.log(`Wine Case Builder running on port ${port}`));
