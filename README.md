# Firmware Aforo y Ambiente — SelfIQ

Firmware del módulo de **control de aforo y monitoreo ambiental** del sistema SelfIQ.

Este repositorio contiene exclusivamente el firmware correspondiente al módulo basado en:

- ESP32-C3 (tarjeta SuperMini)
- Sensor de presencia y posicionamiento HLK-LD2450
- Sensor de temperatura y humedad DHT11
- Medición de batería mediante ADC1 y divisor resistivo, incorporada en el código local actual

El propósito del módulo es contabilizar entradas y salidas para estimar el aforo dentro del establecimiento, además de registrar temperatura y humedad. El proyecto toma como referencia **PROY-NOM-011-SSPC-2025**; este firmware por sí solo no acredita cumplimiento normativo.

Los datos obtenidos son procesados localmente y enviados mediante MQTT hacia el gateway Raspberry Pi Zero 2 W.

---

## Descripción

Este módulo forma parte de la capa IoT local del sistema SelfIQ.

La ESP32-SUPERMINI se encarga de recibir información de dos sensores:

### HLK-LD2450

Sensor utilizado para:

- detectar presencia;
- identificar objetivos dentro de su rango;
- apoyar el conteo de personas;
- obtener información relacionada con la posición de los objetivos detectados.

El sensor puede detectar hasta tres personas simultáneamente.

### DHT11

Sensor utilizado para monitorear:

- temperatura;
- humedad relativa.

La información obtenida de ambos sensores es procesada localmente antes de publicarse mediante MQTT.

---

## Función dentro de la arquitectura

Este dispositivo no se comunica directamente con Internet.

El flujo general del módulo es:

```text
 ┌─────────────────┐
 │  HLK-LD2450     │
 │ Presencia/Aforo │
 └────────┬────────┘
          │
          │
          ▼
 ┌───────────────────┐
 │ ESP32-SUPERMINI   │
 │                   │
 │ Procesamiento     │
 │ local             │
 └─────────┬─────────┘
           ▲
           │
 ┌─────────┴─────────┐
  │      DHT11        │
 │ Temp. / Humedad   │
 └───────────────────┘
           │
           │ MQTT
           ▼
 ┌───────────────────┐
 │ Raspberry Pi      │
 │ Zero 2 W          │
 │                   │
 │ Mosquitto         │
 │ SQLite            │
 │ Gateway Edge      │
 └─────────┬─────────┘
           │
           │ HTTPS / TLS
           ▼
       Backend Cloud

El ESP32 se comunica con el gateway local, no directamente con el backend ni con InfluxDB. La Raspberry Pi gestiona el enlace con la nube.

## Proyecto y compilación

El proyecto ESP-IDF está en `firmware_aforo_tmp_26-2/`; su punto de entrada es `main/main.c`. Se utiliza ESP-IDF 6.0.2 con destino `esp32c3`.

Desde la raíz de este repositorio:

```bash
cd firmware_aforo_tmp_26-2
. "$IDF_PATH/export.sh"
idf.py build
```

Para actualizar una tarjeta conectada por USB:

```bash
idf.py -p /dev/ttyACM0 flash
```

Sustituir el puerto por el asignado al dispositivo. El monitor serial es opcional durante desarrollo:

```bash
idf.py -p /dev/ttyACM0 monitor
```

**No ejecutar `erase-flash` ni cambiar el target para una actualización normal.** NVS conserva credenciales, identidad y contadores; el flasheo normal con la tabla de particiones existente permite preservarlos. No modificar archivos generados en `build/` ni dependencias en `managed_components/`.

## Funcionamiento del nodo

1. Inicializa NVS y las tareas de sensores.
2. Recupera las credenciales disponibles y busca conexión Wi-Fi.
3. Si faltan credenciales MQTT, intenta acceder al AP de aprovisionamiento del gateway.
4. Obtiene credenciales MQTT del nodo mediante el protocolo TCP local del gateway.
5. En la red normal descubre el broker por mDNS; en el AP utiliza la dirección local configurada.
6. Publica eventos MQTT y continúa los ciclos de recuperación de conexión sin borrar automáticamente NVS.

La entrega de credenciales requiere que el gateway tenga habilitado el flujo de aprovisionamiento correspondiente. No publicar contraseñas, certificados privados ni contenidos de NVS en capturas o commits.

## Lecturas publicadas

El tipo de módulo es `capacity_atmosphere`.

| `event_type` | Significado | Generación en el código actual |
| --- | --- | --- |
| `occupancy` | Aforo estimado acumulado, no objetivos instantáneos del radar | Justo antes del envío MQTT, cada 15 s |
| `entries` | Contador acumulado de entradas | Mismo reporte de 15 s |
| `exits` | Contador acumulado de salidas | Mismo reporte de 15 s |
| `entry` | Cruce de entrada detectado, valor 1 | Callback de cruce |
| `exit` | Cruce de salida detectado, valor 1 | Callback de cruce |
| `temperature` | Temperatura en °C | DHT11: pausa de 15 s entre ciclos y hasta 3 intentos de lectura |
| `humidity` | Humedad relativa en % | Mismo ciclo del DHT11; solo se publica tras lectura correcta |
| `battery_pct` | Porcentaje aproximado de batería | Tarea local de batería: pausa de 60 s entre ciclos |
| `voltage_mv` | Voltaje estimado de batería en mV | Mismo ciclo de batería |

Los periodos de las tareas no garantizan la misma cadencia de recepción en el broker: influyen la lectura, la conexión y la cola de envío. La tarea de batería está incorporada al código local; esto no acredita que esa versión esté flasheada ni que el circuito ADC esté montado.

El conteo UART sigue siendo continuo: **15 s es el intervalo de envío, no de
detección**. Las siete lecturas periódicas conservan solo su último valor pendiente
(con un nuevo `event_id` al actualizarlo); no son un histórico de cada muestra.
Tienen espacios propios, separados de los 64 disponibles para eventos de cruce.
Los cruces se conservan individualmente hasta ACK; se reintentan en el siguiente
envío de 15 s. La cola es RAM y finita: un reinicio pierde pendientes y más de 64
cruces sin ACK pueden rechazar eventos nuevos, con aviso visible. Los contadores
locales en NVS siguen conservándose y se vuelven a reportar tras reconectar.

La app móvil consulta el aforo cada 5 s tras finalizar la petición anterior,
mientras está activa. Los ciclos no están sincronizados: las esperas nominales
pueden sumar hasta unos 25 s (15 s del nodo, 5 s del gateway y 5 s de la app),
más procesamiento, red y disponibilidad de la escritura en InfluxDB. No es un
límite garantizado, especialmente con errores o cola pendiente. En el backend configurar
`INFLUXDB_OCCUPANCY_STALE_SECONDS=90` si la instalación fijaba explícitamente el
antiguo umbral de 20 s. No desactivar TLS ni borrar NVS para aplicar este cambio.

### Conteo de aforo

El LD2450 se lee por UART a 256000 baudios, 8N1. El firmware filtra objetivos por una ROI y sigue sus posiciones para detectar cruces de la línea de puerta. La geometría y orientación del montaje afectan el resultado; consultar también el [README del driver](firmware_aforo_tmp_26-2/main/modules/HLK-LD2450/README.md).

- Entradas, salidas y aforo se guardan por separado en NVS y se recuperan al iniciar.
- Una salida incrementa `exits`, pero el aforo no disminuye por debajo de cero.
- Por ello, no debe asumirse que `occupancy == entries - exits` en cualquier historial.
- El radar admite hasta tres objetivos por trama; eso no limita el aforo acumulado del establecimiento a tres personas.
- Las coordenadas y tramas UART internas no aparecen en los payloads de ejemplo de telemetría; no confundir los contadores con posiciones medidas.

### Ajustar la cantidad real sin borrar el equipo

El comando `aforo.adjust` permite establecer el aforo actual (0–100) conservando
entradas/salidas, Wi-Fi e identidad. Se ejecuta en la tarea del radar, se guarda
en NVS y responde en `capacity_atmosphere/command/ack` solo después de confirmar
la escritura. El gateway liga la orden a boot, UUID y un deadline corto; el nodo
rechaza comandos retained, fragmentados, vencidos o de otro arranque. Duplicados
no reaplican el ajuste tras nuevos cruces. No es el borrado de identidad de
`control/command` ni un reinicio de la placa.

Requiere actualizar también backend, servicio RPI y app móvil. La ficha de aforo
ofrece confirmación explícita antes de establecer la cantidad real. Si no hay ACK,
consultar el aforo antes de repetir. El ajuste no corrige errores de montaje o ROI.
Al primer guardado se migran los contadores escalares antiguos a un blob NVS
único, sin ponerlos en cero.

Prueba del protocolo, persistencia, duplicados, fallo NVS y migración (host):

```bash
cd firmware_aforo_tmp_26-2
python3 -m unittest discover -s main/tests -p 'test_aforo_adjustment.py' -v
```

### DHT11 y batería: conexiones del código local

| Función | Configuración actual | Archivo |
| --- | --- | --- |
| Datos DHT11 | GPIO 7; se recomienda pull-up externo en DATA | `main/modules/DHT11/dht11_lib.h` |
| Lectura de batería | GPIO 0, ADC1; divisor previsto de 100 kΩ / 100 kΩ, factor 2 | `main/modules/BATTERY/battery_lib.h` |
| Conversión de batería | Promedio de muestras calibradas y curva aproximada Li-ion de 3200–4200 mV | `main/modules/BATTERY/battery_lib.c` |
| Aviso de batería baja | Advertencia en el log local cuando el porcentaje es menor de 20 % | `main/modules/BATTERY/battery_lib.c` |

Estos valores describen el código del árbol de trabajo, no una verificación del cableado físico. El GPIO del DHT11 puede diferir de versiones anteriores del montaje.

**Seguridad de batería:** no conectar la batería directamente al ADC ni medir la salida regulada de 5 V como si fuera la celda. Verificar el divisor, GND común, límites eléctricos del ADC y configuración real del conjunto de celdas antes de energizar. La curva implementada corresponde al voltaje de una celda Li-ion; no sirve sin adaptación para celdas en serie. El porcentaje es orientativo, no una medición de autonomía ni un circuito de protección o carga.

## Verificación sin conexión USB

Cuando el nodo funciona con pilas o fuente externa, no es necesario disponer de su log serial. Desde la Raspberry Pi por SSH:

```bash
mosquitto_sub -h localhost -t 'selfiq/+/+/capacity_atmosphere/#' -v
```

Usar el acceso autorizado si el broker exige autenticación. El comando se ejecuta contra el broker local del gateway, no contra el ESP32. Evitar incluir credenciales en capturas.

Para observar el servicio del gateway:

```bash
sudo journalctl -u selfiq.service -f -o short-iso
```

Para consultar un intervalo reciente:

```bash
sudo journalctl -u selfiq.service --since "10 minutes ago" -o short-iso --no-pager
```

### Tópicos y payload

El tópico base operativo tiene esta forma:

```text
selfiq/{branch_id}/{node_id}/capacity_atmosphere
```

| Sufijo | Evidencia observable |
| --- | --- |
| `/status` | Estado comunicado, por ejemplo `online` |
| `/telemetry` | Evento publicado por el nodo |
| `/ack` | Identificador de evento confirmado por el flujo del gateway |

Ejemplo real de telemetría recibido durante las pruebas:

```json
{"event_id":"esp-e072a16ccf9c-e00bac3bb27f98e0-000003d4","event_type":"temperature","uptime_ms":992920,"data":{"value":24.1000004}}
```

En esa sesión también se observaron `occupancy=2`, `entries=7`, `exits=6` y `humidity=17`. Son valores de una prueba, no parámetros de configuración ni valores esperados para todas las instalaciones. La temperatura del ejemplo se presenta como 24.1 °C; los decimales adicionales no indican precisión real del sensor.

`uptime_ms` indica tiempo de operación del nodo, no fecha de calendario. Comprobar eventos nuevos mediante sus identificadores y tiempos crecientes; un estado retenido `online` por sí solo no acredita actividad reciente.

### Comprobación funcional

1. Encender el nodo y observar publicaciones nuevas del nodo correcto.
2. Registrar los contadores iniciales.
3. Realizar un paso de entrada y otro de salida con orientación y montaje conocidos.
4. Comparar cambios en `entries`, `exits` y `occupancy` con los pasos realizados; revisar también los eventos `entry` y `exit`.
5. Comprobar temperatura y humedad; para evaluar exactitud usar instrumentos de referencia junto al sensor.
6. Si está instalada y flasheada la medición de batería, comprobar `battery_pct` y `voltage_mv` contra una medición real del conjunto.
7. Consultar la base de datos y correlacionar `event_id`, nodo y valor para acreditar persistencia.

Una publicación MQTT o su `/ack` no demuestra por sí sola almacenamiento en la nube. El mensaje del servicio `[INFLUX] … eventos resueltos (enviados o rechazados por registro)` también incluye rechazos. Para la sesión documentada se verificó persistencia mediante exportaciones de la base de datos: 42 registros de temperatura (18.2–24.1 °C) y 367 de aforo (valor 2), con coincidencias de `event_id` respecto a MQTT. Esto acredita esas series, no exactitud del conteo físico ni persistencia de la nueva telemetría de batería.

## Diagnóstico rápido

| Situación | Qué revisar |
| --- | --- |
| No aparecen eventos | Alimentación, acceso al broker correcto, aprovisionamiento, identidad y log del gateway |
| `online` pero sin lecturas nuevas | Estado retenido, identificadores repetidos, conexión y cola del nodo |
| Faltan temperatura y humedad | GPIO configurado, conexión DATA, pull-up y lectura del DHT11; no sustituir por cero |
| Conteo incorrecto | Estado inicial, altura, inclinación, ROI y sentido de cruce; contrastar con pasos controlados |
| Faltan eventos de batería | Versión flasheada, circuito divisor y calibración ADC; la tarea termina si falla su inicialización |
| Se observan ACK pero faltan datos en la nube | Consultar registros de sincronización y la base de datos; no dar por persistido solo por el ACK |

Este README documenta el firmware y los cambios locales presentes. Las comprobaciones físicas, de precisión y de autonomía deben registrarse por separado con evidencia real.
