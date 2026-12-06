// Copyright (c) 2026 Anthony Schemel
// SPDX-License-Identifier: MIT

/**
 * The two proofs the bridge exchanges, so each end knows the other holds the
 * secret in the token file without the secret crossing the socket. The same
 * functions are in extension/src/protocol.ts.
 */
import { createHmac, timingSafeEqual } from 'crypto';

export function requestAuth(token: string, nonce: string): string {
  return createHmac('sha256', token).update('request:' + nonce).digest('hex');
}

export function responseProof(token: string, nonce: string): string {
  return createHmac('sha256', token).update('response:' + nonce).digest('hex');
}

/** True when `given` is the reply proof for this token and nonce. */
export function proofIsValid(given: unknown, token: string, nonce: string): boolean {
  if (typeof given !== 'string') {
    return false;
  }
  const a = Buffer.from(given, 'utf8');
  const b = Buffer.from(responseProof(token, nonce), 'utf8');
  return a.length === b.length && timingSafeEqual(a, b);
}
