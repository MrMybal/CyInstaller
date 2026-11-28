import { cp, mkdir, readFile, writeFile, access } from 'node:fs/promises';
import { resolve, extname } from 'node:path';
import { exportIntegrationGuides } from './export-guides.mjs';

const escape = value => String(value).replace(/[&<>"']/g, char => ({ '&': '&amp;', '<': '&lt;', '>': '&gt;', '"': '&quot;', "'": '&#39;' })[char]);

export async function finalizeExport(root, workspace, output, config) {
  // The stock shell references CyDoc's own favicon, which is not a host asset.
  const logo = config.logo;
  const mime = { '.png': 'image/png', '.svg': 'image/svg+xml', '.webp': 'image/webp' }[extname(logo || '').toLowerCase()];
  if (!mime || !/^assets\/[a-zA-Z0-9_./-]+$/.test(logo) || logo.split('/').includes('..')) throw new Error('Expected a local application logo for the reader icon');
  await access(resolve(output, 'DocData', logo));
  const entry = resolve(output, 'Documentation.html');
  const html = (await readFile(entry, 'utf8'))
    .replace(/<html lang="[^"]*">/, `<html lang="${escape(config.defaultLocale)}">`)
    .replace(/<title>[^<]*<\/title>/, `<title>${escape(config.name)} — Documentation</title>`)
    .replace(/<meta name="description" content="[^"]*">/, `<meta name="description" content="${escape(config.name)} — installation, maintenance and updates / installation, maintenance et mises à jour.">`)
    .replace(/<link rel="icon"[^>]*>/, `<link rel="icon" href="DocData/${escape(logo)}" type="${mime}">`)
    .replace(/<noscript>[\s\S]*?<\/noscript>/, '<noscript>Enable JavaScript to read this manual. / Activez JavaScript pour lire ce manuel.</noscript>');
  await writeFile(entry, html);
  const notices = resolve(output, 'DocData/licenses');
  await mkdir(notices, { recursive: true });
  await cp(resolve(root, 'licenses'), notices, { recursive: true });
  await cp(resolve(root, 'LICENSE'), resolve(notices, 'CyInstaller-LICENSE.txt'));
  await cp(resolve(workspace, 'node_modules/cydoc/LICENSE'), resolve(notices, 'CyDoc-LICENSE.txt'));
  await exportIntegrationGuides(workspace, output, config.version);
}
