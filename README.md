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
- [x] Рабочий тестовый образ M0 (вывод цветовых полос/градиента) — см. `firmware/`.
- [x] Идентифицирован PHY Ethernet — Realtek **RTL8201BL** (MII, адрес MDIO 31).
- [ ] Сетевой стек (lwIP + ETH MAC) — в разработке.
- [ ] Веб-интерфейс и TCP-протокол управления.
- [ ] Интеграция с Home Assistant (MQTT discovery).

## Аппаратная часть (кратко)

| Узел | Детали |
| --- | --- |
| MCU | STM32F107VCT6 (connectivity line, 256 КиБ flash, 64 КиБ SRAM) |
| Тактирование | HSE 25 МГц → 72 МГц SYSCLK |
| Дисплей | HUB75 RGB-матрица 64×32, 1/16 scan, 4 битплоскости (RGB444) |
| Ethernet | MII, PHY Realtek RTL8201BL, MDIO-адрес 31 |

Подробная карта выводов и описание железа — в [`docs/hardware.md`](docs/hardware.md).
Ход реверса заводской прошивки — в [`docs/reverse-engineering.md`](docs/reverse-engineering.md).

## Сборка и прошивка (тест M0)

Нужен тулчейн `arm-none-eabi-gcc` и `st-flash` (ST-Link).

```sh
cd firmware
make          # соберёт test.bin
make flash    # прошьёт test.bin на 0x08000000
make restore  # вернёт заводскую прошивку из ~/stm32_tablo/smart_bs_backup.bin
```

Ожидаемый результат на исправной панели: сверху 8 вертикальных цветовых
полос (красный, зелёный, синий, жёлтый, пурпурный, голубой, белый, чёрный),
снизу — плавный градиент по палитре из 256 цветов.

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
