# Плагины Zengram

Плагин — это один файл `.lua` (Lua 5.4) в папке `plugins` рабочей папки
Zengram. Открыть её: Настройки → Zengram → Плагины на Lua → «Папка».
Новый плагин выключен, пока его не включить там же. «Обновить» перечитывает
папку и перезапускает включённые плагины, поэтому после правки файла
достаточно нажать её.

Примеры лежат в папке [`plugins`](../plugins) репозитория.

## Заголовок

Первые строки-комментарии описывают плагин; они читаются без запуска кода:

```lua
-- name: Крестики-нолики
-- description: Что делает плагин.
-- version: 1.0
-- author: Имя
```

## Что доступно

Из стандартной библиотеки: базовые функции (без `load`, `loadfile`,
`dofile`), `string`, `table`, `math`, `utf8`, `coroutine`, `os.time`,
`os.date`, `os.clock`. Файлов, сети и запуска программ нет. Один вызов
плагина работает не дольше 3 секунд, памяти у плагина до 64 МБ. Ошибка
показывается всплывающим сообщением и в списке плагинов.

`print(...)` и `zengram.log(...)` пишут в журнал Zengram.

## Чаты и сообщения

Id чатов такие же, как в Bot API: пользователь — положительное число, группа —
отрицательное, канал — `-100…`. У каждого события есть `account` — id
аккаунта, в котором оно случилось.

Сообщение (`msg`): `id`, `chat`, `chat_name`, `chat_type` (`user`, `bot`,
`group`, `channel`), `sender`, `sender_name`, `text`, `out` (своё ли),
`media` (есть ли вложение), `date` (unixtime), `reply_to`, `account`.

Чат (`chat`): `id`, `name`, `type`, `account`.

## API

| Функция | Что делает |
|---|---|
| `zengram.on("message", function(msg) end)` | Новое сообщение в любом чате. |
| `zengram.on("send", function(m) end)` | Перед отправкой своего текста: `m.chat`, `m.text`… Вернуть строку — заменить текст, `false` — не отправлять. |
| `zengram.command("имя", "описание", function(args, chat) end)` | Команда: написать в любой чат `.имя аргументы`. Сообщение не отправляется. |
| `zengram.chat_menu("Пункт", function(chat) end)` | Пункт в меню чата (⋮). |
| `zengram.message_menu("Пункт", function(msg) end)` | Пункт в меню сообщения (правая кнопка). |
| `zengram.send(chat, text, {reply_to=, silent=, account=})` | Отправить текст. Возвращает `false`, если не вышло. |
| `zengram.reply(msg, text)` | Ответить на сообщение. |
| `zengram.chat(id[, account])` | Чат по id или `nil`. |
| `zengram.me([account])` | Свой аккаунт, как чат. |
| `zengram.toast(text)` | Всплывающее сообщение. |
| `zengram.setting(key, {type=, label=, description=, default=})` | Настройка в списке плагинов. `type`: `bool`, `text`, `number`. |
| `zengram.get(key)`, `zengram.set(key, value)` | Сохранённые значения (настройки и свои данные): `bool`, число, строка, `nil`. |
| `zengram.after(sec, fn)`, `zengram.every(sec, fn)` | Таймеры, возвращают id. |
| `zengram.cancel(id)` | Остановить таймер. |
| `zengram.now()` | Текущее время, unixtime. |
| `zengram.hide_prefix(prefix)` | Сообщения, текст которых начинается с `prefix`, скрыты из ленты и уведомлений. Для служебных сообщений плагина. |
| `zengram.grid{...}` | Окно с полем клеток, возвращает id. |
| `zengram.grid_update(id, {...})` | Обновить окно. |
| `zengram.grid_close(id)` | Закрыть окно. |

Поля `grid`: `title`, `status` (строка под полем), `rows`, `cols` (до 16),
`cells` (строки по клеткам, слева направо и сверху вниз), `marked` (номера
подсвеченных клеток), `checkered` (шахматная раскраска),
`on_click(row, col)`, `on_close()`, `buttons = {{label=, on_click=}}`.

## Ограничения отправки

Чтобы Telegram не счёл аккаунт спамером, плагины отправляют не чаще одного
сообщения в секунду в один чат и не больше 20 сообщений в минуту всего.
Лишние сообщения не отправляются, `zengram.send` возвращает `false`.
