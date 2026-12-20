# nir-messenger

Мини-мессенджер для НИР «Защита метаданных (размер и время) в мессенджерах».
Сервер-ретранслятор и консольный клиент на C++23, TLS 1.3 (OpenSSL 3.5),
пять режимов защиты трафика M0–M4.


## Сборка и тесты

```bash
cmake --preset asan
cmake --build --preset asan
ctest --preset asan
```

Или: `./scripts/build.sh` (по умолчанию пресет `asan`,
также есть `debug` и `release`).


## Запуск

```bash
./scripts/gen_cert.sh
./build/asan/src/server/nir_server config/m0.conf
./build/asan/src/client/nir_client alice config/m0.conf
./build/asan/src/client/nir_client bob config/m0.conf
```

Сервер и оба клиента запускаются в разных терминалах с одним и тем же
файлом конфигурации

## Команды клиента

| Команда | Что делает |
|---------|------------|
| `текст` | отправить текстовое сообщение |
| `//текст` | отправить текст, который начинается с `/` |
| `/typing` | «собеседник печатает» |
| `/photo путь` | отправить фото |
| `/file путь` | отправить файл |
| `/voice N` | голосовое на N секунд (1–60) |
| `/help` | список команд |
| `/quit` | выход |

## Режимы

| Файл | Режим | Что делает |
|------|-------|------------|
| `config/m0.conf` | M0 | без защиты |
| `config/m1-block512.conf` | M1 | дополнение до кратного 512 байт |
| `config/m2-t100.conf` | M2 | отправка по тактам 100 мс |
| `config/m3-poisson5.conf` | M3 | фиктивные кадры, поток Пуассона, 5 в секунду |
| `config/m4.conf` | M4 | все кадры 16384 байта, 5 кадров каждые 100 мс |

Параметры конфигурации: `host`, `port`, `cert`, `key`, `ca`, `log_dir`,
`recv_dir`, `auto_read`, `mode`, `padder`, `B`, `T`, `k`, `dummy`,
`lambda`, `seed`.

## Журналы

| Файл | Кто пишет | Содержимое |
|------|-----------|------------|
| `logs/labels_<имя>.csv` | клиент | истинные метки сообщений: `ts_us,msg_id,class,frames,bytes` |
| `logs/server.csv` | сервер | каждый кадр: `ts_us,conn,name,dir,type,msg_id,seq,payload_len,frame_len,record_len` |
| `logs/metrics_*.csv` | оба | кадры, байты, накладные расходы, задержка |

Принятые фото и файлы сохраняются в `recv/`.
