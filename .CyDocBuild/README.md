# Documentation toolchain

The manual uses **CyDoc 0.2.0**. Author English originals in `manual/en/` and complete French translations in `manual/fr/`. Keep matching page IDs, explicit anchors, parents and revision numbers. The public reader is `../Documentation/Documentation.html`; distribute its entire directory.

Use Node.js 22+ and a built checkout of the official [CyDoc v0.2.0 sources](https://github.com/MrMybal/CyDoc/tree/v0.2.0). CyDoc is not distributed through the npm registry under this workflow. In a separate tool checkout:

```sh
git clone --branch v0.2.0 https://github.com/MrMybal/CyDoc.git ../CyDoc
cd ../CyDoc
npm ci
npm run build
cd ../CySigyr
node .CyDocBuild/build.mjs ../CyDoc build
node .CyDocBuild/build.mjs ../CyDoc check
```

The wrapper rejects other CyDoc versions, invokes the actual CLI and copies its license notices into the export. Both commands write the export. The manual needs no Node.js, server, CDN or media module at reading time. Never modify generated bundles or manifests to fix content; change the Markdown/configuration and regenerate.

The public manual describes using and integrating CySigyr. Keep audits, test results and documentation maintenance records outside its content roots. Store temporary/private records in the ignored `internal/` directory. Do not copy source implementations into reader assets. The generated `DocAI.md` remains a separate sidecar.

After rebuilding, open the real reader through a file URL. Check English/French navigation, a contextual anchor, search, the diagram, keyboard controls and compact layout. README links point to this same reader; GitHub's file viewer does not execute HTML. CMake installation copies the complete `Documentation/` directory.
