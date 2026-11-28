import { mkdir, readFile, writeFile } from 'node:fs/promises';
import { resolve } from 'node:path';

const pageIds = ['app-adoption', 'updater-migration'];

function standaloneBody(source, pageId, locale) {
  const frontmatter = source.match(/^---\r?\n([\s\S]*?)\r?\n---\r?\n/);
  if (!frontmatter) throw new Error(`Missing guide metadata: ${pageId}/${locale}`);
  const title = frontmatter[1].match(/^title:\s*(.+)$/m)?.[1];
  if (!title) throw new Error(`Missing guide title: ${pageId}/${locale}`);
  let body = source.slice(frontmatter[0].length).replace(/\r\n/g, '\n').trim();
  body = body.replace(/```diagram\r?\n([\s\S]*?)\r?\n```/g, (_block, json) => {
    const diagram = JSON.parse(json);
    if (diagram.type !== 'flow') throw new Error('Standalone guides support flow diagrams');
    const lines = ['flowchart LR'];
    for (const node of diagram.nodes) {
      if (!/^[a-z][a-z0-9_-]*$/i.test(node.id)) throw new Error('Invalid diagram node');
      lines.push(`  ${node.id}[${JSON.stringify(node.label)}]`);
    }
    for (const edge of diagram.edges) {
      lines.push(`  ${edge.from} -->|${JSON.stringify(edge.label || '')}| ${edge.to}`);
    }
    return `\`\`\`mermaid\n${lines.join('\n')}\n\`\`\``;
  });
  body = body.replace(/\]\(doc:([a-z0-9-]+)(?:#([a-z0-9-]+))?\)/g, (_match, target, anchor) => {
    const href = pageIds.includes(target)
      ? `#${target}${anchor ? `--${anchor}` : ''}`
      : `../../Documentation.html#/${locale}/${target}${anchor ? `/${anchor}` : ''}`;
    return `](${href})`;
  });
  let fenced = false;
  body = body.split('\n').map(line => {
    if (/^```/.test(line)) {
      fenced = !fenced;
      return line;
    }
    if (fenced) return line;
    const heading = line.match(/^(#{2,5}) (.*?) \{#([a-z0-9-]+)\}$/);
    return heading
      ? `<a id="${pageId}--${heading[3]}"></a>\n\n#${heading[1]} ${heading[2]}`
      : line;
  }).join('\n');
  return `<a id="${pageId}"></a>\n\n## ${title}\n\n${body}`;
}

export async function exportIntegrationGuides(workspace, output, version) {
  const folder = resolve(output, 'DocData/guides');
  await mkdir(folder, { recursive: true });
  for (const locale of ['en', 'fr']) {
    const french = locale === 'fr';
    const title = french
      ? 'Implémenter CyInstaller et remplacer le système de mise à jour existant'
      : 'Implement CyInstaller and replace an existing update system';
    const introduction = french
      ? `Guide développeur pour CyInstaller ${version}. Appliquer à une application à la fois, depuis son manifeste et son intégration jusqu’au premier basculement et aux mises à jour suivantes.`
      : `Developer guide for CyInstaller ${version}. Apply to one application at a time, from its manifest and integration to the first handoff and subsequent updates.`;
    const contents = french
      ? '- [Implémentation dans une application](#app-adoption)\n- [Remplacement d’un updater existant](#updater-migration)'
      : '- [Application implementation](#app-adoption)\n- [Replace an existing updater](#updater-migration)';
    const parts = [];
    for (const pageId of pageIds) {
      parts.push(standaloneBody(await readFile(resolve(workspace, `manual/${locale}/${pageId}.md`), 'utf8'), pageId, locale));
    }
    const markdown = `# ${title}\n\n[English](CYINSTALLER-INTEGRATION.md) · [Français](CYINSTALLER-INTEGRATION.fr.md) · [${french ? 'Manuel HTML' : 'HTML manual'}](../../Documentation.html#/${locale}/app-adoption)\n\n${introduction}\n\n${contents}\n\n${parts.join('\n\n---\n\n')}\n`;
    await writeFile(resolve(folder, `CYINSTALLER-INTEGRATION${french ? '.fr' : ''}.md`), markdown);
  }
}
