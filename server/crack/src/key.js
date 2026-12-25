import { scrypt } from 'node:crypto';

// Must match ComputeKey() in zengram_crack.cpp. The hash is slow on purpose:
// the list is public, and this makes trying every Telegram id expensive.
export function keyForUser(id) {
  const options = { N: 32768, r: 8, p: 1, maxmem: 64 * 1024 * 1024 };
  return new Promise((resolve, reject) => {
    scrypt(String(id), 'zengram-crack-1', 8, options, (error, key) => {
      error ? reject(error) : resolve(key.toString('hex'));
    });
  });
}
