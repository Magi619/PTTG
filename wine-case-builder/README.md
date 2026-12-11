# Wine Case Builder

This project uses the eight PSD layout files supplied for this recreation. The previous 29-template React bundle and its original credit line have been removed from the deployed frontend.

## Supplied layouts

- Single bottle
- 2 bottles
- 3 bottles
- 4 bottles
- 6 bottles
- 12 bottles
- 12 + 3 bottles
- 15 bottles

The layout canvas is 606 × 543 pixels. Bottle slot positions and dimensions are based on the supplied PSDs. Each bottle image is retrieved by SKU from the selected brand's public product-image endpoint.

## Image quality

The default export is the native 606 × 543 template size. Higher export sizes are available, but they are upscales: additional detail cannot be recovered from a low-resolution source image. The interface warns when the available product image is smaller than the selected export needs.

## Features

- Brand selection and BOM-to-SKU lookup through the allowlisted brand endpoint.
- Independent bottle SKU inputs for each supplied PSD layout.
- Live preview, transparent PNG, web PNGs, individual product image downloads.
- Editable layered PSD export, with each placed bottle in a separate layer.
- Shadow, shadow angle and reflection controls.

## Known limits

The supplied PSDs are 606 × 543 template layouts. They do not include high-resolution bottle artwork for every SKU. Actual clarity depends on the resolution of the product image returned for each SKU. The original private server source, original accolade catalogue, login/download-statistics store, and any separate scene artwork not included with the supplied files are not part of this independent implementation.

## Run

Requires Node.js 20.17 or newer.

```bash
npm install
npm start
```

Open http://localhost:3000.

## Deploy

The Render service uses the repository-root launcher to run this package from `wine-case-builder`. Keep the root `package.json` launcher in place unless the Render service root directory is changed.
