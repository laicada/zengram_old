import { DurableObject } from 'cloudflare:workers';
import { createHash } from 'node:crypto';
import { keyForUser } from './key.js';

const PUBLISH_DELAY = 20 * 1000;
const RETRY_DELAY = 60 * 1000;

const TEXTS = {
  ru: {
    on: 'Трещина включена. У других она появится в течение пары часов.\n\n'
      + 'Убрать: /off. Если остановить бота, трещина тоже исчезнет.',
    off: 'Трещина убрана. У других она исчезнет в течение пары часов.\n\n'
      + 'Вернуть: /on',
    help: 'Трещина в профиле показывает другим пользователям Zengram, '
      + 'что вы тоже им пользуетесь.\n\nВключить: /on\nУбрать: /off',
  },
  en: {
    on: 'The crack is on. Others will see it within a couple of hours.\n\n'
      + 'Remove: /off. Stopping the bot removes it too.',
    off: 'The crack is removed. It will disappear for others within a '
      + 'couple of hours.\n\nTurn on again: /on',
    help: 'The crack in your profile tells other Zengram users that you '
      + 'use it too.\n\nTurn on: /on\nRemove: /off',
  },
};

function webhookSecret(env) {
  return createHash('sha256').update(`webhook:${env.BOT_TOKEN}`).digest('hex');
}

function parseCommand(text) {
  switch ((text ?? '').trim().toLowerCase()) {
    case '/on':
    case '/start on':
      return 'on';
    case '/off':
    case '/start off':
      return 'off';
  }
  return 'help';
}

export class List extends DurableObject {
  constructor(ctx, env) {
    super(ctx, env);
    this.sql = ctx.storage.sql;
    this.sql.exec('CREATE TABLE IF NOT EXISTS members (key TEXT PRIMARY KEY)');
  }

  async call(method, body) {
    const base = this.env.TELEGRAM_API ?? 'https://api.telegram.org';
    const response = await fetch(`${base}/bot${this.env.BOT_TOKEN}/${method}`, {
      method: 'POST',
      ...(body instanceof FormData
        ? { body }
        : {
          body: JSON.stringify(body ?? {}),
          headers: { 'Content-Type': 'application/json' },
        }),
    });
    return response.json();
  }

  async update(update) {
    const status = update.my_chat_member;
    if (status) {
      if (status.chat.type === 'private'
        && status.new_chat_member.status === 'kicked') {
        await this.toggle(status.from.id, false);
      }
      return;
    }
    const message = update.message;
    if (message?.chat.type !== 'private' || message.from.is_bot) {
      return;
    }
    const command = parseCommand(message.text);
    if (command !== 'help') {
      await this.toggle(message.from.id, command === 'on');
    }
    const language = message.from.language_code?.startsWith('ru') ? 'ru' : 'en';
    try {
      await this.call('sendMessage', {
        chat_id: message.chat.id,
        text: TEXTS[language][command],
      });
    } catch (error) {
      console.error('Reply failed', error.message);
    }
  }

  async toggle(userId, on) {
    const key = await keyForUser(userId);
    const { rowsWritten } = on
      ? this.sql.exec('INSERT OR IGNORE INTO members VALUES (?)', key)
      : this.sql.exec('DELETE FROM members WHERE key = ?', key);
    if (rowsWritten > 0 && await this.ctx.storage.getAlarm() === null) {
      await this.ctx.storage.setAlarm(Date.now() + PUBLISH_DELAY);
    }
  }

  async alarm() {
    try {
      const result = await this.publish();
      if (!result.ok) {
        console.error('Publish failed', result.description);
        const seconds = result.parameters?.retry_after ?? 0;
        await this.ctx.storage.setAlarm(
          Date.now() + Math.max(seconds * 1000, RETRY_DELAY));
      }
    } catch (error) {
      console.error('Publish failed', error.message);
      await this.ctx.storage.setAlarm(Date.now() + RETRY_DELAY);
    }
  }

  // Sorted, so that the order doesn't tell who has joined last.
  file() {
    const rows = this.sql.exec('SELECT key FROM members ORDER BY key').toArray();
    const lines = ['zengram-crack 1', ...rows.map((row) => row.key)];
    return new Blob([lines.join('\n') + '\n'], { type: 'text/plain' });
  }

  async publish() {
    const messageId = await this.ctx.storage.get('message');
    if (messageId) {
      const form = new FormData();
      form.set('chat_id', this.env.CHANNEL);
      form.set('message_id', String(messageId));
      form.set('media', JSON.stringify({
        type: 'document',
        media: 'attach://file',
      }));
      form.set('file', this.file(), 'crack.txt');
      const result = await this.call('editMessageMedia', form);
      const error = result.description ?? '';
      if (/message is not modified/i.test(error)) {
        return { ok: true };
      } else if (!/message to edit not found|MESSAGE_ID_INVALID/i.test(error)) {
        return result;
      }
    }
    const form = new FormData();
    form.set('chat_id', this.env.CHANNEL);
    form.set('disable_notification', 'true');
    form.set('document', this.file(), 'crack.txt');
    const result = await this.call('sendDocument', form);
    if (result.ok) {
      await this.ctx.storage.put('message', result.result.message_id);
    }
    return result;
  }

  setup(origin) {
    this.setting ??= this.configure(origin).finally(() => {
      this.setting = null;
    });
    return this.setting;
  }

  async configure(origin) {
    const state = `${origin} ${this.env.CHANNEL} ${webhookSecret(this.env)}`;
    if (await this.ctx.storage.get('setup') === state) {
      return 'Всё работает.';
    }
    const me = await this.call('getMe');
    if (!me.ok) {
      return 'Telegram не принял токен бота. Проверьте BOT_TOKEN.';
    }
    const published = await this.publish();
    if (!published.ok) {
      return `Бот @${me.result.username} не смог выложить список в `
        + `${this.env.CHANNEL}: ${published.description}. Проверьте адрес `
        + 'канала и что бот в нём администратор с правом публикации.';
    }
    const webhook = await this.call('setWebhook', {
      url: `${origin}/webhook`,
      secret_token: webhookSecret(this.env),
      allowed_updates: ['message', 'my_chat_member'],
      max_connections: 1,
    });
    if (!webhook.ok) {
      return `Не удалось подключить бота: ${webhook.description}`;
    }
    await this.ctx.storage.put('setup', state);
    return `Готово. Бот @${me.result.username}, канал ${this.env.CHANNEL}.`;
  }
}

export default {
  async fetch(request, env) {
    const url = new URL(request.url);
    const list = env.LIST.get(env.LIST.idFromName('list'));
    if (request.method === 'POST' && url.pathname === '/webhook') {
      const secret = request.headers.get('X-Telegram-Bot-Api-Secret-Token');
      if (secret !== webhookSecret(env)) {
        return new Response('Forbidden', { status: 403 });
      }
      await list.update(await request.json());
      return new Response('OK');
    } else if (request.method === 'GET' && url.pathname === '/') {
      return new Response(await list.setup(`https://${url.host}`), {
        headers: { 'Content-Type': 'text/plain; charset=utf-8' },
      });
    }
    return new Response('Not found', { status: 404 });
  },
};
