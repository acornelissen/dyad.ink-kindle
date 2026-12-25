// Exercise the minified JavaScript the Kindle actually serves, with no browser or network.
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';
import { runInNewContext } from 'node:vm';
import { gunzipSync } from 'node:zlib';

const header = readFileSync('build/fw/src/network/html/FilesPageHtml.generated.h', 'utf8');
const html = gunzipSync(Buffer.from(header.match(/0x[0-9a-f]{2}/gi).map(Number))).toString();
const start = html.indexOf('function getWsUrl(');
const end = html.indexOf('function showFailedUploadsBanner(', start);
assert.ok(start >= 0 && end > start);

test('a refused socket falls back to same-origin HTTP for this file and the remaining batch', async () => {
  const requests = [];
  let attempts = 0;
  const files = [{ name: 'one.txt' }, { name: 'two.txt' }];
  const element = { files, style: {}, classList: { add() {}, remove() {} } };
  const page = {
    window: { location: { hostname: 'kindle.local' } }, WS_PORT: 81,
    document: { getElementById: () => element },
    WebSocket: class { constructor() { attempts++; throw new Error('Blocked by browser'); } },
    XMLHttpRequest: class {
      upload = {};
      open(method, url) { this.request = { method, url }; }
      send(data) {
        requests.push({ ...this.request, file: data.file });
        this.status = 200;
        this.onload();
      }
    },
    FormData: class { append(key, value) { this[key] = value; } },
    currentPath: '/My Books', uploadGeneration: 0, operationCancelled: false,
    isUploadInProgress: false, failedUploadsGlobal: [], setTimeout() {},
    fetchExistingUploadNames: async () => new Set(),
    reserveAvailableUploadFilename: name => name,
    closeUploadModal() {}, showFailedUploadsBanner() {},
  };
  await runInNewContext(html.slice(start, end) + '\nuploadFile()', page);
  await new Promise(resolve => setImmediate(resolve));
  assert.equal(attempts, 1);
  assert.deepEqual(requests, files.map(file => ({ method: 'POST', url: '/upload?path=%2FMy%20Books', file })));
  assert.equal(page.failedUploadsGlobal.length, 0);
});
