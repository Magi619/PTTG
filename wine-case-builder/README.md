# Wine Case Builder — independent MVP

An independent browser-based wine case artwork builder based on the visible workflow of the supplied reference frontend. It does not connect to the reference site's private APIs or use its private backend.

## Included
- 10 case layouts, including single-row, multi-row and pyramid arrangements.
- Brand selector and editable bottle SKU groups.
- Optional bottle image URL per group; generated bottle artwork is used when no image is supplied.
- Live 1616 × 800 canvas preview.
- Preview/export background controls, bottle shadow and reflection.
- Transparent PNG export, three web image sizes and individual bottle PNG exports.
- Express server and health endpoint.

## Not included yet
- BOM lookup (requires an authorised product/catalog API).
- Layered PSD export.
- Accolade library and drag positioning.
- Team login, download statistics and cloud project storage.

## Run locally
Requires Node.js 20 or newer.

```bash
npm install
npm start
```

Open http://localhost:3000.

## Deploy
Deploy as a Node web service (Render, Railway or similar):
- Build command: `npm install`
- Start command: `npm start`
- Node.js: 20+

Add authentication before exposing private product data or artwork. Keep API credentials in server-side environment variables.

## Structure
```
wine-case-builder/
├── package.json
├── server.js
├── README.md
└── public/
    ├── index.html
    ├── styles.css
    └── app.js
```
