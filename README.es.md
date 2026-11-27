# BM-DOS

**DOSBox sobre Raspberry Pi sin sistema operativo.**

por [@mmoroca](https://github.com/mmoroca) y [arena.ai](https://arena.ai), 2026

![BM-DOS arrancando en el prompt de DOSBox](images/bm-dos.png)

BM-DOS convierte una Raspberry Pi en una máquina DOS de la época. No hay Linux, ni
escritorio, ni gestor de ventanas: la Pi arranca directamente en el intérprete de
comandos de DOS, y los programas de MS-DOS funcionan. El mismo árbol de fuentes
compila para la Pi 3, la familia Pi 4 (incluidas la 400 y la CM4) y la Pi 5.

---

## Índice

- [Qué es](#qué-es)
- [Hardware](#hardware)
- [Inicio rápido](#inicio-rápido)
- [Entorno de compilación](#entorno-de-compilación)
- [Compilar desde cero](#compilar-desde-cero)
- [Ponerlo en una tarjeta](#ponerlo-en-una-tarjeta)
- [Configuración: `boot.conf`](#configuración-bootconf)
- [Configuración: `cmdline.txt`](#configuración-cmdlinetxt)
- [Configuración: `config.txt` y `dosbox.conf`](#configuración-configtxt-y-dosboxconf)
- [MIDI con SoundFont](#midi-con-soundfont)
- [Imágenes de CD y de disquete (`IMGMOUNT`)](#imágenes-de-cd-y-de-disquete-imgmount)
- [Teclas](#teclas)
- [El panel de estado](#el-panel-de-estado)
- [Red (IPX)](#red-ipx)
- [Cómo funciona](#cómo-funciona)
- [Pruebas](#pruebas)
- [Problemas típicos](#problemas-típicos)
- [Estructura del repositorio](#estructura-del-repositorio)
- [Licencia](#licencia)
- [Créditos](#créditos)
- [Agradecimientos](#agradecimientos)

---

## Qué es

Una Raspberry Pi arranca el entorno **Circle** (bare metal: sin sistema operativo), que levanta el
framebuffer, el USB, la tarjeta SD y un dispositivo de audio. Sobre eso corre
**DOSBox-core** - el fork libretro de DOSBox - gobernado por un frontend escrito
para este port. La imagen del núcleo es un único `kernel8-rpi4.img` de unos 4 MB.

Lo que funciona hoy:

| Función | Estado |
|---|---|
| Intérprete de DOS, unidades `C:`/`D:` desde la tarjeta | funciona |
| `dosbox.conf` leído de la tarjeta, `[autoexec]` respetado | funciona |
| Modos de texto y gráficos VGA, escalado y relación de aspecto | funciona |
| Sound Blaster, Adlib, altavoz del PC (HDMI o jack de 3,5 mm) | funciona |
| Recompilador dinámico (JIT), seleccionable desde `dosbox.conf` | funciona |
| Teclado, ratón y mandos USB (HID) | funciona |
| Governor del reloj ARM, 600 MHz en el prompt de DOS | funciona |
| Panel de estado, capturas de pantalla, apagado seguro | funciona |
| MIDI con SoundFont (`.sf2`) sobre MPU-401 | funciona |
| MT-32 / MT-32 ROM | no implementado (no hay emulación de MT-32 sin sistema operativo) |
| Imágenes de CD y de disquete en la tarjeta (`IMGMOUNT`) | funciona |
| Unidad de CD-ROM física, red, IPX, módem | no implementado |
| Voodoo / 3dfx | no implementado |

La máquina emulada es un 486DX2-66 (23880 ciclos) salvo que `dosbox.conf` diga
otra cosa.

## Hardware

Cualquier Raspberry Pi desde la 3 en adelante, y los modelos posteriores en la
medida en que Circle los soporte. La placa se elige al compilar con `RASPPI`, y el
mismo árbol de fuentes cubre todas:

| `RASPPI` | Placas | Imagen del núcleo |
|---|---|---|
| `3` | Pi 3, Pi 3+, Zero 2 W | `kernel8.img` |
| `4` | **por defecto**: Pi 4, Pi 400, CM4, CM5 | `kernel8-rpi4.img` |
| `5` | Pi 5 | `kernel_2712.img` |

El mínimo es una placa con 1 GB de RAM; 2 GB o más es cómodo, porque el
framebuffer y la memoria del emulador salen del mismo montón.

Aparte de la placa:

* Tarjeta microSD de 2 GB o más, FAT32, una sola partición. **Una vez escrita la
  tarjeta es FAT32 corriente**, así que los juegos, `dosbox.conf` y `boot.conf` se
  editan desde cualquier ordenador - Windows, macOS o Linux - sin herramientas
  especiales. El anfitrión Linux sólo hace falta para *compilar* el núcleo y para
  *escribir* la tarjeta la primera vez.
* Pantalla HDMI y teclado USB. Ratón y mando son opcionales.
* No hace falta ventilador: el governor mantiene el SoC a 600 MHz siempre que no
  se esté emulando nada.

Probado en una **Raspberry Pi 400** con una pantalla HDMI de 1080p.

## Inicio rápido

Si la máquina ya está preparada:

```bash
make                       # compila kernel8-rpi4.img
make card-check            # muestra qué cambiaría en la tarjeta, sin escribir
make card-update           # escribe en una tarjeta que ya arranca, conservando dos/
```

Desde un checkout vacío, la secuencia completa está en [Compilar desde
cero](#compilar-desde-cero). Lleva entre 30 y 90 minutos, la mayor parte
compilando libc++.

## Entorno de compilación

### Anfitrión

Una máquina Linux x86_64. Probado en CachyOS/Arch; los comandos de Debian/Ubuntu
van al lado.

| Paquete | Para qué |
|---|---|
| `git` | traer Circle, circle-stdlib y DOSBox-core |
| `make` | la compilación |
| `python3` | el check de listas de fuentes y los tests generados |
| `mtools`, `dosfstools` | escribir la tarjeta FAT32 |
| `parted` | particionar la tarjeta |
| `curl` | descargar el toolchain |

```bash
# Arch / CachyOS
sudo pacman -S --needed base-devel git python mtools dosfstools parted curl

# Debian / Ubuntu
sudo apt install build-essential git python3 mtools dosfstools parted curl
```

Unos 8 GB de disco para los árboles de compilación y el toolchain.

### Toolchain cruzado

**Arm GNU Toolchain para el objetivo AArch64 ELF bare metal (sin sistema operativo)**, prefijo
`aarch64-none-elf-`, versión **15.2 o superior**. No es negociable: el libc++ que
compila circle-stdlib usa builtins del compilador (`__is_array`, `__has_feature`,
`__builtin_operator_new`) que GCC 13 y 14 no tienen, y la compilación muere miles
de líneas dentro de libc++ con errores que parecen una librería rota.

Desde <https://developer.arm.com/downloads/-/arm-gnu-toolchain-downloads>, o:

```bash
mkdir -p opt && cd opt
curl -LO https://developer.arm.com/-/media/Files/downloads/gnu/15.2.rel1/binrel/arm-gnu-toolchain-15.2.rel1-x86_64-aarch64-none-elf.tar.xz
tar -xf arm-gnu-toolchain-15.2.rel1-x86_64-aarch64-none-elf.tar.xz
```

Vive **dentro del proyecto**, en `opt/`, que está en `.gitignore`. No se escribe
nada en `$HOME` ni se toca `$PATH`: el `Makefile` pone
`opt/arm-gnu-toolchain-*/bin` delante para su propia invocación, y `make version`
dice qué compilador está usando. Para usar un toolchain de otro sitio:

```bash
make TOOLCHAIN_DIR=/ruta/con/arm-gnu-toolchain-*
```

**No** uses el paquete `gcc-aarch64-linux-gnu` ni el `aarch64-none-elf-gcc` de la
mayoría de las distribuciones: son GCC 13/14 y la compilación falla.

## Compilar desde cero

```bash
git clone https://github.com/mmoroca/baremetaldos.git
cd baremetaldos          # el directorio se llama como el repositorio
chmod +x scripts/*.sh scripts/hostcheck/*.sh
```

El `chmod` no es opcional y conviene saber por qué: git sólo conserva el bit de
ejecución en los ficheros con los que se guardó, y una copia que lo haya perdido
produce scripts que contestan `Permission denied` - o, en un sistema de ficheros
que no guarda ese bit, scripts que no arrancan. Hacerlo una vez después de clonar
no cuesta nada y elimina una clase de fallos confusos.

**1. Traer y compilar Circle, newlib y libc++** (30-60 minutos, la parte larga):

```bash
./scripts/setup.sh              # Pi 3, familia Pi 4 o Pi 5 segun RASPPI, por defecto 4
RASPPI=3 ./scripts/setup.sh     # Pi 3 / Zero 2 W
RASPPI=5 ./scripts/setup.sh     # Pi 5
```

El script comprueba el toolchain, clona `circle-stdlib` con sus submódulos en
`third_party/`, lo configura con libc++, un núcleo de 64 MB y soporte
multinúcleo, y lo compila. Si falta el toolchain, imprime los dos comandos que lo
descargan en `opt/` y se detiene.

**2. Traer DOSBox-core** en la revisión fijada:

```bash
make fetch
make check-rev        # confirma la revisión que espera el port
```

**3. Compilar la imagen del núcleo:**

```bash
rm -rf build
make -j"$(nproc)"
```

El resultado es `kernel8-rpi4.img` en la raíz (con `RASPPI=3` es `kernel8.img`, con
`RASPPI=5` es `kernel_2712.img`). `make version` imprime el sello de la
instantánea, el hash del Makefile y el estado de `third_party/`.

Para el jack de 3,5 mm en lugar del audio por HDMI:

```bash
make AUDIO_DEVICE=pwm
```

### El ARM stub de la Pi 4

En una Pi 4, Circle necesita `armstub8-rpi4.bin` junto a `config.txt`.
`make-sd.sh` descarga el firmware, compila el stub y lo copia, así que una tarjeta
escrita con ese script no necesita nada más. Si estás montando la tarjeta a mano:

```bash
make -C third_party/circle-stdlib/libs/circle/boot armstub64
cp third_party/circle-stdlib/libs/circle/boot/armstub8-rpi4.bin sd/
```

## Ponerlo en una tarjeta

Dos caminos, y el orden importa: **primero se escribe una tarjeta desde cero, y
después se actualiza** sin destruir nada. Los dos necesitan la tarjeta insertada
en el ordenador y **montada** - los scripts aceptan un dispositivo de bloque
(`/dev/sdX`) o un punto de montaje, y en Windows se usa una herramienta como
Rufus, balenaEtcher o Win32DiskImager para la primera escritura.

> **Averigua primero qué dispositivo es.** `/dev/sdX` en los comandos de abajo es
> la tarjeta, no el disco duro. `lsblk` (Linux) o `diskutil list` (macOS) antes,
> siempre; una letra equivocada aquí destruye el disco equivocado.

### 1. Una tarjeta desde cero

**Destructivo: particiona y formatea el dispositivo.** Por eso no es un objetivo de
`make`: así nunca queda a una pulsación de `make`.

```bash
./scripts/make-sd.sh --stage ./sdcard     # preparar el árbol primero, mirarlo
sudo ./scripts/make-sd.sh /dev/sdX        # y luego escribirlo en la tarjeta
```

`--stage` merece el paso extra: deja en un directorio local exactamente los
ficheros que necesita una tarjeta, para revisarlos antes de particionar nada.

El script particiona la tarjeta como **una única partición FAT32**, copia el
núcleo, los ficheros del firmware y el contenido de `sd/`, y la deja lista para
arrancar. El reparto es:

```
/            boot.conf, config.txt, cmdline.txt, kernel8-rpi4.img, firmware
/dosbox/     dosbox.conf
/dos/        juegos y programas - vacío; los pones tú
```

Se desmonta la tarjeta, se pone en la Pi y se enciende. El emulador arranca en el
prompt `C:`.

### 2. Una tarjeta que ya arranca

Es el camino de cada día cuando se ha compilado un núcleo nuevo. Sustituye el
núcleo, añade lo que falte y **nunca borra** `dos/`, `dosbox/saves` ni nada
editado a mano:

```bash
make card-check      # imprime el plan, no escribe nada
make card-update     # lo hace
```

o directamente, con la tarjeta montada:

```bash
sudo ./scripts/update-sd.sh /dev/sdX
sudo ./scripts/update-sd.sh --dry-run /dev/sdX
./scripts/update-sd.sh --stage ./sdcard     # preparar un directorio
```

Una tarjeta puede llevar además el kernel de **todas** las placas: `config.txt`
elige uno por modelo, así que una sola tarjeta arranca en Pi 3, Pi 4 y Pi 5 si los
tres kernels están en la raíz. El script copia por defecto el de la placa con la
que se compiló, y copia una lista si se le pasa `KERNELS`:

```bash
RASPPI=4 KERNELS="kernel8.img kernel8-rpi4.img kernel_2712.img" \
    ./scripts/make-sd.sh --stage ./sdcard
```

Cada kernel tiene que existir en el árbol, y cada uno tiene que venir de una
compilación de su propia placa: Circle es específico de placa en tiempo de
compilación (`-DRASPPI` y `-mcpu` salen de `Rules.mk`, y el `configure -r` de
`circle-stdlib` decide lo mismo en `Config.mk`), así que una compilación no puede
producir el kernel de otra placa. El script comprueba que cada línea `kernel=` de
`config.txt` nombre un fichero que esté en la tarjeta.

### 3. A partir de ahí, cualquier ordenador sirve

La tarjeta es FAT32 corriente, sin estructura especial, así que una vez escrita se
edita desde **cualquier** máquina - Windows, macOS o Linux:

* `boot.conf`, `config.txt` y `cmdline.txt` están en la raíz y son texto;
* `dosbox.conf` es texto en `/dosbox/`, y su sección `[autoexec]` es donde se
  montan las unidades;
* los juegos y programas son ficheros y directorios en `/dos/`, y se copian como
  cualquier otro fichero.

Para nada de eso hace falta un anfitrión Linux, ni el toolchain, ni los scripts. La
máquina Linux sólo se necesita para compilar el núcleo y para escribir una tarjeta
la primera vez.

## Configuración: `boot.conf`

`/boot.conf`, en la primera partición de la tarjeta, guarda los ajustes que
pertenecen al **port** y no a DOSBox. Lo lee el propio núcleo, antes de montar
nada, y por eso es un fichero aparte: el modo de pantalla tiene que estar elegido
antes de que exista el framebuffer, y `dosbox.conf` lo parsea DOSBox mucho
después.

El formato es una línea `clave = valor`, `#` empieza un comentario, las claves
desconocidas se ignoran **y se avisan en el log**, y que el fichero no exista no
es un error: todo valor tiene un defecto. Un fichero mal escrito no puede impedir
que la placa arranque; es deliberado.

### `display = ANCHOxALTO`

**Este es el valor que los scripts leen de este fichero**, y depende de en qué placa
esté la tarjeta. Lo que hace es poner `width=` / `height=` en `cmdline.txt` cuando se
hace o se actualiza una tarjeta - y el que decide de verdad es `cmdline.txt`, ver la
nota de abajo y [Configuración: `cmdline.txt`](#configuración-cmdlinetxt). El framebuffer es donde se convierte y se copia la salida de DOSBox, así
que el coste por frame es proporcional a esto y no al tamaño de la pantalla
emulada: cada píxel de más se paga en cada frame, y en las placas pequeñas es ahí
donde se va la tasa de refresco.

| Placa | Empieza por | Por qué | Puede subir a |
|---|---|---|---|
| **Pi 3** | **`800x600`** | el límite es la CPU, no la pantalla: 800x600 son 0,48 M píxeles a convertir por frame frente a los 0,92 M de 1280x720 | 1024x768 si los juegos son ligeros |
| **Pi 4** | **`800x600` a `1280x720`** | 1280x720 es 1,5x exacto en 1080p (~55 MB/s a 60 Hz); empieza en 800x600 si la máquina emulada es un 486 rápido o un Pentium | 1920x1080 con una máquina ligera |
| **Pi 5 y posteriores** | **`1280x720` en adelante** | hay margen para la copia; coge los píxeles | 1920x1080 |

Los otros dos valores existen por algo:

| Valor | Cuándo |
|---|---|
| `1920x1080` | nativo en una pantalla 1080p; el máximo de píxeles a copiar |
| `1024x768` | monitores 4:3 y juegos de la era VGA |
| `640x480` | VGA exacto, un píxel de salida por píxel emulado, sin escalador |

Si el modo se rechaza, se prueba el siguiente hacia abajo automáticamente, así que
un valor no soportado no puede dejar una pantalla negra.

> **`cmdline.txt` manda.** Circle crea su propia consola antes de que este port cree
> la suya, y su tamaño sale de `width=` / `height=` en `cmdline.txt`, no de aquí. Dos
> geometrías distintas son un cambio de modo en caliente, que es lo que dejaba la
> pantalla llena de basura. Así que gana la consola: el port se adapta a lo que
> `cmdline.txt` le dio y, si esta línea dice otra cosa, **arranca igual** y el panel
> dice qué fichero se usó - ver [Configuración: `cmdline.txt`](#configuración-cmdlinetxt).
> Los scripts escriben esta línea en `cmdline.txt` al construir la tarjeta, que es
> por lo que sigue teniendo sentido editarla aquí y relanzar
> `scripts/update-sd.sh`; para una tarjeta que ya existe, el que manda es el otro.

> **Nota sobre el ancho del panel de estado.** El panel ocupa 118 caracteres en su
> estado típico y hasta 133 con todos los campos al máximo, que son 1064 píxeles a
> 8 px por carácter. En un modo más estrecho de 1088 se recortan los campos de la
> derecha, y el último es `drop`. Usa 1280x720 o más para ver la línea entera.

### `cpu_max_mhz = N`

El techo que puede usar el governor del reloj, en MHz. El governor tiene tres
niveles propios - 600 en el prompt de DOS, 1500 para los ciclos por defecto de
DOSBox, 2000 sólo cuando los frames no caben - y esto limita la parte alta de ese
rango. `0` (por defecto) deja que el firmware decida lo que la placa puede hacer.
Es un techo, no una velocidad fija: el governor sigue bajando a 600 cuando no hay
nada que ejecutar.

### Elegir la velocidad de la CPU emulada (ciclos)

`display` decide el coste de *dibujar*; `cycles` decide el coste de *emular*. Son
los dos números que marcan la diferencia entre un juego que va y uno que da
saltos, y están en ficheros distintos.

La velocidad de la máquina emulada es `cycles` en `dosbox/dosbox.conf`:

```ini
cycles=fixed 24000     # 24000 = un 486DX2-66 (ver la tabla de abajo)
cycleup=2000           # Ctrl+F11 y Ctrl+F12 lo mueven en este paso
cycledown=2000
```

El valor que se entrega es 24000, un 486DX2-66, y `cycleup`/`cycledown` son 2000
para que una pulsación sea más o menos una generación de máquina. La tarjeta lleva
un valor por defecto; el valor en marcha se puede ajustar **de forma fina** sin
tocar ningún fichero:

- **Ctrl+F11 / Ctrl+F12** cambian los ciclos con la máquina en marcha, en pasos de
  `cycleup` / `cycledown` (2000 con el fichero que se entrega). Encuentra el número
  bueno en el panel y luego escríbelo en `dosbox.conf` para que sobreviva al
  reinicio.
- `config -set cycles=...` desde el prompt de DOS también funciona, y el core
  considera autoritativo un cambio hecho después del arranque.

Ciclos objetivo según la CPU emulada:

| CPU emulada | MHz | cycles |
|---|---|---|
| 386DX | 25 | 4595 |
| 386DX | 33 | 6075 |
| 486DX | 33 | 12019 |
| 486DX2 | 66 | 23880 |
| 486DX4 | 100 | 33445 |
| 486DX5 | 133 | 47810 |
| Pentium | 60 | 31545 |
| Pentium | 66 | 35620 |
| Pentium | 75 | 43500 |
| Pentium | 90 | 52000 |
| Pentium | 100 | 60000 |
| Pentium | 120 | 74000 |

Cómo usarla: elige la máquina que espera el juego, pon `cycles` cerca de esa cifra
y ajusta con Ctrl+F11/F12 hasta el valor que *vaya bien*: la tabla es un punto de
partida, no una ley, porque el limitador de frames propio del juego y la velocidad
del anfitrión mueven la respuesta. Si el panel marca `pace` muy por debajo de lo
que refresca el modo, se le está pidiendo a la máquina emulada más de lo que el
anfitrión puede dar, y la respuesta es **menos ciclos o un `display` más pequeño**,
en ese orden.

> La opción `cycles` del core es una rejilla (múltiplos de 10000 más una parte
> "fina" en millares), así que una cifra exacta como 23880 no es expresable desde
> la tabla de opciones del core: la tarjeta entrega 24000, que está un 0,5 % por
> encima de un 486DX2-66 real. `cycles=fixed 23880` escrito en `dosbox.conf` **sí**
> se respeta, porque el core parsea el fichero; en `src/platform/bare_coreopts.h`
> está por qué esos dos caminos difieren.

### `mode = auto | performance | powersave`

Se parsea y se valida, pero todavía no se aplica: hacerlo significaría pisar al
governor, y eso no está en este hito. Cualquier valor distinto de `auto` produce un
aviso en el log.

### `net = dhcp | off`, `ip`, `netmask`, `gateway`  *(nuevo en `.83`)*

La dirección de red, para los juegos con IPX (DOOM, Heretic, Warcraft II, ...).

```
net = dhcp                  # el defecto: se la pide al router
```

o, para una dirección fija:

```
ip      = 192.168.1.50
netmask = 255.255.255.0
gateway = 192.168.1.1
```

| Clave | Valores | Qué hace |
|---|---|---|
| `net` | `dhcp` (defecto), `off` | `dhcp` pide dirección; `off` no arranca la red |
| `ip` | `a.b.c.d`, cada campo 0-255 | **una dirección escrita aquí ES el interruptor**: con `ip` no se usa DHCP, y no hay un segundo ajuste que pueda contradecirla |
| `netmask` | `a.b.c.d` | opcional, sólo tiene sentido con `ip` |
| `gateway` | `a.b.c.d` | opcional, sólo tiene sentido con `ip` |

No hay `static = yes` ni nada parecido a propósito: con dos interruptores existe el
estado en el que se contradicen, y con uno no.

`netmask` y `gateway` **sin `ip`** no se usan (no hay dirección a la que
ponérselos) y el log lo dice: `netmask/gateway need an ip = ; using DHCP`.

Una línea que no se puede leer como dirección (un campo de más, un 256, un campo
vacío) **se avisa en el log y se ignora**, y la tarjeta arranca igual, como el resto
de este fichero. Las direcciones se escriben con cuatro números decimales separados
por puntos; el parser las valida en el sitio y no las convierte a un entero de 32
bits, que es donde se cuelan los errores de orden de bytes.

**En `.83` la red se arranca de verdad**, y su resultado está en el log de
arranque, en una línea:

| Línea | Qué significa |
|---|---|
| `net: DHCP 192.168.1.77 up` | el router dio esa dirección; es la que usará IPX |
| `net: fixed 192.168.1.50 up` | la dirección de `boot.conf`, en uso |
| `net: off (net = off in boot.conf)` | se pidió no arrancar la red |
| `net: DHCP not up after boot wait; IPX will report no network` | no llegó en 3 s; **el arranque sigue** |
| `net: cannot initialise the network; continuing without it` | no hay dispositivo (ni cable, ni chip, ni firmware) |

La espera está acotada a **3 segundos** y nunca impide que arranque DOS: si la red
no llega a tiempo, el puerto lo dice y sigue. Un arranque que se queda colgado
esperando a un router que no está sería indistinguible de una placa muerta, y por
eso no se hace.

**Ethernet o WLAN se elige por la tarjeta, no por una clave**: si en la raíz hay
un `wpa_supplicant.conf`, se elige WLAN; si no, Ethernet (cable, o un adaptador USB
soportado: LAN7800, SMSC951x, CDC-ECM del propio Pi 3/4/5). La consecuencia que
conviene saber: **un `wpa_supplicant.conf` olvidado en la tarjeta hace que se elija
WLAN aunque haya cable**. Para WLAN hacen falta también el firmware en `/firmware/`
y una línea `country=`.

**No hay reserva, y es a propósito** (esto cambió en `.84`). El puerto elige un
dispositivo y hace **un** intento por arranque. Reintentar con el otro no es
gratis: un segundo `mNet.Initialize()` vuelve a entrar en la capa de dispositivo, y
en un Pi 4 eso termina en

```
assert (!m_bInterruptConnected);        (lib/bcm54213.cpp:670)
```

que es la línea roja que imprimió `.83`. Así que si el dispositivo elegido no
arranca, el log lo dice y DOS arranca sin red; para pedir el cable, se borra el
`wpa_supplicant.conf`. Lo que se eligió y lo que pasó son dos líneas del log:

```
net: device WLAN                     (o "net: device Ethernet")
net: DHCP 192.168.1.77 up
```

### `log_file = off | RUTA`  *(nuevo en `.85`)*

Dónde se guarda el log de arranque, además de mostrarse.

```
log_file = SD:/dosbox.log      # el defecto
```

| Valor | Qué hace |
|---|---|
| `SD:/dosbox.log` (defecto) | todo el log del arranque, en ese fichero, vaciado en cada arranque |
| `SD:/cualquier.log` | cualquier ruta de la tarjeta, máximo 63 caracteres |
| `off` | sin fichero: el log se queda sólo en la pantalla (y en tty1), como en `.84` |

Por qué existe: una línea en una pantalla no se puede buscar con `grep`, ni pegar
en un informe, y desaparece al reiniciar; hasta `.85` la única copia que sobrevivía
estaba en un cable USB-TTL en los pines serie. La primera prueba de red no debe
depender de un cable, porque entonces una incógnita se convierte en dos.

**No es un segundo log.** El logger de Circle recibe un destino del puerto que pinta
la línea igual que antes y además la entrega al fichero, así que el fichero tiene
las líneas que el puerto nunca ve: `genet: MAC address is ...`, las del driver de
WLAN, las de la tarjeta, y cada `Variable ipx::... updated to true`.

`boot_log=` no cambia de significado ni gana uno: decide qué se **pinta**. Una
tarjeta con `boot_log = off` sigue teniendo un fichero completo.

Coste y límite honesto: el fichero va con búfer (4 KB, se vuelca cuando el búfer
está a tres cuartos o cada 2 s), porque una escritura a la tarjeta por línea cuesta
frames en un Pi que está emulando un 486. Lo que siga en el búfer cuando se corte la
luz se pierde: un log que termina a mitad de frase es una forma normal de terminar,
y las últimas líneas antes de un reset suelen estar, no siempre.

### Lo que deliberadamente **no** está en `boot.conf`

* **El ritmo de frames.** El core anuncia la frecuencia de refresco de su propio
  modo de vídeo y el port la obedece. Forzar un número aquí sería pelearse con la
  emulación: un modo de texto de DOS va a 70 Hz, y clavarlo a 60 hace que la
  máquina emulada corra un 17 % más lenta.
* **La relación de aspecto y el escalado.** Los decide el core (4:3 para todo lo
  que importa) y el escalador los respeta.
* **El reloj de la CPU.** Eso es trabajo del governor, y fijar `arm_freq` en
  `config.txt` le quitaría la decisión.

## Configuración: `cmdline.txt`

`cmdline.txt` **no es un fichero de este port**: es de Circle, y el firmware se lo
pasa al núcleo como línea de órdenes. Lo que fija son las cosas que hay que decidir
antes de DOSBox o fuera de él, y la que más importa aquí es el modo de pantalla,
porque es el tamaño del framebuffer en el que se dibuja todo.

**Es una línea, y sólo los espacios separan opciones.** Circle no lee el fichero de
la tarjeta: se lo pide al firmware (`PROPTAG_GET_COMMAND_LINE`) y parte la respuesta
por `' '` - `doc/cmdline.txt` de Circle: *«Multiple options must be placed on a
single line delimited by a space character»*. Los saltos de línea y los comentarios
con `#` son **datos**: una opción comentada no es una opción, es parte del valor de
la anterior. Por encima de 2048 bytes la cadena entera no cabe en el búfer que
declara el tag del firmware, `CKernelOptions` se rinde y **se ignoran todas las
opciones del fichero** sin decir nada. Por eso `scripts/make-sd.sh` y
`scripts/update-sd.sh` colapsan lo que encuentren a una línea y se niegan a escribir
un fichero que llegue a 2048 bytes.

La tarjeta que construye este proyecto lleva:

```
loglevel=4 logdev=tty1 keymap=es usbpowerdelay=500 width=1280 height=720 socmaxtemp=80
```

Son 87 bytes. `width=` y `height=` se reescriben desde `boot.conf` cada vez que se
hace o se actualiza una tarjeta.

### Las opciones que importan en este port

| Opción | Valores | Qué hace aquí |
|---|---|---|
| `width=` / `height=` | hasta `1920` / `1080` | **El modo de pantalla, y gana sobre `boot.conf`.** Son los píxeles a los que el port convierte cada frame emulado, así que el coste por frame es proporcional a ellos. Sin poner, Circle le pide al firmware el tamaño propio de la pantalla, que llega con el borde de overscan ya restado. La tabla de modos por placa está [más arriba](#configuración-bootconf). |
| `loglevel=` | `0` pánico ... `4` debug, `5` traza | **Es un techo de severidad, no un filtro de destino.** `4` (el valor de Circle por defecto) enseña todo hasta debug; `0`, sólo los pánicos. **No** elige dónde va el log: lo que mantiene cuarenta mensajes del núcleo fuera de la pantalla es `boot_log = quiet` en `boot.conf`. |
| `logdev=` | `tty1` (pantalla), `ttyS1` (UART) | Dónde escribe el logger de Circle. `tty1` en una placa sin cable serie. En una Pi 5 el UART es `ttyS11`. |
| `keymap=` | `DE` `DV` `ES` `FR` `IT` `UK` `US` | La distribución **física** que decodifica Circle, para que el informe USB de la tecla rotulada `ñ` sea el correcto. **No tiene nada que ver** con la distribución que DOSBox entrega a la máquina emulada, que sigue siendo US salvo que `keyboardlayout` diga otra cosa en `dosbox.conf`. Este port le pasa a DOSBox códigos de uso USB y no consulta el keymap de Circle, así que la línea está para la capa de consola (el logger de Circle, la terminal) y no para la máquina emulada. |
| `usbpowerdelay=` | `200` ... `8000` ms | Retardo entre dar corriente a un puerto y hablar con el dispositivo. Aquí `500`; súbelo si en el arranque se pierde un teclado o un pincho en una placa con hub. |
| `socmaxtemp=` | `40` ... `85` °C | La temperatura que el governor del port trata como veto: a esa temperatura o por encima, el reloj baja un nivel. **Aquí `80`, y `80` es también el valor interno por defecto** - así que esta línea no cambia nada. Circle acepta `40`..`78`; por encima de `78` la clave la ignora Circle y sólo queda el `80` del propio port, que es el mismo número. |

### El resto de opciones de Circle

Circle acepta muchas más, y están documentadas donde se implementan -
`doc/cmdline.txt` del Circle con el que hayas compilado
(<https://github.com/rsta2/circle/blob/master/doc/cmdline.txt>). Tocan hardware que
este port no usa a propósito: el boost de USB MIDI, la calibración de pantallas
táctiles, el códec WM8960, un DAC I2S, `gpiofanpin` para un ventilador, `usbspeed=full`,
`usbignore`. Ninguna hace falta para arrancar una tarjeta hecha con estos scripts, y
ninguna está puesta.

Dos merecen mención aunque sólo sea para explicar lo que este port **no** usa:

* **`fast=true`** le pide el reloj máximo al `CCPUThrottle` de Circle. En este núcleo
  no hay `CCPUThrottle`: el reloj es cosa del governor (ver [El panel de
  estado](#el-panel-de-estado) y la nota de la Pi 3 en [Problemas
  típicos](#problemas-típicos)), así que la clave no hace nada.
* **`sounddev=`** elige el dispositivo de sonido de Circle. Este port abre los suyos en
  orden - HDMI, luego PWM (el jack), luego I2S - y se queda con el primero que
  arranca, porque un dispositivo que se construye bien no es un dispositivo que
  suene. Para forzar el jack, compila con `make AUDIO_DEVICE=pwm`.

## Configuración: `config.txt` y `dosbox.conf`

`sd/config.txt` es el fichero del firmware: elige la imagen del núcleo por modelo de
Pi, fija el modo HDMI, habilita el audio, desactiva el overscan y pone los techos de
reloj y tensión que el firmware permitirá. **No** pone `arm_freq` a propósito: el
reloj es del governor, y fijarlo le quitaría la decisión.

`sd/dosbox.conf` es el fichero del emulador, con la sintaxis de DOSBox:

* **`[cpu] cycles` decide si un juego es jugable.** La tabla completa de valores
  objetivo por CPU emulada está en el apartado de `boot.conf` de arriba, y
  Ctrl+F11 / Ctrl+F12 lo cambian con la máquina en marcha.
* **`MOUNT C /dos` informa de lo que queda de verdad en la tarjeta.** `DIR` pregunta a
  la tarjeta por FatFs cada vez que imprime «bytes free», así que la cifra baja según
  se llena y no hace falta `-freesize`.  DOS recibe esos números en registros de 16
  bits (INT 21h AH=36h), así que una tarjeta con más de 65535 clústeres se describe con
  clústeres más gruesos -2 GiB con clústeres de 4 KB aparece como 58 254 clústeres de
  36 KB, y la cifra es buena dentro de uno de ellos-; por encima de unos 8,5 GB se
  queda en el techo del propio DOS (65 535 clústeres de 255 sectores).  Sin tarjeta,
  valen las cifras fijas de antes.  `-freesize` y `-size` no se tocan y mandan: una
  línea de montaje que lleve cualquiera de los dos nunca la contesta la tarjeta.
* **`core = auto|dynamic|normal`** elige el JIT. `auto` usa el intérprete en modo real
  y pasa al recompilador dinámico en modo protegido, que es el valor por defecto y lo
  más rápido para casi todo. `normal` fuerza el intérprete y sirve para comparar
  comportamientos.
## MIDI con SoundFont

Un juego de DOS que pide **General MIDI** por el MPU-401 suena con instrumentos
reales leídos de un fichero `.sf2` (SoundFont) en la tarjeta, en vez de con la
música OPL del Sound Blaster.  El sintetizador es **TinySoundFont** (`tsf.h`),
compilado dentro del núcleo; la soundfont no se copia a RAM entera, se lee de la
SD en bloques de 64 KB mientras se parsea.

### Activarlo

1. Copia el `.sf2` a `/dosbox/system/soundfonts/` en la tarjeta (o a donde
   quieras: ver la tabla de rutas).
2. En `dosbox.conf`:

```ini
[midi]
mpu401=intelligent
midiconfig=GeneralUser-GS.sf2
```

No viene ninguna soundfont en la imagen: pesan de 1 MB a varios cientos de MB y
cada una tiene su propia licencia.  Sin `mpu401` o sin `midiconfig` el port no
hace nada y la música sigue siendo la del Sound Blaster, que es lo que hay por
defecto.

`midiconfig` **no** configura un módulo MIDI externo, como en DOSBox de PC: aquí
es el nombre (o la ruta) del `.sf2`.  La clave `mididevice` no la lee este port.

### Qué nombre acepta `midiconfig`

| Lo que escribes | Dónde se busca, en este orden |
|---|---|
| `SD:/musica/mi.sf2` | esa ruta, y la misma sin el prefijo `SD:` |
| `/musica/mi.sf2` | `SD:/musica/mi.sf2` y después `/musica/mi.sf2` |
| `mi.sf2` | `SD:/dosbox/system/soundfonts/mi.sf2`, `/dosbox/system/soundfonts/mi.sf2`, `SD:/mi.sf2` |

Espacios al principio y al final se ignoran.

### Lo que se ve en pantalla

La carga ocurre una sola vez por arranque, antes de que el juego empiece, y deja
estas líneas:

```text
Found midi soundfont, loading...
SF2 31559 KB: 8.4 MB/s, 3836 ms SD, 602 ms tsf
MIDI: loaded 'SD:/dosbox/system/soundfonts/GeneralUser-GS.sf2' (237 presets, 44100 Hz)
```

`MB/s`, `ms SD` y `ms tsf` separan el viaje a la tarjeta del parseo: si `ms tsf`
es pequeño y `ms SD` enorme, el fichero es grande y la tarjeta lenta, no hay nada
mal.  La línea sale **una vez por arranque**; la segunda pasada de inicialización
del core reutiliza el sintetizador ya cargado en RAM.

`MIXER /LISTMIDI` desde el prompt de DOS tiene que listar el canal:

```text
  TSF   SD:/dosbox/system/soundfonts/GeneralUser-GS.sf2 (237 presets)
```

### Cuánta RAM hace falta

TinySoundFont convierte cada muestra de 16 bits en un `float`, así que el
instrumento ocupa **el doble del tamaño del fichero** más un margen; el chequeo
del port pregunta por dos veces y media el fichero (para los 31 559 KB de las
pruebas, unos 77 MB).  En esta placa el heap **no
devuelve NULL cuando se llena**: Circle entra en pánico con la reserva de 256 KB
del heap bajo, así que el port pregunta cuánta memoria libre hay antes de
empezar y, si el fichero no cabe, lo dice y sigue sin MIDI:

```text
MIDI: 'SD:/dosbox/system/soundfonts/enorme.sf2' too large for available RAM, not loading it
```

El juego conserva entonces su música OPL.  No hay un tamaño «recomendado»: el
límite es la memoria que quede libre en ese arranque, y el port la pregunta en vez
de suponerla.  Medido en la placa: un `.sf2` de 31 559 KB (GeneralUser GS) entra y
carga en 3,8 s.

### Errores de la tarjeta (y si es desgaste)

De vez en cuando una lectura puede fallar en mitad del fichero:

```text
MIDI: SD read retried at 15168 KB (errno 5)
SF2 31559 KB: 8.2 MB/s, 3901 ms SD, 604 ms tsf, 1 block retries
```

Eso es un corte de **E/S** de la tarjeta (`errno 5`, `EIO`), no del port: el
lector pide un bloque, la tarjeta no lo entrega, y el port vuelve a pedirlo —en
trozos más pequeños— antes de darse por vencido.  Si el reintento funciona, la
carga sigue sin releer el fichero entero; sólo aparece el aviso.

Los tres números que dicen si la tarjeta va a peor son el **contador de bloques
reintentados**, la **posición** del aviso (`at N KB`) y el `MB/s`.  Mismo fichero,
mismo arranque, misma tarjeta: si el contador sube de un arranque a otro, o el
aviso sale siempre en el mismo KB, es la tarjeta o su contacto; si un día
desaparece, fue un mal contacto.  Si los reintentos no bastan, el port cae al
camino de lectura lento, lo dice, y la carga termina igual:

```text
MIDI: SF2 read stopped at 15168 of 31559 KB (errno 5)
MIDI: block reader failed, retrying the plain way
SF2 31559 KB: 3.2 MB/s, 9863 ms SD, 501 ms tsf (plain)
```

### Qué no hace

- **MT-32**: no hay emulación de MT-32 ni carga de sus ROM.  Los juegos escritos
  para MT-32 suenan con instrumentos General MIDI, que no es lo mismo.
- **Chorus y reverb**: la copia de TinySoundFont que va dentro no los tiene
  (no existen esas funciones en `tsf.h`), así que la soundfont suena seca.
- **GS / XG extendidos**: se atienden los mensajes de reset (GM System On y GS
  Reset) y los 16 canales con los bancos de la soundfont; no hay traducción de
  GS/XG a bancos más allá de eso.
- **Salida a un módulo MIDI externo**: no hay puerto MIDI serie ni USB MIDI.

## Imágenes de CD y de disquete (`IMGMOUNT`)

No hay unidad de CD-ROM física.  Una **imagen** en la tarjeta la monta el propio
DOSBox y el juego la lee como si fuera un disco - ISO9660 para un CD, una imagen
cruda para un disquete - con el `IMGMOUNT` de DOSBox.

Las rutas son **rutas del sistema de ficheros desde la raíz de la tarjeta**, no
rutas de DOS:

```dos
IMGMOUNT D /ISO/JUEGO.ISO -t iso         rem imagen de CD (ISO9660, o un .cue)
IMGMOUNT A /IMG/DISCO.IMG -t floppy      rem imagen de disquete cruda
IMGMOUNT -u D                            rem desmontar
```

* `-t iso` para una imagen ISO9660 o un par `.cue`/`.bin` - **se monta el
  `.cue`**, no el `.bin`.  `-t floppy` para una imagen de disquete cruda (la
  geometría sale del tamaño del fichero).  `-t hdd -fs fat` para una imagen de
  disco duro.
* El prefijo `SD:` también vale, pero es el nombre de volumen de Circle, no
  sintaxis de DOSBox; `/ISO/JUEGO.ISO` es la forma limpia.
* Un nombre **relativo** no es relativo a la raíz de la tarjeta: dosbox-core lo
  prueba primero contra el directorio del fichero de configuración (`/dosbox/`),
  así que escribe la ruta entera.
* Las imágenes tienen que ser crudas: un `.zip` dentro no es una imagen.
* Un fichero que esté en `C:` (o sea, bajo `/dos`) también se puede dar como
  `C:\ISO\JUEGO.ISO`.

Pon las líneas detrás de `MOUNT C /dos` en `[autoexec]` para tener el disco listo
al arrancar.

### Qué hace la pantalla mientras corre un comando

`COPY`, `IMGMOUNT`, `DELTREE` y el resto de comandos internos del shell son código
**anfitrión**: DOSBox los ejecuta dentro del `INT 2Eh` emulado, así que la CPU
emulada no ejecuta ni una instrucción más hasta que terminan.  En ese tiempo no se
produce ningún frame emulado, y a los **diez segundos** de ese silencio el vigilante
de este port se lleva la pantalla y escribe

```
STALL: core silent 21280 ms, 0 hand-backs
STALL: 7297 calls, 7237 frames, 0 dup, 14595 yields
STALL: 0 boundaries/s of which 0 self-driven
STALL: max 21258 ms, driving yes, 0 self-driven, audio 8279125/1805258 q/d
```

Eso no es un fallo, ni un reinicio, ni un problema de memoria: es la misma pantalla
de estado del arranque, repintada desde el registro, diciendo que el emulador no ha
llegado a un límite de frame.  El primer frame que llega cuando el comando termina
devuelve la pantalla a DOS, así que la imagen vuelve sola.  La primera línea lleva
el silencio medido, así que `core silent 4120 ms` es además lo que tardó la copia.

El umbral son **diez segundos**, y antes eran dos.  Los dos se eligieron diciendo
que un frame son 16 ms y que dos segundos quedan muy por encima de cualquier hueco
legítimo, y ese razonamiento estaba mal, porque un comando del shell *es* uno de
esos huecos: una copia de cuatro segundos enseñaba estas líneas durante los dos
últimos y se llevaba la pantalla otra vez antes de que diera tiempo a leerlas.  Diez
segundos es más de lo que tarda cualquier copia que termine, y una parada de verdad
no se recupera nunca, así que sigue avisando cuando importa.

Cada llamada al núcleo que pase de 250 ms deja además una línea en el registro, que
se ve con `PetSis`: `HOST: one core call took 4120 ms`.  Un comando del shell es
exactamente una llamada, así que ese número es lo que tardó el comando entero, y es
el único reloj que tiene una copia: el reloj de DOS no avanza mientras el emulador
está parado.  Es lo que hay que citar cuando una copia parece lenta: esa línea, más
el tamaño del fichero, es una velocidad.

Copiar desde una imagen de CD es lo más lento que hace la máquina, y lo es de forma
previsible: leer la imagen era un `seek` y una lectura de 2048 bytes **por cada
sector de CD**, así que una copia de 32 KB costaba dieciséis de cada, y lecturas
más pequeñas cuestan proporcionalmente más.  La palanca es el tamaño de lectura:
medido en la placa, el mismo SoundFont de 31 MB se lee a 8,4 MB/s en bloques de 64
KB y a 3,2 MB/s en bloques de 4 KB.  Tres parches a dosbox-core llevan esa palanca
al `COPY` y al propio lector de la imagen (ver [Parches a código de
terceros](#parches-a-código-de-terceros)).  La copia está hecha cuando vuelve el
prompt y DOS ha escrito el nombre del fichero.

Aviso para impacientes: un fichero **pequeño** copiado desde una imagen está
dominado por el trabajo por fichero, no por el tamaño de los datos: crear el
fichero, una actualización de la FAT y otra del directorio en la tarjeta son tres
comandos a la SD pese lo que pese el fichero.  Por eso un instalador que escribe
ficheros grandes parece rápido y cien ficheros de 4 KB no.

## Teclas

| Tecla | Qué hace |
|---|---|
| `PetSis` | mostrar / ocultar el panel de estado |
| `Ctrl+Alt+PetSis` | reiniciar la placa |
| `Ctrl+F9` | apagar de forma segura; después se puede cortar la corriente |
| `Alt+Pause` | pausar / reanudar la máquina emulada |
| `Ctrl+F5` | captura de pantalla en `/DOSBOX/SHOTnnnn.BMP` |
| `Ctrl+F11` / `Ctrl+F12` | ciclos emulados, 2000 por pulsación |

Cortar la corriente **no** es una forma segura de parar la máquina: el FAT de la
tarjeta y la caché de escritura de la propia SD pueden dejar `dosbox.conf`, un
montaje o un fichero de partida a medio escribir, y en una Pi sin sistema operativo no hay
comprobación de sistema de ficheros que lo arregle después. `Ctrl+F9` vacía la
tarjeta, lo dice en el panel y sólo entonces dice que se puede cortar. Si el
vaciado falla, dice eso en su lugar, con el código de error de la propia tarjeta.

## El panel de estado

`PetSis` muestra una línea en una franja al pie de la pantalla sobre la que el
emulador nunca dibuja. Es un diagnóstico, así que viene apagado.

```
Pi 400  4 cores  600 MHz  43C  L2/3 idle idle   pace 70/70 w62% bd70 dup 0   fr 8200us  HDMI 1397/5292  drop 0
└─┬──┘  └──┬──┘  └──┬───┘  └┬┘  └──────┬──────┘   └───────────┬────────────┘   └──┬──┘  └────┬─────┘  └──┬─┘
  placa  núcleos reloj    temp   governor            ritmo y avances        coste del frame audio  descartes
```

### `pace R/W` - lo dibujado frente a lo que el modo refresca

`R` es el número de imágenes que llegaron al callback de vídeo por segundo; `W` es
la frecuencia que el core anunció para el modo actual. **Son dos tasas, no un
objetivo y un resultado**, así que la fracción no es un porcentaje de éxito: un
juego que va perfecto en un modo de 60 Hz imprime 60/60, y el mismo juego igual de
perfecto en 70 Hz imprime 70/70.

| En pantalla | Significado |
|---|---|
| `pace 70/70` | el modo pide 70 y se presentan 70 |
| `pace 34/70` | el modo pide 70 y sólo se producen 34: la máquina no llega, o el juego va marcado por otra cosa |
| `pace 24/70 dup 46` | judder: sólo un tercio de los frames son nuevos, el resto son repeticiones |
| `pace 70/70` con `fr 45ms` | bien marcado, pero cada frame es caro |

**La regla: `R` debe ser igual a `W`, y `W` debe ser la tasa del modo.**

### `bd N` - cuántas veces avanzó la máquina emulada

`pace` cuenta **imágenes**. `bd` cuenta **bordes de frame que cruzó la máquina
emulada**, por segundo. En una máquina bien marcada los dos coinciden; la
diferencia entre ellos es lo que contesta «¿va acelerado?».

| En pantalla | Significado |
|---|---|
| `pace 70/70 bd70` | el bucle de frames es el metrónomo: cada avance produjo su imagen |
| `pace 33/70 bd70` | el emulador avanza a su ritmo y dibuja de menos: va lento, no rápido |
| `pace 33/70 bd140` | **va acelerado**: la máquina emulada avanza el doble de lo que pide su modo |
| `pace 70/70 bd70 +` | además, algunos de esos avances ocurrieron sin que el bucle los pidiera: nada en el bucle de frames puede medirlos |

### `wNN%` - cuánto del segundo se pasó esperando

La fracción del último segundo de reloj que el bucle de frames pasó esperando su
siguiente frame. Una máquina bien marcada espera la mayor parte de cada segundo
(40-90 %) y llama al emulador con el resto. **0 % significa que el bucle no está
marcando el paso**, pero también ocurre legítimamente cuando un frame cuesta más
que el periodo del modo, así que nunca se lee solo.

### `fr NNus` - el coste de una llamada a `retro_run()`

Microsegundos por llamada. Es lo que distingue «el core produce un frame por
llamada» de «el core produce seis»: en una máquina rápida es la diferencia entre
sobrar tiempo y no tener ninguno.

### `lm/max overNNN` - el governor del reloj

Dos niveles de tres (los de la placa), luego una palabra:

| Palabra | Significado |
|---|---|
| `idle` | en pantalla no cambia nada; no se justifica ningún reloj |
| `comf` | los frames van holgados: el reloj puede bajar |
| `busy` | por encima del presupuesto y hay un nivel por encima: el governor está subiendo |
| `max` | por encima del presupuesto en el nivel más alto: ningún reloj lo arreglará |
| `-` | entre holgura y sobrecoste: no hay evidencia en ningún sentido |

`overNNN` es cuántos frames consecutivos han ido por encima del presupuesto. Un
`max` sobre el prompt de DOS significa que la máquina cree que está trabajando
mientras la imagen no cambia, y eso es un fallo que merece un informe.

### `dup N`, `drop N`, `HDMI n/m`

`dup` son los frames que el core pidió repetir (la misma imagen otra vez) por
segundo; `drop` son muestras de audio descartadas por segundo; `HDMI 1397/5292` es
la cola del dispositivo de audio en frames de hardware. Las constantes son
normales. Un `drop` que sube sin parar mientras el sonido entrecorta, no.

## Red (IPX)

IPX es lo que usaban los juegos de DOS para jugar en red: DOOM, Heretic, Hexen,
Warcraft II, Duke Nukem 3D. Esta sección dice exactamente hasta dónde está, para
que nada de lo que se lea aquí se confunda con algo que funcione.

**Estado en `.85`, en una tabla, y la tercera fila es la honesta:**

| Pieza | Estado |
|---|---|
| claves de red en `boot.conf` (`net`, `ip`, `netmask`, `gateway`) | **hecho**, 33 casos en `make check-bootconf` |
| la red arranca: un dispositivo, un intento, espera de 3 s, una línea de log | **hecho**, `make check-net`, y visto en placa |
| la capa `SDL_net` que llama el túnel de IPX (`src/platform/bare_sdlnet.*`) | **escrita y verde en el host**: `make check-sdlnet` (21 casos) *y* `ipx.cpp` + `ipxserver.cpp` reales compilados contra ella |
| `C_IPX=1`, `ipx.cpp`/`ipxserver.cpp` en la imagen, la opción `ipx` contestada `true` | **en el árbol**, pero **todavía no visto en placa** |
| `IPXNET` + `IPXSETUP.EXE` entre dos máquinas | **sin probar**; es la siguiente sesión de placa |

**Qué cambió `.84` en el arranque de la red**, porque es lo que se colgaba: el
puerto ya no hereda la mitad «red» de circle-stdlib. Llama a
`CStdlibAppStdio::Initialize()` - pantalla, USB, FatFs, newlib y ninguna red -,
luego lee `boot.conf`, y después arranca la red él mismo con **un** único
`mNet.Initialize (FALSE)` y una espera **acotada** de 3 s. Los dos métodos de
`CStdlibAppNetwork` arrancan la red: eso es lo que hizo que `.83` la arrancara dos
veces e imprimiera `genet: MAC address is ...` dos veces; y su espera no tiene
límite, que en una tarjeta sin cable es una pantalla en negro para siempre.

**Un dispositivo, un intento**, elegido por si hay `wpa_supplicant.conf` en la
tarjeta. No hay reserva: un segundo `mNet.Initialize()` después de uno fallido
vuelve a entrar en la capa de dispositivo, y en un Pi 4 un dispositivo cuyo
arranque llegó a conectar su interrupción aborta con

```
assert (!m_bInterruptConnected);        (lib/bcm54213.cpp:670)
```

que es la línea roja que imprimió `.83`. Si el dispositivo elegido no arranca, el
log lo dice y DOS arranca sin red; para pedir el cable, se borra el
`wpa_supplicant.conf`.

**Cómo se comprueba lo que ya hay, sin placa**: la línea `net:` del arranque. Si
dice `up` con una dirección, el stack de Circle funciona y el resto de IPX tiene
sobre qué construir. Si dice `not up`, el problema es de cable, de router o de
`wpa_supplicant.conf` - y está dicho antes de que DOS arranque, no dentro de un
juego. Dos líneas, siempre:

```
net: device Ethernet
net: DHCP 192.168.1.77 up
```

**Y `SD:/dosbox.log` tiene el arranque entero dentro** (nuevo en `.85`, ver
[`log_file`](#log_file--off--ruta--nuevo-en-85)), que es lo que hace posible esa
prueba sin un cable USB-TTL en los pines serie.

**La capa `SDL_net`, y qué es.** El IPX de DOSBox no habla con el hardware, habla
con `SDL_net`, y Circle no la tiene. `src/platform/bare_sdlnet.cpp` implementa las
llamadas que el túnel hace de verdad, sobre el `CSocket` de Circle; el `SDL_net.h`
que incluye el núcleo es `src/dosbox-stub/SDL_net.h`, que no hace nada más que
apuntar a esa capa. Se compila dos veces a propósito - contra Circle en la imagen,
y en el host contra dobles -, y `make check-sdlnet` comprueba dos cosas: 21 casos de
comportamiento (orden de bytes de `IPaddress.host`, que `NULL`/`"localhost"`
signifiquen «yo», `Send` frente a `SendTo`, que `Recv` no bloquee nunca) y que el
`ipx.cpp` e `ipxserver.cpp` **reales** del núcleo fijado compilan con `C_IPX=1`
contra ella, con las **11** funciones que llaman definidas.

**Corregido por fuente (era una suposición mía en `IPX-TANDA-B-DISENO.md`):** decía
que el túnel necesitaba `select()` y unas 24 llamadas a 15 funciones de `SDL_net`.
Contadas sobre el código **vivo** (sin comentarios) en `7bcf083`: **41 llamadas en
`ipx.cpp` + 17 en `ipxserver.cpp` = 58**, y las funciones que se llaman son **11**:
`Init`, `GetError`, `ResolveHost`, `Read16`, `Write16`, `Write32`, `UDP_Open`,
`UDP_Bind`, `UDP_Send`, `UDP_Recv`, `UDP_Close`. **`select()` no aparece**: las dos
únicas referencias a sockets sets están dentro de un bloque comentado
(`ipxserver.cpp`, `closeSocket`) o son sólo la declaración, y los `TCP_*` también
están comentados (`ipx.cpp:766`). Eso hace la capa algo más pequeña de lo que decía
el diseño, pero no la hace opcional.

**Por qué la opción la tiene que contestar el frontend y no `dosbox.conf`**, para el
registro, porque la trampa parece un error de configuración: el IPX de DOSBox-core
mira `[ipx] ipx`, que sólo existe si el núcleo se compila con `C_IPX`, y libretro
escribe el valor de la opción del frontend **encima** del fichero `.conf`. Con
`C_IPX=1` y sin respuesta del frontend, el núcleo registraría
`Variable ipx::ipx updated to false` y no habría INT 7Ah diga lo que diga la
tarjeta. Así que el puerto contesta `"true"` (`src/platform/bare_coreopts.h`) y
`sd/dosbox.conf` lleva la línea `[ipx] ipx=true` que le corresponde.

**Cómo se usa, cuando esté en una placa**: `IPXNET.COM` lo registra el núcleo al
arrancar IPX (no hay ningún fichero que copiar). Dentro de DOS:

```
IPXNET STARTSERVER             esta máquina hace de servidor, UDP 213, y se une a sí misma
IPXNET CONNECT 192.168.1.50    las demás se unen a la que hace de servidor (puerto 213)
IPXNET STATUS                  a qué está conectada esta sesión
IPXNET PING                    quién más hay, y cuánto tarda el viaje de ida y vuelta
```

y después la configuración de red del propio juego (DOOM: `IPXSETUP.EXE`) y empezar
una partida multijugador. Es **DOSBox contra DOSBox**: un PC con MS-DOS real y
Novell IPX habla IPX sobre Ethernet 802.3 en el cable, y este puerto no tiene puente
para eso.

**WLAN: el fichero exacto, y qué redes acepta.** El port no inventa formato: lo lee
el `wpa_supplicant` de hostap que Circle empaqueta, con su parser de siempre. Lo que
sigue está sacado de ese código, no de la costumbre.

### `wpa_supplicant.conf`, en la raíz de la tarjeta

```
country=ES

network={
        ssid="mi-red"
        psk="mi-contraseña"
        proto=WPA2
        key_mgmt=WPA-PSK
}
```

* **`country=` va suelto, fuera del bloque** (es una clave global). Código ISO de dos
  letras. Sin él, el supplicant **no arranca el driver**: `Circle` solo llama a
  `set_country` si hay dos letras (`wpa_supplicant.c`), y el driver rechaza un código
  inválido con `Invalid country code` (`driver_circle.cpp`). El propio README de
  Circle: «the alpha2 ISO/IEC code of the country … must be set too».
* **`network={ … }`**: la llave de apertura en la misma línea, `network={` — así lo
  busca el parser (`config_file.c`). Las líneas de dentro, una por clave.
* `#` empieza un comentario, **salvo dentro de comillas** (`utils/config.c`,
  `wpa_config_get_line`): una contraseña con `#` no se rompe.
* `ssid` y `psk` entre comillas. Una `psk` de 8 a 63 caracteres es una contraseña;
  exactamente 64 dígitos hexadecimales se leen como la clave ya derivada.
* **SSID oculto**: añade `scan_ssid=1` dentro del bloque (está en las notas de la
  versión de Circle).
* Puedes poner varios bloques `network={ }`; se elige por `priority=` y por lo que
  encuentre.

### El firmware del chip WLAN: cuál es el tuyo y de dónde sale

El chip WLAN de la Pi **no lleva su firmware dentro**: lo pide por SDIO al arrancar y
Circle se lo sube a su RAM. Circle no lo compila en el kernel, así que tiene que
estar en la tarjeta, en `/firmware/`. Y **el nombre depende del chip, no de que la
placa sea «una Raspberry Pi»**:

| Chip (id) | Ficheros | Placas |
|---|---|---|
| BCM43430 rev 1 | `brcmfmac43430-sdio.bin/.txt/.clm_blob` | Pi 3 (primeras), Zero W |
| BCM43430 rev 2 (=43436) | `brcmfmac43436-sdio.bin/.txt/.clm_blob` | Pi 3 B+, Zero 2 W (algunas) |
| BCM43455 rev 6 | `brcmfmac43455-sdio.bin/.txt/.clm_blob` | Pi 3 B+, Pi 4 B, **Pi 400** |
| BCM43455 rev 9 (=43456) | **`brcmfmac43456-sdio.bin/.txt/.clm_blob`** | **Pi 400 (rev. reciente), CM4** |
| BCM43455 en la Pi 5 | `brcmfmac43455-sdio.raspberrypi,5-model-b.*` | Pi 5 |

No lo digo de memoria: la tabla está en `ether4330.c` del propio Circle (el array
`firmware[]`, que empareja `chipid`+`chiprev` con el nombre del fichero), y el log
enseña las tres primeras líneas de la elección:

```
wlan: ether4330: chip 0x4345 rev 9 type 1        <- chip 43455, revisión 9 -> 43456
wlan: File: SD:/firmware/brcmfmac43456-sdio.bin
wlan: File does not exist
```

Esa primera línea es un dato, no una etiqueta: `chip 0x4345 rev 9` **es** la clave
que elige el `43456`. Una Pi 400 con `rev 6` pediría `brcmfmac43455-sdio.bin`; por eso
no vale copiar «los de la Pi 4» sin mirar el log.

De dónde se sacan, en este orden:

1. **En el repo de Circle**: `make` dentro de `addon/wlan/firmware`. Su `Makefile` los
   baja de `RPi-Distro/firmware-nonfree` en un commit fijo (`FIRMWARE ?= c9d3ae6…`),
   que es la fuente que Circle considera buena. **Esa es la vía recomendada.**
2. **En este repo**: `entrega/firmware/` trae los tres del 43456 ya descargados de
   ese mismo commit, porque es lo que pide tu placa. `make-sd.sh` los copia a
   `/firmware/` de la tarjeta automáticamente.
3. **A mano**, del mismo sitio:
   `https://github.com/RPi-Distro/firmware-nonfree/tree/c9d3ae6584ab79d19a4f94ccf701e888f9f87a53/debian/config/brcm80211`
   - `brcm/brcmfmac43456-sdio.bin` y `brcm/brcmfmac43456-sdio.txt`,
   - y el blob de regulación **sólo** desde `cypress/`; el `brcm/brcmfmac43456-sdio.clm_blob` de ese árbol **no** es el fichero que esperas.

**Trampa que cuesta una tarde**: el `.bin` del 43455 no está en `brcm/` sino que se
llama **`cyfmac43455-sdio-minimal.bin`** (en `cypress/`), y hay que guardarlo con el
nombre `brcmfmac43455-sdio.bin`. Eso es exactamente lo que hace el `Makefile` de
Circle y por eso conviene usarlo en vez de bajar a mano. Los `.txt` (NVRAM) y los
`.clm_blob` (regulación) sí están en `brcm/`.

**Por qué `/firmware/` y no la raíz.** El driver no busca el fichero: forma la ruta
concatenando un prefijo que se le pasa al construirlo con el nombre que ha elegido
de la tabla (`namec()` en `p9chan.cpp`: `Path.Format("%s%s", s_pPath, name)` y luego
`f_open`). Ese prefijo es `CSTDLIBAPP_WLAN_FIRMWARE_PATH`, y en circle-stdlib vale
`SD:/firmware/`. Poner los ficheros en la raíz no es «más ordenado»: no se
encuentran, porque nadie los busca ahí. (Y por la misma razón la ruta es absoluta:
`SD:/…` se resuelve contra la unidad montada, no contra el directorio actual de
FatFs.)

**Qué pasa si falta.** Nada catastrófico, y el log lo dice entero: el intento de WLAN
falla, `mNet.Initialize()` devuelve FALSE **antes** de crear la tarea de red, el port
prueba el siguiente dispositivo de la lista y sigue por Ethernet. La primera línea
(`chip … rev …`) sale siempre; si no sale, el problema es más abajo que un fichero
(contacto SDIO, chip ausente), no el nombre.

### Qué tipos de red admite

La librería que se compila para Circle (`wpa_supplicant/Makefile.circle` del
submódulo `hostap`) define `CONFIG_DRIVER_CIRCLE`, `CONFIG_CRYPTO_INTERNAL`,
`CONFIG_BACKEND_FILE`, `CONFIG_NO_CONFIG_WRITE`, `CONFIG_NO_RANDOM_POOL`,
`CONFIG_NO_ROBUST_AV`, `CONFIG_NO_WMM_AC` e `IEEE8021X_EAPOL`. De ahí sale esto, que es
lo que el binario **puede** hacer:

| Red | ¿Funciona? | Por qué |
|---|---|---|
| **WPA2-PSK (AES/CCMP)**, WPA-PSK | **sí** | es el caso del ejemplo de Circle (`proto=WPA2`, `key_mgmt=WPA-PSK`) y el que se ha probado en placa según su README |
| WPA2-PSK con **TKIP** y WPA (v1) | debería | el código de RSN está compilado; **no verificado en placa por mí** |
| **Abierta**, sin contraseña | `key_mgmt=NONE`, sin `psk` | el parser lo admite; **no verificado en placa** |
| **WEP** | `key_mgmt=NONE` + `wep_key0=…` | el parser tiene las claves WEP; WEP está obsoleto y no lo recomiendo |
| **WPA3 / WPA2-WPA3 mixto (SAE)** | **no** | en esa compilación no hay SAE: no se compila ningún `sae.o`/`dragonfly`, y `CONFIG_SAE` no está definido |
| **WPA-Enterprise (802.1X/EAP)**: `key_mgmt=WPA-EAP` | **no** | se compila `tls_none.o` y ningún método EAP (`eap_tls`, `eap_peap`, `eap_ttls`…), así que no hay con qué autenticarse |
| **WPS** | **no** | no está compilado |

En la práctica: si tu router ofrece **WPA2-PSK** (o un modo mixto que incluya WPA2),
funciona. Si sólo ofrece **WPA3**, no. La mayoría de routers domésticos se pueden
poner en «WPA2/WPA3 mixto» o «WPA2-PSK (AES)» y entonces sí.

Sin `wpa_supplicant.conf` el port va por Ethernet y no toca nada de eso. **El chip
WLAN lo lee todo de la misma tarjeta**: si `/firmware/` está vacío, el driver de
Circle falla, el log lo dice (`wlan: File: SD:/firmware/…` + `File does not exist`) y
el port sigue por Ethernet.

**Lo que IPX no es, aquí.** No es TCP/IP: no hay tarjeta de red emulada de tipo
NE2000 en este núcleo, así que un Windows 3.1 con su driver de red no va a
encontrar adaptador. IPX en DOSBox es **un túnel UDP por el puerto 213**: una
máquina hace de servidor (`IPXNET STARTSERVER`) y las demás se conectan a ella
(`IPXNET CONNECT <ip> 213`). Un PC DOS real con IPX de Novell habla IPX sobre
Ethernet 802.3, que es otro protocolo en el cable, y para eso haría falta un
puente que este port no tiene.

## Cómo funciona

El port es un **frontend libretro** para un único core. DOSBox-core se escribió
como core libretro, así que espera un anfitrión que registre callbacks (vídeo,
audio, entrada, entorno, log) y llame a `retro_run()` una vez por frame. Todo lo
que hay debajo es de este port:

* `src/kernel.cpp` - la aplicación Circle: orden de arranque, bucle de frames, el
  pacer, el panel de estado.
* `src/platform/bare_libretro.cpp` - el frontend libretro: callbacks, opciones,
  teclas, apagado.
* `src/platform/bare_video.cpp` - framebuffer, escalado, relación de aspecto, los
  huecos del panel, capturas.
* `src/platform/bare_audio.cpp` - salida HDMI y PWM, remuestreo.
* `src/platform/bare_thread.cpp` - el sustituto monohilo del hilo del emulador de
  DOSBox-core, sobre el planificador cooperativo de Circle.
* `src/platform/bare_sysinfo.cpp` y `governor_policy.h` - el governor del reloj
  ARM, su tabla de niveles y sus reglas de decisión.
* `src/platform/bare_net.h` y `bare_net.cpp` - el dispositivo (Ethernet o WLAN,
  según haya `wpa_supplicant.conf`), las direcciones que recibe el stack de
  Circle y la línea `net:` del log. El arranque de la red en sí lo pone
  `CStdlibAppNetwork` de circle-stdlib, del que hereda `CKernel`.
* `src/platform/bare_dynarec.cpp` - la caché de código que necesita el JIT y que
  el hardware sin sistema operativo no da por sí solo.
* `src/platform/bare_storage.h` - el vaciado de la tarjeta, que es lo que hace de
  `Ctrl+F9` una forma segura de parar la máquina.

Tres decisiones explican el resto:

1. **El ritmo es el del modo, no 60.** Con `RUN_SYNC` el core vuelve de
   `retro_run()` una vez por frame emulado, así que un modo de texto de 70 Hz
   vuelve 70 veces por segundo. Marcarlo a 60 haría correr la máquina un 17 % más
   rápido, y ningún número de ciclos lo arregla, porque los ciclos deciden cuánto
   trabajo cabe en un frame, no cuántos frames ocurren por segundo.
2. **El reloj se decide en marcha.** El governor arranca a 600 MHz, mide el coste
   de cada frame contra el presupuesto que implica el modo, y sube sólo cuando los
   frames no caben - y sólo mientras la imagen cambia de verdad.
3. **Todo lo que se puede probar en un PC se prueba en un PC.** La compilación
   tiene más de 300 comprobaciones en el anfitrión, contra dobles de Circle y
   FatFs, porque un check que necesita la placa es un check que se ejecuta dos
   veces por semana.

## Pruebas

```bash
make check-host      # todo lo que corre en el anfitrión, sin toolchain
make check           # sólo rutas de inclusión y cabeceras
make distclean       # borra build/ y third_party/ (conserva opt/)
```

`check-host` es un conjunto de programas y scripts pequeños:

| Objetivo | Qué comprueba |
|---|---|
| `check-platform` | los símbolos que promete `bare_env.h` frente a los que definen los ficheros de plataforma |
| `check-kernel` | que `kernel.cpp` compile contra un doble de circle-stdlib |
| `check-bootconf` | el parser de `/boot.conf`, con ficheros que la gente escribe de verdad |
| `check-includes` | que toda función definida en una cabecera de `src/` sea `static`/`inline`/`constexpr`. Parece nimio: es lo que convierte un «multiple definition» en la placa en un fallo de dos segundos aquí |
| `check-init-order` | que `kernel.cpp` arranque con `CStdlibAppStdio::Initialize()` y llame a `mNet.Initialize()` **una** vez. Arrancar la red dos veces aborta la placa (`bcm54213.cpp`: `assert (!m_bInterruptConnected)`), y eso pasó en `.83` |
| `check-kernel-size` | un techo al tamaño de `kernel.o` compilado en el host: que un crecimiento bruto no se esconda dentro de «ya no arranca» |
| `check-net` | `bare_net.cpp`: elección de dispositivo (WLAN por `wpa_supplicant.conf`), las direcciones que recibe Circle y la línea de log de la red. **No** prueba la red: eso es la placa |
| `check-scaling` | relación de aspecto y uso de pantalla del escalador, por modo |
| `check-dynarec` | el recorrido de tablas de página que hace ejecutable la caché del JIT |
| `check-coreopts` | los ciclos de CPU que el frontend le pide al core |
| `check-resample` | el filtro de imagen, contra patrones con respuesta conocida |
| `check-storage` | la secuencia de vaciado de la tarjeta, contra un FatFs falso |
| `check-governor` | la tabla de niveles del governor y sus reglas de decisión |
| `check-portorder` | cuándo puede anunciarse el puerto de juegos |
| `check-dynarec-hook` | el hook del JIT, compilado contra las fuentes reales del core |
| `check-sources` | la lista de fuentes de este Makefile frente a la de DOSBox-core |
| `check-sf2reader` | el lector del `.sf2` que va en el binario, sobre ficheros que escribe el propio test |

`check-dynarec-hook` y `check-sources` necesitan `third_party/dosbox-core`; sin él
informan **OMITIDO con estado distinto de cero**, a propósito. Un check que no
puede mirar no es un check que pasa.

## Problemas típicos

**La placa se queda en la pantalla de colores del arranque.** Ese arcoíris lo pinta
el firmware **antes** de cargar el kernel, así que lo que falla es el kernel o lo
que hace en sus primeros microsegundos; y como todavía no hay framebuffer, no hay
log que leer. Ya pasó una vez, en `.83`: el port declaraba un `CScheduler` propio
además del que trae la clase base de circle-stdlib, y el constructor de `CScheduler`
empieza con un `assert` que aborta si ya existe uno; en una placa sin sistema
operativo un `assert` es `halt()`, o sea exactamente esta pantalla. Si vuelve a
pasar, lo primero que hay que mirar es **qué se construye dos veces** al heredar de
una clase de Circle o de circle-stdlib, y lo segundo que el `kernel=` de
`config.txt` corresponda a la placa (`[pi4]` incluye la Pi 400).

**`make` dice `Config.mk not found`.** Circle no está compilado. Ejecuta
`./scripts/setup.sh`.

**La compilación muere dentro de libc++ con errores sobre `__is_array` o
`__builtin_operator_new`.** El toolchain es viejo. Tiene que ser GCC 15.2 o
superior; ver [Entorno de compilación](#entorno-de-compilación). `make version` dice
qué compilador está usando el build.

**Un juego va demasiado lento.** Es la CPU emulada, no el port. Los ciclos los
responde el port, no se leen de `dosbox.conf` (el core reescribe esa variable
desde su tabla de opciones durante el arranque), así que cambiar `cycles` ahí no
hace nada. Si el panel muestra el reloj cayendo a 600 MHz mientras el juego sigue
pidiendo fotogramas, eso es otro fallo: ver
[la nota sobre el reloj en una Pi 3](#el-reloj-en-una-pi-3).

**La imagen no llena la pantalla.** Es la relación de aspecto respetándose. Un modo
320x200 es 4:3 en el hardware original, y estirarlo a 16:9 está mal. Usa
`display = 640x480` si quieres VGA exacto.

**No hay sonido por HDMI pero sí por el jack.** El problema es la pantalla, no el
port: `hdmi_drive=2` ya está en `config.txt`, y el port elige el jack cuando el
HDMI no tiene altavoces. `make AUDIO_DEVICE=pwm` fuerza el jack.

**El panel de estado se recorta por la derecha.** El modo es más estrecho de 1088
píxeles; ver [la nota sobre el ancho del panel](#display--anchoxalto).

**Va acelerado y los ciclos no lo arreglan.** Mira `bd` en el panel: si está por
encima de `W`, la máquina emulada avanza más rápido que su propio modo y la
evidencia está en el panel, no en el número de ciclos. Incluye la línea entera del
panel en cualquier informe.

## Estructura del repositorio

```
Makefile                  compilación, checks y objetivos de tarjeta
DOSBOX_REV                la revisión fijada de DOSBox-core
LICENSE                   el texto de la GPL-3.0, literal y sin modificar
NOTICE                    copyright, por qué GPL-3.0, obra combinada, agradecimientos
README.md                 el README principal (inglés)
README.es.md              este mismo documento, en español
src/kernel.cpp            la aplicación Circle y el bucle de frames
src/kernel.h
src/main.cpp              punto de entrada
src/platform/             todo lo que habla con Circle, FatFs o el firmware
src/dosbox-stub/          los pocos símbolos POSIX y MIDI que DOSBox necesita y
                          que el port tiene que aportar
scripts/                  puesta a punto, compilación, tarjetas, checks del host
  setup.sh                toolchain + circle-stdlib, por placa
  make-sd.sh              la tarjeta de una placa, desde cero (destructivo)
  update-sd.sh            una tarjeta que ya arranca (nunca borra)
sd/                       los ficheros que van a la tarjeta, tal como se entregan
patches/                  arreglos para código de terceros: *.patch (Circle, los
                          aplica scripts/setup.sh), dosbox-core/ (los aplica make fetch)
```

`third_party/`, `build/`, `opt/` y `sdcard/` se generan y están en `.gitignore`.

## Lecciones aprendidas

Estas son las trampas que costaron tiempo de verdad al sacar este port adelante.
Están aquí porque cualquiera que porte algo a Circle, o a bare metal en una
Raspberry Pi, va a pisar las mismas - y ninguna se ve desde el sofá.

### `cmdline.txt` no es un fichero de opciones: es una línea

Circle no lee `cmdline.txt` de la tarjeta. Se lo pide al firmware con
`PROPTAG_GET_COMMAND_LINE`, y lo que vuelve es **una sola cadena que se parte por
espacios nada más** (`doc/cmdline.txt` de Circle: *"Multiple options must be placed
on a single line delimited by a space character"*). Los saltos de línea son datos,
así que cada línea de comentario y cada salto pasan a formar parte del valor de la
opción anterior.

Y peor: `TPropertyTagCommandLine::String[2048]` en `circle/bcmpropertytags.h`, y
`CKernelOptions` se sale entero si se pasa:

```cpp
if (m_TagCommandLine.Tag.nValueLength >= sizeof m_TagCommandLine.String) return;
```

**Se tiran todas las opciones, sin un mensaje.** Este port llevó durante dos rondas
un `cmdline.txt` de 2623 bytes con comentarios, con `width=800 height=600` en la
línea 46, y la placa usó el modo por defecto del firmware porque Circle nunca vio
esa clave.

*Una línea, sin comentarios, por debajo de 2048 bytes.* `boot.conf` es lo contrario:
lo lee el propio port con `fopen`, así que ahí los comentarios están bien.

### Hay dos framebuffers antes de que DOSBox dibuje nada

`CStdlibAppStdio::Initialize()` crea el framebuffer de consola de Circle, dimensionado
desde `cmdline.txt`. Después este port crea el suyo. Pedirle al firmware otra
geometría en ese momento es un cambio de modo en caliente, que la propia
documentación de Circle avisa de que puede rechazar; y cuando medio funciona, la
pantalla acaba leyendo memoria donde la consola escribió texto, con la paleta de la
consola. Eso era la «basura»: no corrupción, sino un framebuffer que nadie iba a
repintar.

**Así que decide `cmdline.txt` y el port se adapta.** Todos los ficheros que dicen
fijar el modo de pantalla son una petición, y sólo uno de ellos se lee antes de que
exista el primer framebuffer. El port se negaba a arrancar cuando `boot.conf` y
`cmdline.txt` no coincidían, lo que convertía un desacuerdo cosmético entre dos
ficheros de texto en una placa muerta - peor que lo que denunciaba. Ahora escribe los
dos números, dice cuál está usando y sigue. Los scripts siguen escribiendo
`width=`/`height=` desde `boot.conf`, que es la razón de que editar `boot.conf` siga
funcionando cuando se rehace la tarjeta.

### `-Wunused-function` necesita generar código

`gcc -fsyntax-only` **no** avisa de una función estática a la que no llama nadie.
Una comprobación montada sobre `-fsyntax-only` anuncia «sin avisos» siendo incapaz
de ver esa clase de fallo; `-c` sí lo ve. La misma forma de error vale para las
pruebas: **una prueba que imprime un valor sin compararlo pasa cualquier sabotaje.**

### Una imagen quieta no es una máquina en reposo, y `fr` no es trabajo

La medición más difícil del governor, y la que necesitó tres intentos.

`fr 42254us` es lo que tardó `retro_run()`, y en una pantalla de texto la mayor
parte de eso es la máquina emulada **durmiendo** en su propio temporizador - así que
un prompt parece un frame que costó tres presupuestos. Eso es lo que mantenía una
Pi 3 a 1200 MHz sobre una pantalla que no hacía nada, a 63 °C.

Los contadores obvios son peores de lo que parece. Una máquina sana lee `pace 30/60`
o `35/70` con todo fluido, y un juego que repite su imagen - menús, barras de estado,
el hueco entre dos tics - se ve **igual** que un prompt a través de `pace`, de `bd` o
de su cociente. Se probaron dos reglas y las dos fallaron en la placa: «frame
idéntico es reposo» (bajaba el prompt, y también DOOM, y el audio se cortaba) y
«idéntico **y** barato es reposo» (DOOM bien, prompt clavado arriba).

Lo que los separa es la **duración**: un prompt de DOS deja la pantalla literalmente
idéntica durante minutos, y un juego repinta algo en segundos. Así que la regla
espera diez segundos antes de llamar reposo a una pantalla quieta. No es listo, es
observable, y equivocarse cuesta un nivel durante tres segundos.

### Aquí no se usa más de un núcleo

Circle sólo atiende interrupciones en el core 0, y DOSBox-core no es reentrante: sus
globales se tocan sin cerrojos. Así que el emulador corre en el core 0, en un solo
hilo, y `4 cores` en el panel es lo que tiene el SoC, no lo que usa el port. `fr` en
una pantalla de texto es sobre todo sueño, así que un número alto ahí no es una
petición de más núcleos.

### El firmware resta un borde de overscan a tu modo

En modos CEA (`hdmi_group=1`, los de TV) el firmware aplica por defecto un borde de
overscan de 48 píxeles por lado, y el framebuffer que asigna es *«the display's size
minus overscan»* - la frase está en la plantilla de `config.txt` del propio
firmware. En 1080p eso son 1824x984, no 1920x1080. Si un tamaño sale corto, busca
`disable_overscan=1` antes de sospechar del código.

## Licencia

**GNU General Public License versión 3.0**, en `LICENSE`.

Una licencia más permisiva no está disponible para la imagen, y no por elección: el
núcleo enlaza estáticamente Circle (GPL-3.0) y DOSBox-core (GPL-2.0-o-posterior),
así que el binario combinado tiene que ser GPL-3.0 y, si se distribuye, su código
fuente tiene que estar disponible. Este repositorio es ese código. `NOTICE` tiene
la línea de copyright, el razonamiento y la licencia de cada componente que acaba en
la imagen; `LICENSE` es el texto literal de la GPL-3.0, y nada más.

## Créditos

* **DOSBox-core** - el equipo de DOSBox, y Nikos Chantziaras por el port a
  libretro. <https://github.com/libretro/dosbox-core>
* **DOSBox** - el equipo de DOSBox. <https://www.dosbox.com>
* **Circle** - Rene Stange, el entorno C++ sin sistema operativo para Raspberry Pi.
  <https://github.com/rsta2/circle>
* **circle-stdlib** - Stephan Muehlstrasser.
  <https://github.com/smuehlst/circle-stdlib>
* Todo lo escrito para este port - **@mmoroca** y [arena.ai](https://arena.ai),
  2026.

### El reloj en una Pi 3

En una Pi 3 el reloj ARM lo manda el firmware: 600 MHz, 1200 MHz y 1,4 GHz son sus
escalones, y se mueve entre ellos por su cuenta. El port pide una frecuencia y el
firmware puede conceder otra: el panel muestra lo que el reloj *es*, no lo que se
pidió. Si marca 600 MHz mientras el emulador está claramente ocupado, el juego va
a la velocidad que permite el reloj y el sonido se entrecorta.

El veto térmico del governor no es la causa cuando el panel marca 60 °C o menos:
empieza a 80 °C, y `socmaxtemp=` en `cmdline.txt` sólo puede *bajarlo* (el rango
aceptado es 40-78). Poner `cpu_max_mhz` en `boot.conf` elimina el escalón entre
los niveles del governor, lo que hace el fallo más fácil de ver, pero no lo
arregla.

### Parches a código de terceros

`patches/` contiene arreglos para código de terceros, en **dos juegos**, porque los
dos árboles los trae un paso distinto y cada juego lo aplica el paso que es dueño
de su árbol:

| Juego | Árbol | Lo aplica |
|---|---|---|
| `patches/*.patch` | Circle (dentro de circle-stdlib) | `scripts/setup.sh` |
| `patches/dosbox-core/*.patch` | dosbox-core | `make fetch` |

**Los dos se aplican solos**, y aplicar un parche dos veces no es un error: cada
paso pregunta primero `git apply --reverse --check` y se salta lo que ya está en el
árbol, así que repetir `setup.sh` o `make fetch` sobre un clon existente es seguro.
`make check-rev` imprime la revisión fijada y dice de cada parche de dosbox-core si
está puesto, que es la forma más rápida de ver que un árbol está completo.

Eso cambió a propósito. Hasta la `.74` esta sección decía «aplicados a mano», con
los comandos de más abajo, y la consecuencia fue que un `git clone` seguido de un
`make` a secas producía un kernel que se paraba en una Pi 3, sin que nada dijera por
qué.  El juego de dosbox-core está cableado igual y por el mismo motivo: en la
revisión fijada y sin esos parches el árbol compila y arranca normal, sólo que con
un `COPY` mucho más lento de lo que tiene derecho a ser, y es justo la clase de
diferencia silenciosa que este proyecto no quiere tener.

`patches/circle-rpi3-usbstring.patch` arregla un aborto de Circle en la Pi 3. En
una Pi 3 `CUSBString::GetFromDescriptor()` pide un descriptor de cadena de 4 bytes,
y un dispositivo USB que responde con uno vacío (legal, y aceptado por la
comprobación de justo arriba) hace saltar `assert (m_pUSBString->bLength > 2)` en
`lib/usb/usbstring.cpp`, que detiene el sistema entero: un `assertion failed` en
rojo en pantalla tras la enumeración de dispositivos. Esa rama sólo existe para
`RASPPI <= 3`, así que una Pi 4 no la ejecuta nunca. El parche convierte la
aserción en la respuesta «sin nombre» que el llamante ya sabe manejar.

No hay que hacer nada: lo aplica `./scripts/setup.sh`. Para comprobar que ha
entrado:

```bash
git -C third_party/circle-stdlib/libs/circle \
    apply --reverse --check patches/circle-rpi3-usbstring.patch && echo "puesto"
make check-rev      # revisión fijada y qué parches de dosbox-core están puestos
```

El parche se aplica a Circle Step51.1.1, la revisión que trae circle-stdlib hoy.
Si Circle se mueve y un parche ya no encaja, `setup.sh` se para con el comando
`git apply --check` exacto que hay que ejecutar, en vez de compilar un kernel al
que le falta el arreglo.

El juego de dosbox-core son cuatro parches: tres sobre lo que cuesta un byte
copiado y uno sobre un número que DOS lee.

* `0001-imgmount-read-contiguous-sectors.patch` - `CDROM_Interface_Image::ReadSectors()`
  le pedía a la imagen un sector cada vez: `seek` + `read` de `sectorSize` bytes,
  una vez por sector, así que una lectura de 32 KB eran dieciséis de cada.  El
  parche pide de una vez toda la tirada cuando cae dentro de una sola pista y quien
  llama quiere el mismo tamaño de sector que la pista guarda, y cae al bucle por
  sector (que es el que nombra el sector malo en su mensaje de error) si la lectura
  única falla.  No ayuda con un `.bin` montado y leído como *cooked*, cuyo contenido
  va partido por los bytes de sincronismo y ECC.
* `0002-shell-copy-64k-buffer.patch` - el buffer propio de `COPY` pasa de `0x8000` a
  `0xF000` (61 440 bytes).  No puede pasar de ahí: DOSBox lleva la longitud de una
  lectura o escritura en un campo de 16 bits, así que 64 KB es un techo duro y 60 KB
  dejan el resto de un tamaño impar a una lectura corta normal.
* `0003-drive-iso-read-runs.patch` - el que importa para `IMGMOUNT -t iso`.  Ese
  montaje **no** lee por `ReadSectors()`: construye un `isoDrive`
  (`src/dos/drive_iso.cpp`) y lee cada fichero con `ReadSector()`, de un sector de
  2048 bytes en un sector - un `seekg()` y un `read()` sobre la imagen cada vez,
  treinta por cada buffer de 60 KB.  `0001` cubre el camino del dispositivo de CD
  (`-t cdrom`); éste le da a `isoFile::Read()` una tirada entera de sectores en una
  sola lectura, y los sectores parciales de los extremos siguen pasando por la caché
  de un sector.

Los tres parches cambian cuántas veces se le piden a la imagen los bytes de en
medio.  Ninguno cambia lo que ve DOS por lo demás: mismo directorio, mismos
ficheros, mismos mensajes de error.

## Agradecimientos

Inspirado por el trabajo de [@rtomasa](https://github.com/rtomasa) en Pi-DOS
(<https://github.com/rtomasa/Pi-DOS>), un DOSBox para Raspberry Pi bajo Linux, y el
reto propuesto por [@shaeon](https://github.com/shaeon) desarrollador de
ZXMetalCircle (<https://github.com/shaeon/ZXMetalCircle>).

No hay código copiado de ninguno de los dos proyectos. Lo que aportaron a éste es
la idea de que una Raspberry Pi puede ejecutar todo el software de un ordenador sin
un sistema operativo debajo, y la razón para intentarlo con DOSBox.
