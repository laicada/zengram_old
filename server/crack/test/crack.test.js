import assert from 'node:assert/strict';
import { createServer } from 'node:http';
import { createHash } from 'node:crypto';
import { after, before, test } from 'node:test';
import { unstable_startWorker as startWorker } from 'wrangler';
import { keyForUser } from '../src/key.js';

const TOKEN = '1:TEST';
const SECRET = createHash('sha256').update(`webhook:${TOKEN}`).digest('hex');
const calls = [];
let telegram;
let worker;

before(async () => {
  telegram = createServer((request, response) => {
    const chunks = [];
    request.on('data', (chunk) => chunks.push(chunk));
    request.on('end', () => {
      const method = request.url.split('/').pop();
      calls.push({ method, body: Buffer.concat(chunks).toString() });
      const result = { username: 'test_bot', message_id: 7 };
      response.end(JSON.stringify({ ok: true, result }));
    });
  });
  await new Promise((resolve) => telegram.listen(0, '127.0.0.1', resolve));
  worker = await startWorker({
    config: new URL('../wrangler.jsonc', import.meta.url).pathname,
    bindings: {
      BOT_TOKEN: { type: 'plain_text', value: TOKEN },
      CHANNEL: { type: 'plain_text', value: '@list' },
      TELEGRAM_API: {
        type: 'plain_text',
        value: `http://127.0.0.1:${telegram.address().port}`,
      },
    },
    dev: { persist: false, server: { port: 0 }, logLevel: 'error' },
  });
  await worker.ready;
});

after(async () => {
  await worker.dispose();
  telegram.close();
});

async function send(update, secret = SECRET) {
  const response = await worker.fetch('http://worker/webhook', {
    method: 'POST',
    headers: { 'X-Telegram-Bot-Api-Secret-Token': secret },
    body: JSON.stringify(update),
  });
  await response.text();
  return response.status;
}

function message(id, text) {
  return {
    message: { from: { id, language_code: 'ru' }, chat: { id, type: 'private' }, text },
  };
}

async function published(count) {
  const files = () => calls.filter(
    ({ method }) => method === 'sendDocument' || method === 'editMessageMedia');
  for (let i = 0; i !== 60 && files().length < count; ++i) {
    await new Promise((resolve) => setTimeout(resolve, 1000));
  }
  assert.equal(files().length, count);
  const last = files().at(-1);
  const keys = last.body.match(/zengram-crack 1\n((?:[0-9a-f]{16}\n)*)/)[1];
  return { method: last.method, keys: keys.split('\n').filter(Boolean) };
}

test('key is stable', async () => {
  assert.equal(await keyForUser(123456789), '2c8fef3102dd6c47');
});

test('setup publishes an empty list and sets the webhook once', async () => {
  const first = await (await worker.fetch('http://worker/')).text();
  assert.match(first, /Готово/);
  assert.deepEqual(await published(1), { method: 'sendDocument', keys: [] });
  assert.equal(calls.at(-1).method, 'setWebhook');
  const count = calls.length;
  await (await worker.fetch('http://worker/')).text();
  assert.equal(calls.length, count);
});

test('requests without the secret are refused', async () => {
  assert.equal(await send(message(1, '/start on'), 'wrong'), 403);
});

test('on, off and stopping the bot change the list', async () => {
  assert.equal(await send(message(1, '/start on')), 200);
  await send(message(2, '/on'));
  await send(message(2, '/on'));
  await send(message(3, '/start'));
  const both = [await keyForUser(1), await keyForUser(2)].sort();
  assert.deepEqual(
    await published(2),
    { method: 'editMessageMedia', keys: both });

  await send(message(1, '/start off'));
  await send({
    my_chat_member: {
      from: { id: 2 },
      chat: { id: 2, type: 'private' },
      new_chat_member: { status: 'kicked' },
    },
  });
  assert.deepEqual((await published(3)).keys, []);
});
