# Обновление Zengram до нового Telegram Desktop

Zengram основан на релизах Telegram Desktop (telegramdesktop/tdesktop). Текущая
база записана в `.github/upstream-version`.

## Автоматически

Workflow `.github/workflows/upstream-sync.yml` раз в день проверяет, не вышел ли
новый релиз (тег `vX.Y.Z`). Если вышел:

- слияние чистое: ветка `upstream/vX.Y.Z`, на ней запускается сборка Windows,
  открывается PR в main (если Actions не разрешено создавать PR, вместо него
  создаётся issue со ссылкой на ветку);
- есть конфликты: открывается issue с меткой `upstream` и списком файлов.

Вручную: Actions → «Telegram Desktop updates» → Run workflow, в поле `ref`
можно указать тег или `dev`.

## Вручную

```bash
git checkout -b upstream-vX.Y.Z origin/main
python3 .github/scripts/upstream_merge.py vX.Y.Z      # без --commit: оставит слияние для просмотра
# решить оставшиеся конфликты, git add, затем
git commit -m "Update to Telegram Desktop vX.Y.Z"
```

Скрипт сравнивает нашу базу (`.github/upstream-version`), новый релиз и текущее
дерево, и результат ложится одним обычным коммитом: истории апстрима в нашей
истории нет. PR с обновлением можно вливать любым способом.

Скрипт сам решает конфликты, которые повторяются каждый релиз:

- CI, шаблоны и боты апстрима в `.github/` не берутся;
- удалённые в Zengram файлы и папки апстрима не возвращаются;
- `README.md`, `changelog.txt` остаются нашими;
- `Telegram/build/libraries_prune.sh` берётся из апстрима (проверяется, что
  исходники tinyasr/tinylid по-прежнему сохраняются);
- `core/version.h`, `Telegram.rc`, `Updater.rc`: версия из апстрима, имя,
  AppId и описание Zengram сохраняются. Своя версия Zengram живёт отдельно и
  при слиянии не трогается.

## Где обычно конфликты

- `mtproto/session_private.cpp`, `mtproto/connection_tcp.cpp`: обход блокировок
  через WebSocket. Выбранное соединение назначается в
  `SessionPrivate::useTestConnection`, там же вызов
  `SetWebSocketBypassPreferred`. При конфликтах проверить, что WebSocket-маршруты
  всё ещё добавляются в тестовые соединения и что флаг выставляется.
- Правки вокруг `Zengram::Enabled(...)` в файлах апстрима (список: `git diff
  <база>..origin/main --stat -- Telegram/SourceFiles ':!Telegram/SourceFiles/zengram'`).

## Проверка перед слиянием в main

1. Быстрая проверка компиляции в облачном контейнере: `setup-check.sh` и
   `check.sh` по всем файлам, которые Zengram менял.
2. Полная сборка Windows. Если апстрим поменял `Telegram/build/prepare/prepare.py`,
   кеш библиотек сбрасывается и сборка библиотек идёт заново несколькими
   запусками подряд (часы).
3. Запустить сборку: вход, обход блокировок, режим призрака, сохранение
   удалённых, настройки Zengram, темы.

Сливаются только релизы, не ветка `dev`: в ней бывают незаконченные функции.
