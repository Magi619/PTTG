# Dynamic Case Builder — independent renderer

This deployment restores the supplied Wine Case Builder frontend workflow and its 29 case templates, while replacing calls to unavailable private server endpoints with an independent, allowlisted renderer.

## Recreated functionality
- Original-style interface with Standard Cases and Creative Cases.
- 29 template definitions and their original canvas geometry.
- Six brand options, dynamic bottle-group inputs, Build Case BOM lookup, and SKU-driven bottle images.
- Transparent PNG export at each template's native canvas size.
- Web PNG sizes following the original web export dimensions.
- Download for AI using individual product images.
- Editable PSD export with each bottle in its own layer.
- Bottle shadow, angle, reflection and lying/standing behaviour for the client-side render path.

## Image quality
Production bottle artwork is loaded by SKU from the corresponding brand's public product-image host. The renderer uses the image's actual alpha bounds and scales it to the original template slot before exporting. The supplied PSD cut-outs are small reference layers (606 × 543 PSD canvas; many bottle cut-outs are under 120 px wide), so they are not enlarged as production assets.

## Known missing source assets/services
The original private server source, accolade catalogue, team/download-statistics store, and several creative-scene background/prop images were not included in the supplied files. The app does not invent those assets or data. A warning is shown for layouts that need missing scene images; bottle placement and product-image exports remain available. Team logins, persistent download statistics, and private server-only scene effects are not implemented.

## Run locally
Requires Node.js 20.17 or newer.

```bash
npm install
npm start
```

Open http://localhost:3000.

## Hosting
The Render service is connected to `Magi619/PTTG`. The repository root launcher runs this package from `wine-case-builder`. Product lookups and image requests are proxied only to the six fixed brand hosts. No arbitrary URL proxying or authentication bypass is implemented.
