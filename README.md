# Smart BS P4 — открытая прошивка (STM32F107 + HUB75 + RTL8201BL)

Разбор принципа работы и написание открытой (open-source) прошивки для
табло электронной очереди производства **Smart Business Solutions, модель P4**.

Цель — получить полный контроль над табло по сети: вывод произвольного
контента, встроенный веб-интерфейс и интеграция с Home Assistant, вместо
закрытой заводской прошивки.

# Используется ИИ-код!

## Состояние

- [x] Снят дамп заводской прошивки (256 КиБ), MCU идентифицирован как STM32F107.
- [x] Полностью восстановлена схема подключения панели (HUB75 64×32, 1/16 scan).
- [x] Восстановлено дерево тактирования (25 МГц HSE → 72 МГц SYSCLK).
- [x] Идентифицирован PHY Ethernet — Realtek **RTL8201BL** (MII, адрес MDIO 31).
- [x] Сетевой стек: lwIP 2.2.0 (raw API, `NO_SYS=1`) + драйвер ETH MAC.
- [x] Встроенный веб-интерфейс (одна страница, вшита в прошивку).
- [x] TCP-протокол управления (порт 2323) и HTTP API.
- [x] Анимации: текст, радуга, плазма, искры.
- [ ] Интеграция с Home Assistant (MQTT discovery).

## Возможности

- Произвольный UTF-8 текст на табло (кириллица поддерживается), цвет, фон,
  скорость прокрутки, заливка одним цветом.
- Четыре режима отображения: `static` (текст), `rainbow`, `plasma`, `sparkle`.
- Настройка по сети: встроенная веб-страница `http://192.168.0.8/` и
  простой строчный TCP-протокол на порту **2323**.
- Опрос состояния в JSON: `GET /api/status`.

## Адрес в сети

Прошивка пока использует статический адрес (DHCP не включён):

| Параметр | Значение |
| --- | --- |
| IP | `192.168.0.8` |
| Маска | `255.255.255.0` |
| Шлюз | `192.168.0.1` |
| MAC | `02:00:00:00:00:01` |

Порт Ethernet — 100 Мбит/с, полный дуплекс (автосогласование с коммутатором).

## Управление

### Веб-интерфейс

Открыть `http://192.168.0.8/`. На странице: текст, цвет, скорость прокрутки,
кнопки анимаций, кнопки «Отправить» и «Очистить», индикатор состояния сети.

### HTTP API

```sh
curl -X POST --data-binary "Добро пожаловать" http://192.168.0.8/api/text
curl -X POST --data-binary "00c8ff"          http://192.168.0.8/api/color
curl -X POST --data-binary "000000"          http://192.168.0.8/api/bg
curl -X POST --data-binary "40"              http://192.168.0.8/api/speed
curl -X POST --data-binary "rainbow"         http://192.168.0.8/api/effect
curl -X POST                                 http://192.168.0.8/api/clear
curl                                          http://192.168.0.8/api/status
```

Ответ `/api/status`:

```json
{"ip":"192.168.0.8","mac":"02:00:00:00:00:01","uptime":357,"link":1,
 "speed":40,"effect":"plasma","color":"#00c8ff","bg":"#000000","text":"Привет"}
```

### TCP-протокол (порт 2323)

Строчный, каждая команда завершается `\n`. Ответ — одна строка:
`OK`, `PONG`, `ERR <причина>` или строка `STATUS`.

| Команда | Действие |
| --- | --- |
| `TEXT <строка>` | вывести текст (UTF-8) |
| `COLOR <r> <g> <b>` | цвет текста, 0..255 |
| `BG <r> <g> <b>` | цвет фона |
| `FILL <r> <g> <b>` | залить экран цветом (без текста) |
| `SPEED <мс>` | шаг прокрутки, 10..1000 |
| `EFFECT <имя>` | `static` \| `rainbow` \| `plasma` \| `sparkle` |
| `CLEAR` | очистить экран |
| `STATUS` | состояние одной строкой |
| `PING` | ответ `PONG` |
| `HELP` | список команд |

Пример:

```sh
printf 'TEXT Привет\nEFFECT rainbow\nSTATUS\n' | nc 192.168.0.8 2323
```


## Аппаратная часть (кратко)

| Узел | Детали |
| --- | --- |
| MCU | STM32F107VCT6 (connectivity line, 256 КиБ flash, 64 КиБ SRAM) |
| Тактирование | HSE 25 МГц → 72 МГц SYSCLK |
| Дисплей | HUB75 RGB-матрица 64×32, 1/16 scan, 4 битплоскости (RGB444) |
| Ethernet | MII, PHY Realtek RTL8201BL, MDIO-адрес 31 |

Подробная карта выводов и описание железа — в [`docs/hardware.md`](docs/hardware.md).
Ход реверса заводской прошивки — в [`docs/reverse-engineering.md`](docs/reverse-engineering.md).

## Сборка и прошивка

Нужен тулчейн `arm-none-eabi-gcc` и `st-flash` (ST-Link).

```sh
cd firmware
make          # соберёт build/smartbs.bin
make flash    # прошьёт build/smartbs.bin на 0x08000000
make test     # модульные тесты (util/fmt) на хосте
make restore  # вернёт заводскую прошивку из ~/stm32_tablo/smart_bs_backup.bin
```

После прошивки табло поднимает сеть примерно за секунду и показывает адрес
`SMART BS 192.168.0.8`. Проверка: `ping 192.168.0.8`, затем откройте
`http://192.168.0.8/` в браузере.

## Сторонние зависимости

`third_party/` не включён в репозиторий (клонируется отдельно):

```sh
cd third_party
git clone --branch STABLE-2_2_0_RELEASE https://github.com/lwip-tcpip/lwip.git lwip
git clone https://github.com/firetechmlf/STM32F107_ETH_LwIP.git f107_lwip
git clone https://github.com/shenyiqun/STM32F10x_StdPeriph_Lib_V3.5.0.git stdperiph2
```

## Лицензия

[MIT](LICENSE).
