import { execFileSync } from 'node:child_process';
import { copyFile, readFile } from 'node:fs/promises';
import { fileURLToPath } from 'node:url';

const workspace = new URL('./', import.meta.url);
const command = process.argv[2] ?? 'build';
if (!['build', 'check'].includes(command)) throw new Error('Expected build or check');
const installed = JSON.parse(await readFile(new URL('node_modules/cydoc/package.json', workspace), 'utf8'));
if (installed.version !== '0.2.0') throw new Error('This manual requires CyDoc 0.2.0');
execFileSync(process.execPath, [
  fileURLToPath(new URL('node_modules/cydoc/tools/cli.mjs', workspace)),
  command, 'cydoc.config.json'
], { cwd: fileURLToPath(workspace), stdio: 'inherit' });
// Keep application metadata in an authored shell; use CyDoc's real data and reader bundles.
await copyFile(new URL('reader.html', workspace), new URL('../Documentation/Documentation.html', workspace));
