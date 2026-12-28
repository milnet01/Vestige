// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/**
 * The command handlers against a stand-in editor (3D_E-1131, 3D_E-1267).
 * Run: npm test.
 */
import { editor, openPaths, reset, tab } from './fake_vscode';

import { test } from 'node:test';
import * as assert from 'node:assert/strict';
import * as fs from 'fs';
import * as net from 'net';
import * as os from 'os';
import * as path from 'path';

import { activate, commands, deactivate, dispatch } from './extension';
import { tokenFilePath } from './protocol';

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

const sleep = (ms: number) => new Promise<void>((r) => setTimeout(r, ms));

async function until(condition: () => boolean, what: string): Promise<void> {
  for (let i = 0; i < 200 && !condition(); i++) {
    await sleep(10);
  }
  assert.ok(condition(), what);
}

/** A server holding a free loopback port. */
async function holdPort(): Promise<{ holder: net.Server; port: number }> {
  const holder = net.createServer();
  await new Promise<void>((r) => holder.listen(0, '127.0.0.1', () => r()));
  return { holder, port: (holder.address() as net.AddressInfo).port };
}

const close = (server: net.Server) => new Promise<void>((r) => server.close(() => r()));

/** Runs `body` with a home folder of its own, so activate() writes its token
 *  there and not over a real bridge's. */
async function inOwnHome(body: (token: () => boolean) => Promise<void>): Promise<void> {
  const saved = { HOME: process.env.HOME, USERPROFILE: process.env.USERPROFILE };
  const home = fs.mkdtempSync(path.join(os.tmpdir(), 'bridge-'));
  process.env.HOME = process.env.USERPROFILE = home;
  try {
    assert.ok(tokenFilePath().startsWith(home));
    await body(() => fs.existsSync(tokenFilePath()));
  } finally {
    deactivate();
    for (const [name, value] of Object.entries(saved)) {
      if (value === undefined) {
        delete process.env[name];
      } else {
        process.env[name] = value;
      }
    }
    fs.rmSync(home, { recursive: true, force: true });
  }
}

const context = () => ({ subscriptions: [] }) as unknown as Parameters<typeof activate>[0];

test('a window that finds the port taken gets it once it is free', () => inOwnHome(async (hasToken) => {
  reset();
  const { holder, port } = await holdPort();
  try {
    activate(context(), port, 20);
    await until(() => editor.warnings.length === 1, 'no warning that the port is taken');
    await sleep(80);
    assert.equal(hasToken(), false);
    await close(holder);
    await until(hasToken, 'never took the port');
    assert.equal(editor.warnings.length, 1);
  } finally {
    holder.close();
  }
}));

test('a window deactivated while its first attempt is in flight never takes the port', () => inOwnHome(async (hasToken) => {
  reset();
  const { holder, port } = await holdPort();
  try {
    activate(context(), port, 20);
    deactivate();
    await sleep(50);
    await close(holder);
    await sleep(100);
    assert.equal(hasToken(), false);
    // And on a port that is free from the start.
    activate(context(), port, 20);
    deactivate();
    await sleep(100);
    assert.equal(hasToken(), false);
    const next = net.createServer();
    await new Promise<void>((resolve, reject) => {
      next.on('error', reject);
      next.listen(port, '127.0.0.1', () => resolve());
    });
    await close(next);
  } finally {
    holder.close();
  }
}));
