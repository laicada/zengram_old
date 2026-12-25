# Трещина в профиле: бот и список

Бот ведёт список людей, которые включили «Показывать, что я в Zengram», и
выкладывает его файлом в публичный канал. Zengram читает файл из канала.

В списке нет ID и имён, только медленные хеши (scrypt) от ID. Бот хранит то
же самое. Проверить конкретного человека по его ID можно, а получить имена
всех сразу трудно, хотя и не невозможно.

## Запуск

1. В [@BotFather](https://t.me/BotFather) командой `/newbot` создайте бота
   `ZengramCrackBot`.
2. Создайте публичный канал `zengram_crack` и сделайте бота администратором
   с правами публиковать и редактировать сообщения.
3. Нажмите кнопку, войдите в Cloudflare и вставьте токен бота (`BOT_TOKEN`)
   и адрес канала (`CHANNEL`, `@zengram_crack`).

   Токен вставляйте только в поле `BOT_TOKEN` на странице Cloudflare. Если он
   попал в чат, письмо или на скриншот, сначала отправьте BotFather команду
   `/revoke`: старый токен перестанет работать, а новый вставьте в это поле.

   [![Deploy to Cloudflare](https://deploy.workers.cloudflare.com/button)](https://deploy.workers.cloudflare.com/?url=https://github.com/laicada/zengram/tree/main/server/crack)
4. Откройте адрес, который покажет Cloudflare. Там должно быть «Готово».

Если имена бота или канала другие, поменяйте `kBotUsername` и `kListChannel`
в `Telegram/SourceFiles/zengram/zengram_crack.cpp`.

В канале не должно быть других файлов: Zengram берёт последний.

## Проверка

`npm install && npm test`
