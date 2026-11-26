import { spawnSync } from 'node:child_process';
import { cp, mkdir, readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';
import { resolve, dirname } from 'node:path';

const workspace = resolve(dirname(fileURLToPath(import.meta.url)), '..');
const root = resolve(workspace, '..');
const config = JSON.parse(await readFile(resolve(workspace, 'cydoc.config.json'), 'utf8'));
const project = await readFile(resolve(root, 'CMakeLists.txt'), 'utf8');
if (project.match(/VERSION\s+(\d+\.\d+\.\d+)/)?.[1] !== config.version) {
  throw new Error('Documentation version differs from CMakeLists.txt');
}
const command = process.argv[2] === 'check' ? 'check' : 'build';
const result = spawnSync(process.execPath, [resolve(workspace, 'node_modules/cydoc/tools/cli.mjs'), command, resolve(workspace, 'cydoc.config.json')], { cwd: workspace, stdio: 'inherit' });
if (result.error) throw result.error;
if (result.status !== 0) process.exit(result.status || 1);
const notices = resolve(root, 'Documentation/DocData/licenses');
await mkdir(notices, { recursive: true });
await cp(resolve(root, 'licenses'), notices, { recursive: true });
await cp(resolve(root, 'LICENSE'), resolve(notices, 'CyInstaller-LICENSE.txt'));
await cp(resolve(workspace, 'node_modules/cydoc/LICENSE'), resolve(notices, 'CyDoc-LICENSE.txt'));
console.log('Documentation/Documentation.html includes the complete local reader and license notices.');
