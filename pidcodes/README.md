# Регистрация PID на pid.codes (1209:484B HakrcProbe)

Подготовленные файлы лежат в этой папке (`org/hakrc/index.md`,
`1209/484B/index.md`). GitHub: `kobelchukaleksandr-bot`.

Шаги:

1. Создай публичный репозиторий `HakrcProbe` на GitHub и запушь туда
   содержимое этой папки проекта (в корне репозитория уже есть `LICENSE` — MIT).
2. Сделай fork репозитория `pidcodes/pidcodes.github.com`.
3. В форке скопируй файлы:
   - `org/hakrc/index.md` → в корень форка по тому же пути `org/hakrc/index.md`
   - `1209/484B/index.md` → в корень форка по пути `1209/484B/index.md`
4. Открой Pull Request в `pidcodes/pidcodes.github.com` с этими файлами.
5. После мержа PID 484B будет закреплён за HakrcProbe; со временем запись
   появится в usb.ids и короткая строка `lsusb` станет «HakrcProbe».

До мержа в прошивке стоит PID 484B (предварительно выбранный в PR).
