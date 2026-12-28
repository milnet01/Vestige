// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/**
 * The command handlers against a stand-in editor (3D_E-1131, 3D_E-1267).
 * Run: npm test.
 */
import { editor, openPaths, reset, tab } from './fake_vscode';

import { test } from 'node:test';
import * as assert from 'node:assert/strict';

import { commands } from './extension';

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
