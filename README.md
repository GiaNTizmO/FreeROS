![FreeROS](assets/banner.png)

[← Каталог устройств](https://github.com/GiaNTizmO/FreeROS/tree/main) · [Сборка](#build) · [Прошивка](#flash) · [Первый вход](#login)

# NanoPi R3S · RK3566 · eMMC

Экспериментальная сборка для FriendlyELEC NanoPi R3S с 2 ГиБ ОЗУ и eMMC. Версия LTS не проверена. На плате проверялась загрузка прототипа с eMMC и вход в WinBox через IPv6. Чистая сборка этой ветки проходила проверку в QEMU. Установка на плату заменяет содержимое eMMC.

| Вход | Значение |
|---|---|
| Оригинал | [MikroTik RouterOS 7.24.8 ARM64 ISO](https://download.mikrotik.com/routeros/7.24.8/mikrotik-7.24.8-arm64.iso) |
| Размер | 74 801 152 байта |
| SHA-256 | `fb6302805e046904ea0703ca25adf41121e18cf32adb09893bf27ffb1cf9d11c` |
| Ядро | Linux 6.1.176, Debian 6.1.176-1 |
| Результат | RAW, 640 МиБ, MBR, загрузка с eMMC |

Скачайте ISO сами по ссылке выше. Другая версия, архитектура, CHR, NPK или изменённый файл не пройдут проверку. Смена версии требует повторной проверки раскладки ISO, initramfs, интерфейсов ядра, диалогов установки и сетевых портов.

<a id="build"></a>
## Сборка

Ориентир — Debian 12 x86-64 с Python 3.11, включая WSL2. Используйте файловую систему Linux и путь без пробелов. Оставьте около 12 ГиБ для временных файлов. Сборка выполняется от обычного пользователя. Для установки системных зависимостей нужны права администратора.

~~~bash
sudo apt update
sudo apt install git curl ca-certificates build-essential python3 gcc-aarch64-linux-gnu \
  libc6-dev-arm64-cross bc bison flex libssl-dev libelf-dev patch xz-utils \
  qemu-system-arm qemu-efi-aarch64 device-tree-compiler mtools dosfstools e2fsprogs fdisk
git clone --branch devices/nanopi-r3s --single-branch https://github.com/GiaNTizmO/FreeROS.git
cd FreeROS
ISO="$HOME/mikrotik-7.24.8-arm64.iso"
python3 build.py "$ISO" --check
~~~

Положите ISO в домашнюю папку перед проверкой либо измените переменную ISO. В PowerShell на компьютере, с которого будете подключаться, найдите IPv6 проводного адаптера.

~~~powershell
Get-NetIPAddress -AddressFamily IPv6 | Where-Object IPAddress -like 'fe80::*' |
  Format-Table InterfaceAlias,InterfaceIndex,IPAddress
~~~

Подставьте **адрес компьютера** без суффикса % и индекса в команду ниже. Сохраните индекс для подключения. Пример fe80::abcd сам по себе доступа не даст. Не меняйте адаптер до настройки IPv4.

~~~bash
python3 build.py "$ISO" --client-ipv6 fe80::abcd --jobs 4
cd ~/FreeROS-output
sha256sum -c SHA256SUMS
~~~

Сборщик проверяет ISO до любых загрузок. Он получает [исходники ядра Debian](https://snapshot.debian.org/package/linux/6.1.176-1/) и [загрузочную область OpenWrt 24.10.5](https://downloads.openwrt.org/releases/24.10.5/targets/rockchip/armv8/), проверяет SHA-256 и сохраняет входные файлы в ~/.cache/freeros. Параметры --cache и --output позволяют выбрать другие каталоги вне репозитория. Выходной каталог должен отсутствовать. Для повторной сборки выберите новое имя.

Установщик запускается в QEMU без сети, видит ISO и пустой виртуальный диск. Второй запуск формирует конфигурацию и случайный пароль. Результат содержит **R3S-7.24.8.img**, **password.txt** и **SHA256SUMS**. Защитите их от посторонних. Не публикуйте эти файлы, логи и содержимое кеша. Сборщик не прошивает физические устройства.

<a id="flash"></a>
## Прошивка с Windows без microSD

1. Сохраните прежнюю систему и подготовьте [комплект восстановления FriendlyELEC](https://download.friendlyelec.com/NanoPiR3S). Установите драйвер Rockchip, распакуйте RKDevTool и MiniLoaderAll.bin для R3S **RK3566**. [Инструкция производителя](https://wiki.friendlyelec.com/wiki/index.php/NanoPi_R3S).
2. Отключите Ethernet и питание, выньте microSD. Удерживая Mask, подключите USB-C к USB-A компьютера кабелем данных. После включения индикатора подождите минимум три секунды и отпустите кнопку. Проверьте Found One MASKROM Device.
3. В Download Image оставьте включёнными только Loader с MiniLoaderAll.bin и System с R3S-7.24.8.img. Для System выберите **EMMC**, адрес **0x00000000**, включите **Write by Address**. Проверьте выбранное устройство и резервную копию. Нажатие Run перезапишет разметку и данные eMMC.
4. Дождитесь Download image OK. Отключите USB, подключите штатное питание без нажатия Mask. Оставьте WAN отключённым. Соедините LAN с ПК напрямую и подождите около двух минут.

<a id="login"></a>
## Первый вход в WinBox

В Neighbors найдите NanoPi-R3S. Введите **IPv6 платы**, например `[fe80::1234%15]:8291`. Замените адрес и индекс своими значениями. Логин admin, пароль из password.txt. Замените пароль после входа. На прототипе адрес платы менялся при перезапуске.

Оставьте IPv6-сеанс открытым. В New Terminal выполните следующие команды.

~~~routeros
/interface ethernet print detail
/ip address print
~~~

Проверьте имя подключённого порта по флагу R и Board’s Port в Neighbors. В прототипе LAN был ether3, WAN — ether2. Нумерация чистой сборки может отличаться. Только если LAN действительно ether3 и адрес свободен, выполните

~~~routeros
/ip address add address=192.168.88.1/24 interface=ether3
~~~

Задайте ПК 192.168.88.2/24 без шлюза, откройте второй сеанс WinBox на 192.168.88.1 и проверьте повторный вход после перезагрузки. Разрешены только 192.168.88.0/24 и указанный при сборке IPv6 клиента. Настройте защиту, маршрутизацию, DNS и при необходимости DHCP и NAT перед подключением WAN. При отсутствии доступа проверьте другой порт, IPv6 адаптера и актуальный адрес платы. Для диагностики загрузки предусмотрен UART 3,3 В, 1500000 8N1.

## Границы проекта

Загрузчик и FAT32 находятся на eMMC. Системный диск 512 МиБ разворачивается в RAM, каталог /flash/rw хранится на отдельном разделе ext4 476 МиБ. Остальное место не расширяется автоматически. Обновление RouterOS через интерфейс не проверено. Поддержка интерфейсов ядра неполная. Не рассчитывайте на полную совместимость всех служб.

Проверки без ISO запускаются командой `python3 -m unittest discover tests`. Тестовый драйвер SD используется только в QEMU.

FreeROS не связан с MikroTik. Проприетарные компоненты в Git не включены. Проект не предоставляет лицензию и не снимает ограничений пробной версии. До использования ознакомьтесь с [условиями MikroTik](https://mikrotik.com/software/legal), включая ограничения модификации и распространения. Сохранены уведомления в исходниках платы. Для ядра и производных изменений применяются [условия Linux](https://www.kernel.org/doc/html/latest/process/license-rules.html).
