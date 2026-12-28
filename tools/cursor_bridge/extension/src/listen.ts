// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/**
 * Holding the bridge port when several editor windows want it: one window has
 * it and the others wait, so closing that window hands the bridge on.
 */
import type * as net from 'net';

export interface ListenEvents {
  /** This window now holds the port. */
  listening(): void;
  /** Another program holds it; reported once, until this window gets it. */
  busy(): void;
  /** Any other server error. */
  error(err: Error): void;
}

/** Listens on loopback only, trying again every `retryMs` while the port is
 *  taken. Returns a function that stops the retrying. An attempt already under
 *  way then is let finish and closed again: before Node 20, close() does not
 *  cancel it. */
export function listenWithRetry(server: net.Server, port: number, retryMs: number, on: ListenEvents): () => void {
  let timer: NodeJS.Timeout | undefined;
  let reported = false;
  let stopped = false;
  const attempt = () => server.listen(port, '127.0.0.1');
  server.on('listening', () => {
    if (stopped) {
      server.close();
      return;
    }
    reported = false;
    on.listening();
  });
  server.on('error', (err: NodeJS.ErrnoException) => {
    if (stopped) {
      return;
    }
    if (err.code !== 'EADDRINUSE') {
      on.error(err);
      return;
    }
    if (!reported) {
      reported = true;
      on.busy();
    }
    timer = setTimeout(attempt, retryMs);
  });
  attempt();
  return () => {
    stopped = true;
    clearTimeout(timer);
  };
}
