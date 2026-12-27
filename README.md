# oenesDrift (VST3)
Эмбиентный синт: 16 голосов по 3 осциллятора + Osc B, огибающая фильтра, shimmer, лимитер, шум, долгие огибающие, дрейф, пинг-понг дилэй, реверб до 30 с и Freeze.\nСвоё окно с ручками и 8 пресетами: тяните ручку вверх/вниз, двойной клик возвращает значение пресета. Кнопка со стрелкой вниз сохраняет свой пресет.
Поддерживаются педаль сустейна и pitch bend (±2 полутона).\n\n## Сборка через GitHub (без установки компилятора)
1. Создайте репозиторий и загрузите в него всё содержимое этой папки, включая `.github`.
2. Вкладка Actions → build-windows → дождитесь окончания → скачайте oenesDrift-windows.

## Сборка на своём ПК (Windows)
Нужны Visual Studio с C++, CMake и Git.

    git clone --recursive https://github.com/steinbergmedia/vst3sdk.git
    cmake -S oenesDrift -B build -A x64 -Dvst3sdk_SOURCE_DIR=C:/полный/путь/vst3sdk -DSMTG_CREATE_PLUGIN_LINK=OFF
    cmake --build build --config Release --target oenesDrift

## Установка
Скопируйте папку `oenesDrift.vst3` в `C:\Program Files\Common Files\VST3\`,
затем в FL Studio: Options → Manage plugins → Find installed plugins.

## macOS
GitHub Actions собирает `oenesDrift-0.1.0-macOS.pkg` (Apple Silicon и Intel).
Установщик не подписан: если macOS его не открывает, зайдите в
Системные настройки → Конфиденциальность и безопасность → «Всё равно открыть».
