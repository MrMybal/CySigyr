import { readFile, writeFile } from 'node:fs/promises';
import { resolve, dirname, join } from 'node:path';
import { fileURLToPath } from 'node:url';
import { spawnSync } from 'node:child_process';

const workspace = dirname(fileURLToPath(import.meta.url));
const [packagePath, command = 'build'] = process.argv.slice(2);
if (!packagePath || !['build', 'check'].includes(command)) {
  throw new Error('Usage: node .CyDocBuild/build.mjs <built-CyDoc-directory> [build|check]');
}
if (Number(process.versions.node.split('.')[0]) < 22) {
  throw new Error('Documentation generation requires Node.js 22 or later.');
}
const cydoc = resolve(packagePath);
const pkg = JSON.parse(await readFile(join(cydoc, 'package.json'), 'utf8'));
if (pkg.name !== 'cydoc' || pkg.version !== '0.2.0') {
  throw new Error(`CyDoc 0.2.0 is required; found ${pkg.name} ${pkg.version}.`);
}
const result = spawnSync(process.execPath, [join(cydoc, 'tools/cli.mjs'), command,
  join(workspace, 'cydoc.config.json')], { cwd: workspace, stdio: 'inherit' });
if (result.error) throw result.error;
if (result.status !== 0) process.exit(result.status ?? 1);

const notices = [];
for (const [label, license] of [
  ['CyDoc 0.2.0 — generated reader', join(cydoc, 'LICENSE')],
  ['marked — build-time Markdown compiler', join(cydoc, 'node_modules/marked/LICENSE.md')],
  ['PrismJS — build-time syntax highlighting', join(cydoc, 'node_modules/prismjs/LICENSE')]
]) {
  notices.push(`${label}\n${'='.repeat(72)}\n${await readFile(license, 'utf8')}`);
}
await writeFile(join(workspace, '../Documentation/DocData/THIRD_PARTY_NOTICES.txt'),
  notices.join('\n\n'), 'utf8');
await writeFile(join(workspace, '../Documentation/DocData/toolchain.json'),
  JSON.stringify({ generator: 'CyDoc', version: pkg.version,
    source: 'https://github.com/MrMybal/CyDoc/tree/v0.2.0' }, null, 2) + '\n', 'utf8');
