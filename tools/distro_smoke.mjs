// Run against the actual compiled TypeScript loader, no WASM or guest required.
import {createServer} from 'node:http';
import assert from 'node:assert/strict';
import {pathToFileURL} from 'node:url';
import {resolve} from 'node:path';

const {loadPlaygroundDisk} = await import(pathToFileURL(resolve(process.argv[2])).href);
const data = Buffer.alloc(4046848);
for (let i = 0; i < data.length; i++) data[i] = i % 256;
const requests = [];
const server = createServer((req, res) => {
    requests.push({range: req.headers.range, cache: req.headers['cache-control']});
    // Deliberately return a larger range than requested. Full GETs are correct.
    const partial = req.headers.range || req.url === '/partial';
    const body = partial ? data.subarray(0,524288) :
        req.url === '/oversize' ? Buffer.alloc(33 * 1024 * 1024) :
        req.url === '/unaligned' ? Buffer.from('bad') : data;
    res.writeHead(partial ? 206 : 200, {
        'Content-Length': body.length, 'Cache-Control': 'public,max-age=3600',
        ...(partial ? {'Content-Range': 'bytes 0-524287/' + data.length} : {}),
    });
    res.end(body);
});
await new Promise(resolve => server.listen(0, '127.0.0.1', resolve));
const base = 'http://127.0.0.1:' + server.address().port;
try {
    const r = await fetch(base + '/disk', {headers: {Range: 'bytes=0-262143'}});
    assert.equal(r.status, 206);
    assert.equal((await r.arrayBuffer()).byteLength, 524288);
    console.log('Injected oversized 206 response: 524288 bytes for 262144 requested');
    for (let i = 0; i < 3; i++) {
        const disk = await loadPlaygroundDisk(base + '/disk');
        assert.equal(disk.size, data.length);
        const a = new Uint8Array(17), b = new Uint8Array(513);
        disk.read(251, [a,b]);
        assert.deepEqual(Buffer.concat([a,b]), data.subarray(251,781));
        const guard = new Uint8Array([42]);
        for (const off of [-1, NaN, 1.5, disk.size])
            assert.throws(() => disk.read(off,[guard]), RangeError);
        assert.throws(() => disk.read(disk.size-1,[guard,new Uint8Array(1)]), RangeError);
        assert.equal(guard[0], 42);
        assert.throws(() => disk.write(0,[a]));
        const last = new Uint8Array(512);
        disk.read(disk.size-512,[last]);
        assert.deepEqual(Buffer.from(last), data.subarray(-512));
        console.log('PASS: complete image ' + (i+1) + '; scatter, EOF, bounds, read-only');
    }
    for (const path of ['/partial','/oversize','/unaligned'])
        await assert.rejects(loadPlaygroundDisk(base+path));
    assert.ok(requests.slice(1).every(r => !r.range && r.cache === 'no-cache'));
    console.log('PASS: partial, oversized and unaligned images rejected; no Range requests');
} finally {
    server.closeAllConnections();
    server.close();
}
