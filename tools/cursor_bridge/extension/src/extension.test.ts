// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/**
 * The command handlers against a stand-in editor (3D_E-1131, 3D_E-1267).
 * Run: npm test.
 */
import { editor, openPaths, reset, tab } from './fake_vscode';

import { test } from 'node:test';
import * as assert from 'node:assert/strict';
import * as net from 'net';

import { commands, dispatch } from './extension';
import { listenWithRetry } from './listen';

/** Runs `body` as if on Windows. */
async function onWindows(body: () => Promise<void>): Promise<void> {
  const real = Object.getOwnPropertyDescriptor(process, 'platform')!;
  Object.defineProperty(process, 'platform', { value: 'win32' });
  try {
    await body();
  } finally {
    Object.defineProperty(process, 'platform', real);
  }
}

test('on Windows, close-others keeps a file named with another drive case or slash', () => onWindows(async () => {
  reset([tab('c:\\work\\a.cpp'), tab('c:\\work\\b.cpp'), tab('c:\\work\\c.cpp')]);
  const result = await commands.ide_close_others({ keep: ['C:\\work\\a.cpp', 'C:/Work/B.cpp'] });
  assert.deepEqual(openPaths(), ['c:\\work\\a.cpp', 'c:\\work\\b.cpp']);
  assert.equal(result.closed, 1);
}));

test('on Windows, focus and open find the group that already shows the file', () => onWindows(async () => {
  reset([tab('c:\\work\\a.cpp')], [tab('c:\\work\\b.cpp')]);
  await commands.ide_focus({ path: 'C:\\work\\b.cpp' });
  await commands.ide_open_file({ path: 'C:/work/B.cpp' });
  assert.deepEqual(editor.shown, [2, 2]);
}));

test('elsewhere, paths that differ only in case are different files', async () => {
  reset([tab('/w/a.cpp'), tab('/w/A.cpp')]);
  await commands.ide_close_others({ keep: ['/w/a.cpp'] });
  assert.equal(openPaths().length, process.platform === 'win32' ? 2 : 1);
});

test('close-others reports the tabs that stayed open', async () => {
  const [a, b, c] = [tab('/w/a'), tab('/w/b'), tab('/w/c')];
  reset([a, b, c]);
  editor.closeSucceeds = false;
  editor.stuck.add(c);
  const result = await commands.ide_close_others({ keep: ['/w/a'] });
  assert.deepEqual(result, { closed: 1, stillOpen: 1 });
});

test('reveal refuses a path that is not a string', async () => {
  reset();
  await assert.rejects(commands.ide_reveal_in_explorer({ path: 42 as unknown as string }), /path required/);
  assert.equal(editor.revealed.length, 0);
});

test('a result names the workspace of the window that answered', async () => {
  reset();
  editor.folders = [{ uri: { fsPath: '/w/project' } }];
  const body = await new Promise<Record<string, unknown>>((r) =>
    dispatch({ id: '1', command: 'ide_get_open_tabs', args: {} }, r));
  assert.deepEqual(body.result, { paths: [], workspace: ['/w/project'] });
});

test('a window that finds the port taken gets it once it is free', async () => {
  const holder = net.createServer();
  await new Promise<void>((r) => holder.listen(0, '127.0.0.1', () => r()));
  const port = (holder.address() as net.AddressInfo).port;
  const waiter = net.createServer();
  let busy = 0;
  let stop = () => {};
  try {
    await new Promise<void>((resolve, reject) => {
      const deadline = setTimeout(() => reject(new Error('never took the port')), 2000);
      stop = listenWithRetry(waiter, port, 20, {
        listening: () => { clearTimeout(deadline); resolve(); },
        busy: () => { busy++; setTimeout(() => holder.close(), 60); },
        error: reject,
      });
    });
    assert.equal(busy, 1);
  } finally {
    stop();
    waiter.close();
    holder.close();
  }
});
