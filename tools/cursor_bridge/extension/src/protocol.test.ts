// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/**
 * 3D_E-1031, 3D_E-1038: only a client holding the token file's secret is
 * served, a connection that does not speak the protocol is closed, and a
 * line with no end is not buffered without limit. Run: npm test.
 */
import { test } from 'node:test';
import * as assert from 'node:assert/strict';

import { BridgeRequest, LineConnection, MAX_LINE_BYTES } from './protocol';

const TOKEN = 'a'.repeat(64);

function connection() {
  const seen: BridgeRequest[] = [];
  const sink = { written: [] as string[], destroyed: false,
    write(text: string) { this.written.push(text); },
    destroy() { this.destroyed = true; } };
  const conn = new LineConnection(TOKEN, sink, (r) => seen.push(r));
  return { conn, sink, seen };
}

test('a request carrying the token is dispatched', () => {
  const { conn, seen, sink } = connection();
  conn.feed(JSON.stringify({ id: '1', token: TOKEN, command: 'ide_list_tabs', args: {} }) + '\n');
  assert.equal(seen.length, 1);
  assert.equal(seen[0].command, 'ide_list_tabs');
  assert.equal(sink.destroyed, false);
});

test('a request without the token is refused and the connection closed', () => {
  const { conn, seen, sink } = connection();
  conn.feed(JSON.stringify({ id: '1', command: 'ide_open_file', args: { path: '/x' } }) + '\n');
  conn.feed(JSON.stringify({ id: '2', token: 'b'.repeat(64), command: 'ide_open_file' }) + '\n');
  assert.equal(seen.length, 0);
  assert.equal(sink.destroyed, true);
});

test('an HTTP request carrying a JSON line is closed at its first line', () => {
  const { conn, seen, sink } = connection();
  conn.feed('POST / HTTP/1.1\r\nHost: 127.0.0.1:39801\r\nContent-Type: text/plain\r\n\r\n'
    + JSON.stringify({ id: '1', token: TOKEN, command: 'ide_open_file', args: { path: '/x' } }) + '\n');
  assert.equal(seen.length, 0);
  assert.equal(sink.destroyed, true);
});

test('a line longer than the cap closes the connection', () => {
  const { conn, sink } = connection();
  conn.feed('x'.repeat(MAX_LINE_BYTES + 1));
  assert.equal(sink.destroyed, true);
});
