// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/**
 * 3D_E-1031, 3D_E-1038: only a client holding the token file's secret is
 * served, a connection that does not speak the protocol is closed, and a
 * line with no end is not buffered without limit. Run: npm test.
 */
import { test } from 'node:test';
import * as assert from 'node:assert/strict';

import { BridgeRequest, LineConnection, MAX_LINE_BYTES, requestAuth, responseProof, Reply } from './protocol';

const TOKEN = 'a'.repeat(64);
const NONCE = '0123456789abcdef0123456789abcdef';

/** A request line carrying a proof of the token, as the MCP server sends it. */
function signed(fields: Record<string, unknown>, token = TOKEN, nonce = NONCE): string {
  return JSON.stringify({ nonce, auth: requestAuth(token, nonce), ...fields }) + '\n';
}

function connection() {
  const seen: BridgeRequest[] = [];
  const replies: Reply[] = [];
  const sink = { written: [] as string[], destroyed: false,
    write(text: string) { this.written.push(text); },
    destroy() { this.destroyed = true; } };
  const conn = new LineConnection(TOKEN, sink, (r, reply) => { seen.push(r); replies.push(reply); });
  return { conn, sink, seen, replies };
}

test('a request carrying the proof is dispatched', () => {
  const { conn, seen, sink } = connection();
  conn.feed(signed({ id: '1', command: 'ide_list_tabs', args: {} }));
  assert.equal(seen.length, 1);
  assert.equal(seen[0].command, 'ide_list_tabs');
  assert.equal(sink.destroyed, false);
});

test('a request without the token is refused and the connection closed', () => {
  const { conn, seen, sink } = connection();
  conn.feed(JSON.stringify({ id: '1', command: 'ide_open_file', args: { path: '/x' } }) + '\n');
  conn.feed(signed({ id: '2', command: 'ide_open_file' }, 'b'.repeat(64)));
  conn.feed(JSON.stringify({ id: '3', token: TOKEN, command: 'ide_open_file' }) + '\n');
  assert.equal(seen.length, 0);
  assert.equal(sink.destroyed, true);
});

test('an HTTP request carrying a JSON line is closed at its first line', () => {
  const { conn, seen, sink } = connection();
  conn.feed('POST / HTTP/1.1\r\nHost: 127.0.0.1:39801\r\nContent-Type: text/plain\r\n\r\n'
    + signed({ id: '1', command: 'ide_open_file', args: { path: '/x' } }));
  assert.equal(seen.length, 0);
  assert.equal(sink.destroyed, true);
});

test('a line longer than the cap closes the connection', () => {
  const { conn, sink } = connection();
  conn.feed('x'.repeat(MAX_LINE_BYTES + 1));
  assert.equal(sink.destroyed, true);
});

test('a reply carries the proof for the request nonce', () => {
  const { conn, seen, replies, sink } = connection();
  conn.feed(signed({ id: '1', command: 'ide_get_open_tabs', args: {} }));
  assert.equal(seen.length, 1);
  replies[0]({ id: '1', ok: true, result: [] });
  const body = JSON.parse(sink.written[0]);
  assert.equal(body.proof, responseProof(TOKEN, NONCE));
  assert.equal(body.ok, true);
  assert.equal(sink.destroyed, false);
});

test('a request with a missing or malformed nonce is refused', () => {
  for (const nonce of [undefined, 'short', 123, 'z'.repeat(32)]) {
    const { conn, seen, sink } = connection();
    conn.feed(JSON.stringify({ id: '1', nonce, auth: requestAuth(TOKEN, String(nonce)), command: 'ide_get_open_tabs' }) + '\n');
    assert.equal(seen.length, 0);
    assert.equal(sink.destroyed, true);
  }
});

test('the proof functions agree with the MCP server on a fixed vector', () => {
  // Same vector is asserted in mcp_server/src/bridge_client.test.ts.
  assert.equal(requestAuth(TOKEN.replace(/a/g, 'c'), NONCE), '7657b1853b94d64d4d577160db0221e22a1fb645becf810a99cce2e44ff34242');
  assert.equal(responseProof(TOKEN.replace(/a/g, 'c'), NONCE), '182727a926eee475a1e38edd62e0f7b9a58996a7a7080ac02676372276d342a3');
});
