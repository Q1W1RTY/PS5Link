<h1 align="center">
  <img src="docs/ps5link/brand/hero-gta.webp" width="100%" alt="PS5Link Remote Play: stream from a PS5 at home to a Windows laptop away from home">
</h1>

<p align="center"><strong>PlayStation Remote Play for Windows · Удалённая игра на PlayStation с Windows</strong></p>

<p align="center">
  <a href="https://github.com/Q1W1RTY/PS5Link/releases/latest"><img src="docs/ps5link/brand/download.svg" width="153" alt="Download for Windows x64"></a>
  <a href="#screenshots--скриншоты"><img src="docs/ps5link/brand/gallery.svg" width="177" alt="Screenshots / Скриншоты"></a>
  <a href="docs/ps5link/BUILD.md"><img src="docs/ps5link/brand/build.svg" width="159" alt="Build from source / Сборка из исходников"></a>
</p>

<p align="center"><a href="#english">English</a> · <a href="#русский">Русский</a> · <a href="https://github.com/Q1W1RTY/PS5Link/releases/tag/ps5link-v1.10.10">PS5Link 1.10.10</a></p>

## English

PS5Link streams a PS5 or PS4 to a Windows PC. In the Avalonia launcher,
**Connect** starts the stream, and collapsible sections give you quick access
to video, network, controller and appearance settings.

### What’s new in 1.10.10

- **SDR picture quality.** Press **Ctrl+O** in Direct3D 12 to adjust **SDR artifact reduction**
  (40% by default, 0% to disable). Use **A/B comparison** to see the effect on the
  same frame. Adaptive sharpening tapers off in bright areas and around text.
- **HDR.** The launcher and overlay warn when a video effect requires SDR.
  For HDR10 passthrough, use **Default** or **AMD FSR 1.0** in the launcher and
  turn off DLSS and FSR frame generation.
- **Remote connections.** The launcher distinguishes a missing console from a PSN
  lookup error or timeout. If the console times out while setting up the stream,
  PS5Link retries once. Startup route checks now ignore stale packet loss readings.
- **Lossless Scaling.** Five optional LSFG 4 presets are available for 30 and 60 FPS streams.
  [Set up the Steam app](#lossless-scaling-setup) before selecting a preset.

### Install and connect

1. Download the [Windows x64 installer](https://github.com/Q1W1RTY/PS5Link/releases/latest).
   Setup installs for the current user and adds a Start menu shortcut.
2. Enable Remote Play on your PlayStation. In PS5Link, open
   **Settings and profiles → Consoles & PSN** to sign in to PlayStation Network
   for remote connections or register a console on your local network with the
   pairing code shown on the console.
3. Close the settings window and press **Connect**. If multiple consoles are
   registered, pick one in the **Console** dropdown in the launcher.

The launcher shows the console’s power status on the local network before
you connect. Checking the status leaves a console in rest mode asleep.

### Video and controls

- **Video.** Direct3D 12, hardware decoding, HDR on compatible hardware,
  shader scaling, AMD FSR 1.0 and built-in frame interpolation.
- **In-game controls.** Press **Ctrl+O** to open the overlay for video
  settings, volume, microphone and the performance HUD.
- **DualSense and network.** Adaptive triggers, haptics, lightbar,
  packet buffer presets and keyframe requests for video recovery.
- **Packet loss.** PS5Link can reuse a stable UDP port or try another one at
  startup. During a remote session, use **Ctrl+O → Switch route (UDP port)**
  to reconnect manually.

Requires Windows 10 version 2004 or later, or Windows 11, on x64. The
installer is unsigned. RTX VSR, DLSS and AMD FSR 3.1 frame generation
require separate compatible modules. The **Without RTX** preset works with
the bundled components. The **RU / EN** button changes the launcher language
immediately and the client language on its next launch.

Click **Update** next to the version number in the launcher to
check GitHub Releases. PS5Link verifies the download, installs the update
in the current app folder and reopens the launcher.

### Lossless Scaling setup

1. Install Lossless Scaling separately through Steam. Create a profile named
   `PS5Link` for `PS5Link.exe`, select **LSFG 4 Fixed** and turn scaling off.
2. Exit Lossless Scaling from the system tray. Open PS5Link, enable **Direct3D 12**
   and select **Default** or **AMD FSR 1.0** for upscaling.
3. Under **Frame generation**, choose ×2, ×3 or ×4 for 30 FPS, or ×2 or ×3 for
   60 FPS. Press **Connect**. The launcher updates the dedicated profile, starts
   Lossless Scaling via Steam and requests a 1080p stream in a borderless window.

Exit Lossless Scaling from the tray before changing modes. The launcher saves
a backup of its settings as `Settings.xml.ps5link.bak` before editing the profile.

## Русский

PS5Link передаёт изображение и звук с PS5 или PS4 на компьютер Windows.
В лаунчере на Avalonia кнопка **«Подключиться»** запускает трансляцию,
а настройки видео, сети, геймпада и внешнего вида собраны в сворачиваемые
разделы.

### Что нового в 1.10.10

- **Изображение в SDR.** В режиме Direct3D 12 нажмите **Ctrl+O** и настройте
  **«Подавление артефактов SDR»**. По умолчанию установлено 40%, при 0% фильтр
  отключён. Включите **«Сравнение A/B»**, чтобы оценить разницу на одном кадре.
  Адаптивная резкость слабее действует на светлых участках и контурах текста.
- **HDR.** Лаунчер и меню в игре предупреждают, если эффект требует преобразования
  в SDR. Для прямого вывода HDR10 выберите в лаунчере **«По умолчанию»** или
  **AMD FSR 1.0** и отключите генерацию кадров DLSS и FSR.
- **Подключение через PSN.** Лаунчер отдельно сообщает об ошибке PSN, истечении
  времени поиска и отсутствии консоли в списке. Если консоль вовремя не подтвердила
  канал трансляции, PS5Link повторяет подключение один раз. При проверке маршрута
  в начале игры клиент учитывает только свежие данные о потерях пакетов.
- **Lossless Scaling.** Добавлены пять режимов LSFG 4 для потоков с частотой
  30 и 60 кадров/с. Перед первым запуском [настройте профиль](#настройка-lossless-scaling).

### Установка и подключение

1. Скачайте [установщик для Windows x64](https://github.com/Q1W1RTY/PS5Link/releases/latest).
   Он устанавливает приложение для текущего пользователя и добавляет
   ярлык в меню «Пуск».
2. Включите дистанционное воспроизведение на PlayStation. В PS5Link
   откройте **«Настройки и профили» → «Консоли и PSN»**, чтобы войти в
   PlayStation Network для подключения вне локальной сети или зарегистрировать
   консоль по коду привязки с экрана PlayStation.
3. Закройте настройки и нажмите **«Подключиться»**. Если зарегистрировано
   несколько консолей, выберите нужную в списке **«Консоль»** в лаунчере.

До подключения лаунчер показывает состояние консоли в локальной сети.
Проверка статуса не выводит консоль из режима покоя.

### Видео и управление

- **Видео.** Direct3D 12, аппаратное декодирование, HDR на совместимом
  оборудовании, шейдерное масштабирование, AMD FSR 1.0 и встроенная
  интерполяция кадров.
- **Меню в игре.** Нажмите **Ctrl+O**, чтобы открыть настройки видео,
  громкости и микрофона или включить HUD производительности.
- **DualSense и сеть.** Адаптивные триггеры, вибрация, подсветка,
  пресеты буфера пакетов и запрос ключевого кадра для восстановления видео.
- **Потери пакетов.** При подключении PS5Link может повторно использовать
  проверенный UDP-порт или попробовать другой. Чтобы переподключиться вручную
  во время удалённой игры, нажмите **Ctrl+O → «Сменить маршрут (UDP-порт)»**.

Требуется Windows 10 версии 2004 или новее либо Windows 11, x64.
Установщик без цифровой подписи. Для RTX VSR, DLSS и генерации кадров
AMD FSR 3.1 нужны отдельные совместимые модули. Пресет **«Без RTX»**
работает с библиотеками из установщика. Кнопка **RU / EN** меняет язык
лаунчера сразу, а язык клиента при следующем запуске.

Для обновления нажмите **«Обновить»** рядом с номером версии в лаунчере.
PS5Link найдёт новый релиз на GitHub, проверит контрольную сумму установщика,
обновит приложение в той же папке и снова откроет лаунчер.

### Настройка Lossless Scaling

1. Установите Lossless Scaling отдельно через Steam. Создайте профиль
   `PS5Link` для `PS5Link.exe`, выберите **LSFG 4 Fixed** и отключите масштабирование.
2. Полностью закройте Lossless Scaling через значок в трее. Откройте PS5Link,
   включите **Direct3D 12** и выберите масштабирование **«По умолчанию»** или **AMD FSR 1.0**.
3. В списке **«Генерация кадров»** выберите ×2, ×3 или ×4 для 30 кадров/с
   либо ×2 или ×3 для 60 кадров/с. Нажмите **«Подключиться»**. Лаунчер обновит
   отдельный профиль, запустит Lossless Scaling через Steam и запросит поток
   1080p для игры в окне без рамки.

Перед сменой режима закройте Lossless Scaling через трей. Перед изменением
профиля лаунчер сохраняет копию настроек в файле `Settings.xml.ps5link.bak`.

## Screenshots / Скриншоты

### Gameplay / Кадры из игры

<table>
  <tr>
    <td align="center" width="50%"><a href="docs/ps5link/screenshots/game-overlook.webp"><img src="docs/ps5link/screenshots/game-overlook.webp" width="400" alt="View from a hillside overlooking a valley and a bridge"></a><br><sub>View from the hills / Вид с холмов</sub></td>
    <td align="center" width="50%"><a href="docs/ps5link/screenshots/game-hud.webp"><img src="docs/ps5link/screenshots/game-hud.webp" width="400" alt="Gameplay with the PS5Link performance HUD in the upper left"></a><br><sub>Performance HUD / HUD производительности</sub></td>
  </tr>
  <tr>
    <td align="center"><a href="docs/ps5link/screenshots/game-avenue.webp"><img src="docs/ps5link/screenshots/game-avenue.webp" width="400" alt="A character walking along a sunny boulevard"></a><br><sub>City avenue / Городской проспект</sub></td>
    <td align="center"><a href="docs/ps5link/screenshots/game-mural.webp"><img src="docs/ps5link/screenshots/game-mural.webp" width="400" alt="A city scene beside a wall covered in colorful murals"></a><br><sub>Street art / Городское граффити</sub></td>
  </tr>
  <tr>
    <td align="center"><a href="docs/ps5link/screenshots/game-rooftop.webp"><img src="docs/ps5link/screenshots/game-rooftop.webp" width="400" alt="A rooftop scene with a city skyline in the distance"></a><br><sub>Rooftop scene / Сцена на крыше</sub></td>
    <td align="center"><a href="docs/ps5link/screenshots/game-street.webp"><img src="docs/ps5link/screenshots/game-street.webp" width="400" alt="A character walking past storefronts with the game minimap visible"></a><br><sub>Neighborhood walk / Прогулка по району</sub></td>
  </tr>
</table>

### Launcher, settings and setup / Лаунчер, настройки и установка

<table>
  <tr>
    <td align="center" width="50%"><a href="docs/ps5link/launcher.png"><img src="docs/ps5link/launcher.png" height="300" alt="Avalonia launcher with a Connect button, presets and collapsible settings"></a><br><sub>Launcher / Лаунчер</sub></td>
    <td align="center" width="50%"><a href="docs/ps5link/screenshots/settings-compact.webp"><img src="docs/ps5link/screenshots/settings-compact.webp" height="300" alt="Compact settings window with tabs on multiple rows"></a><br><sub>Compact window / Компактное окно</sub></td>
  </tr>
  <tr>
    <td align="center"><a href="docs/ps5link/screenshots/settings.webp"><img src="docs/ps5link/screenshots/settings.webp" width="400" alt="PS5Link client settings with nine tabs"></a><br><sub>Advanced settings / Полные настройки</sub></td>
    <td align="center"><a href="docs/ps5link/screenshots/installer.webp"><img src="docs/ps5link/screenshots/installer.webp" width="400" alt="Branded PS5Link setup wizard in dark mode"></a><br><sub>Windows installer / Установщик Windows</sub></td>
  </tr>
</table>

## Project / Проект

<img src="docs/ps5link/brand/mark.png" width="54" align="left" alt="PS5Link emblem">

PS5Link is an independent project based on [chiaki-ng](https://github.com/chiaki-ng/chiaki-ng).
The source is distributed under the [AGPL-3.0 with an OpenSSL exception](LICENSES/AGPL-3.0-only-OpenSSL.txt).
PlayStation is a trademark of Sony Interactive Entertainment.

PS5Link — независимый проект на базе chiaki-ng. Исходный код распространяется
под лицензией AGPL-3.0 с исключением для OpenSSL. PlayStation является
торговой маркой Sony Interactive Entertainment.
