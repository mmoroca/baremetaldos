# BM-DOS

**DOSBox sobre Raspberry Pi sin sistema operativo — con multijugador en red IPX por Ethernet/Wi-Fi y utilidad Setup tipo BIOS integrada.**

por [@mmoroca](https://github.com/mmoroca) con la ayuda de IA, 2026

<table>
  <tr>
    <td align="center" width="50%"><img src="images/SHOT0001.png" alt="Pantalla de bienvenida de BM-DOS y prompt de DOS"></td>
    <td align="center" width="50%"><img src="images/SHOT0002.png" alt="Partida multijugador IPX de DOOM en Raspberry Pi 400 con el panel de estado PetSis"></td>
  </tr>
  <tr>
    <td align="center" width="50%"><img src="images/SHOT0003.png" alt="The Secret of Monkey Island ejecutándose en BM-DOS"></td>
    <td align="center" width="50%"><img src="images/SHOT0004.png" alt="Leisure Suit Larry ejecutándose en BM-DOS"></td>
  </tr>
</table>

BM-DOS convierte una Raspberry Pi en una máquina DOS de la época. No hay Linux, ni
escritorio, ni gestor de ventanas: la Pi arranca directamente en el intérprete de
comandos de DOS, y los programas de MS-DOS funcionan. El mismo árbol de fuentes
compila para la Pi 3, la familia Pi 4 (incluidas la 400 y la CM4) y la Pi 5.

**Pensado para jugar en red local DOS sobre IPX:** BM-DOS levanta Ethernet o Wi-Fi
en segundo plano (DHCP o IP fija) e implementa **red IPX sobre UDP completa**
(`IPXNET STARTSERVER` / `IPXNET CONNECT`), permitiendo conectar varias Raspberry Pi
bare metal entre sí —o con PCs ejecutando DOSBox— para partidas LAN clásicas como
*DOOM* (`IPXSETUP.EXE`) directamente desde el prompt de DOS. Toda la configuración
(Wi-Fi, túnel IPX, ciclos de CPU, vídeo, SoundFonts MIDI y `[autoexec]`) se ajusta
en la propia Pi con la utilidad tipo BIOS integrada
**[BM-DOS Setup](#utilidad-bm-dos-setup)** (`F2`/`DEL` al arrancar o `Ctrl+F1` en
DOS); más detalles en [Red e IPX](#red-e-ipx).

<table>
  <tr>
    <td align="center" width="50%"><img src="images/SHOT0006.png" alt="Utilidad BM-DOS Setup — pestaña System"><br><sub><b>BM-DOS Setup Utility — System</b></sub></td>
    <td align="center" width="50%"><img src="images/SHOT0011.png" alt="Utilidad BM-DOS Setup — pestaña Save &amp; Exit"><br><sub><b>BM-DOS Setup Utility — Save &amp; Exit</b></sub></td>
  </tr>
</table>

---

## Inicio rápido (sin compilar)

1. Descarga `bm-dos-<fecha>.img.zip` de la [última release](https://github.com/mmoroca/baremetaldos/releases/latest). Una sola imagen arranca en Raspberry Pi 3, 4/400/CM4 y 5/500/CM5.
2. Escríbela en una microSD (8 GB o más) con Raspberry Pi Imager ("Use custom"), balenaEtcher o, en Linux:

   ```bash
   unzip -p bm-dos-<fecha>.img.zip | sudo dd of=/dev/sdX bs=4M status=progress conv=fsync
   ```

   **Comprueba antes el dispositivo con `lsblk`: una letra equivocada borra otro disco.**
3. Copia tus juegos de DOS a la carpeta `dos/` de la tarjeta (es FAT32 normal, vale cualquier ordenador).
4. Pon la tarjeta en la Pi, conecta HDMI y un teclado USB y enciende. Arranca directo a DOS. Pulsa **`F2`** o **`DEL`** al arrancar para la utilidad Setup (Wi-Fi, IPX, velocidad de CPU, MIDI), y **`Ctrl+F9`** para apagar de forma segura antes de cortar la corriente.

¿Prefieres compilarlo tú? Mira [Compilar desde cero](#compilar-desde-cero).

---

## Índice

- [Qué es](#qué-es)
- [Hardware](#hardware)
- [Recompilación rápida](#recompilación-rápida)
- [Entorno de compilación](#entorno-de-compilación)
- [Compilar desde cero](#compilar-desde-cero)
- [Ponerlo en una tarjeta](#ponerlo-en-una-tarjeta)
- [Utilidad BM-DOS Setup](#utilidad-bm-dos-setup)
- [Configuración: `boot.conf`](#configuración-bootconf)
- [Configuración: `cmdline.txt`](#configuración-cmdlinetxt)
- [Configuración: `config.txt` y `dosbox.conf`](#configuración-configtxt-y-dosboxconf)
- [MIDI con SoundFont](#midi-con-soundfont)
- [Red e IPX](#red-e-ipx)
- [CD-ROM USB e imágenes de disco (`IMGMOUNT`)](#cd-rom-usb-e-imágenes-de-disco-imgmount)
- [Teclas](#teclas)
- [Mandos USB](#mandos-usb)
- [El panel de estado](#el-panel-de-estado)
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
para este port. La imagen del núcleo es un único fichero de unos 6 MB, nombrado
según la placa (`kernel8-rpi4.img` en Pi 4).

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
| Red Ethernet y Wi-Fi (DHCP / IP fija) e IPX sobre UDP | funciona |
| Utilidad de configuración estilo BIOS (`F2`/`DEL` al arrancar, `Ctrl+F1` en DOS) | funciona |
| MT-32 / MT-32 ROM | no implementado (no hay emulación de MT-32 sin sistema operativo) |
| Imágenes de CD y de disquete en la tarjeta (`IMGMOUNT`) | funciona |
| Unidad de CD-ROM USB | discos de datos ISO 9660 en solo lectura |
| Memoria USB | archivos FAT12/FAT16/FAT32 montados como disco duro DOS |
| Módem telefónico | no implementado |
| Voodoo / 3dfx | no implementado |

La máquina emulada es un 486DX2-66 (24000 ciclos, un 0,5 % por encima de 23880)
salvo que se cambie en marcha o desde `[autoexec]`.

## Hardware

Cualquier Raspberry Pi desde la 3 en adelante, y los modelos posteriores en la
medida en que Circle los soporte. La placa se elige al compilar con `RASPPI`, y el
mismo árbol de fuentes cubre todas:

| `RASPPI` | Placas | Imagen del núcleo |
|---|---|---|
| `3` | Pi 3, Pi 3+, Zero 2 W | `kernel8.img` |
| `4` | **por defecto**: Pi 4, Pi 400, CM4 | `kernel8-rpi4.img` |
| `5` | Pi 5, Pi 500, CM5 | `kernel_2712.img` |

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

Probado en **Raspberry Pi 3**, **Raspberry Pi 4B** y **Raspberry Pi 400** con
una pantalla HDMI de 1080p (y compilado para Raspberry Pi 5).

## Recompilación rápida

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
/                      boot.conf, config.txt, cmdline.txt, kernel*.img, firmware
/dosbox/               dosbox.conf, saves/, system/soundfonts/
/dos/                  juegos y programas - vacío; los pones tú
/firmware/             firmware Broadcom brcmfmac* opcional (solo para Wi-Fi)
/wpa_supplicant.conf   opcional; si existe, selecciona Wi-Fi en vez de Ethernet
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
./scripts/update-sd.sh --dry-run
./scripts/update-sd.sh
./scripts/update-sd.sh --sdcard /run/media/$USER/DOSBOX
```

Una tarjeta puede llevar además el kernel de **todas** las placas: `config.txt`
elige uno por modelo (`[pi3]`, `[pi4]`, `[pi5]`), así que una sola tarjeta
arranca en Pi 3, Pi 4/400 y Pi 5 si las tres imágenes (`kernel8.img`,
`kernel8-rpi4.img`, `kernel_2712.img`) están en la raíz. `scripts/make-sd.sh`
prepara el kernel de la placa que has compilado (`RASPPI=3|4|5`); para hacer una
tarjeta multiplaca, copia los otros `kernel*.img` compilados en sus propios
árboles a la raíz de la tarjeta.

Cada kernel tiene que venir de una compilación de su propia placa: Circle es
específico de placa en tiempo de compilación (`-DRASPPI` y `-mcpu` salen de
`Rules.mk`, y el `configure -r` de `circle-stdlib` decide lo mismo en
`Config.mk`), así que una compilación no puede producir el kernel de otra placa.
`make-sd.sh` comprueba que la línea `kernel=` de `config.txt` para la placa
activa nombre un fichero que esté en la tarjeta.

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

## Utilidad BM-DOS Setup

No hace falta un PC para configurar BM-DOS. Pulsa **`F2`** o **`DEL`** durante
el mensaje de arranque (`Press F2 or DEL to enter Setup...`), o pulsa
**`Ctrl+F1`** desde dentro de DOS, para abrir la utilidad integrada **BM-DOS
Setup Utility** (pantalla azul y gris al estilo de las BIOS AMI clásicas).

Escala limpiamente en todas las resoluciones soportadas (1:1 en `640x480` y
escalada hasta `1920x1080`) y agrupa los ajustes habituales en seis pestañas:

* **System:** Resolución de pantalla (actualiza a la vez `boot.conf` y
  `cmdline.txt`), Disable Overscan (`config.txt`), Boot Log (`off`/`quiet`/`auto`),
  Distribución de teclado (actualiza `cmdline.txt` y `KEYB` en `[autoexec]`),
  techo de reloj ARM y límite térmico del SoC (`65`–`78` °C).
* **Hardware:** CPU Core (`dynamic`/`auto`/`normal`), CPU Cycles (`6000`–`60000`),
  salto de ciclos (`Ctrl+F11`/`Ctrl+F12`), memoria RAM (`4`–`64` MB), XMS, EMS y UMB.
* **Video/Audio:** Tarjeta de vídeo (`svga_s3`, `vgaonly`, `ega`, `cga`, `tandy`,
  `hercules`, `vesa_nolfb`, `vesa_oldvbe`), Joystick (`none`/`auto`/`2axis`/`4axis`),
  Sound Blaster (con puerto/IRQ/DMA en solo lectura), PC Speaker, Gravis
  Ultrasound (con puerto/IRQ/DMA en solo lectura), Tandy Sound y selector
  automático de SoundFonts `.sf2` en `/dosbox/system/soundfonts/`.
* **Network:** DHCP / IP fija / Off, Ethernet vs Wi-Fi (`country`, `SSID` y `PSK`
  en `/wpa_supplicant.conf`, o renombrado a `.disabled` al volver a Ethernet para
  conservar tus credenciales) y túnel IPX.
* **Autoexec:** interruptor `Run C:\AUTOEXEC.BAT` y editor de líneas de
  `[autoexec]` (añadir, editar, borrar y reordenar comandos).
* **Save & Exit:** **F10** guarda sólo los ficheros modificados de forma no
  destructiva (respetando comentarios y claves avanzadas), vacía la tarjeta SD y
  reinicia; **F9** carga valores optimizados para la placa detectada (Pi 3,
  Pi 4/400 o Pi 5) conservando tu red, Wi-Fi, teclado y autoexec; **ESC** sale
  sin guardar.

<table>
  <tr>
    <td align="center" width="50%"><img src="images/SHOT0006.png" alt="Utilidad BM-DOS Setup — System"><br><sub><b>System</b></sub></td>
    <td align="center" width="50%"><img src="images/SHOT0007.png" alt="Utilidad BM-DOS Setup — Hardware"><br><sub><b>Hardware</b></sub></td>
  </tr>
  <tr>
    <td align="center" width="50%"><img src="images/SHOT0008.png" alt="Utilidad BM-DOS Setup — Video/Audio"><br><sub><b>Video/Audio</b></sub></td>
    <td align="center" width="50%"><img src="images/SHOT0009.png" alt="Utilidad BM-DOS Setup — Network"><br><sub><b>Network</b></sub></td>
  </tr>
  <tr>
    <td align="center" width="50%"><img src="images/SHOT0010.png" alt="Utilidad BM-DOS Setup — Autoexec"><br><sub><b>Autoexec</b></sub></td>
    <td align="center" width="50%"><img src="images/SHOT0011.png" alt="Utilidad BM-DOS Setup — Save &amp; Exit"><br><sub><b>Save &amp; Exit</b></sub></td>
  </tr>
</table>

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
| **Pi 3** | **`640x480`** | VGA 1:1 con mínimo coste de escalado: sostiene 70 fps en *Monkey Island* (20000 ciclos) y DOOM IPX fluido (14000 ciclos) | `800x600` si los juegos son ligeros |
| **Pi 4 / Pi 400** | **`1280x720`** | por defecto: nítido en 1080p, sostiene 70 fps a 24000 ciclos con el escalador rápido y DMA asíncrono | `1920x1080` con juegos ligeros |
| **Pi 5 y posteriores** | **`1280x720` en adelante** | margen de sobra para escalado y copia | `1920x1080` |

Los otros valores existen por algo:

| Valor | Cuándo |
|---|---|
| `1920x1080` | nativo en una pantalla 1080p; el máximo de píxeles a copiar |
| `1024x768` | monitores 4:3 y juegos de la era VGA |
| `800x600` | opción 4:3 más ligera para placas modestas o juegos exigentes |

Si el modo se rechaza, se prueba el siguiente hacia abajo automáticamente, así que
un valor no soportado no puede dejar una pantalla negra.

> **`cmdline.txt` manda.** Circle crea su propia consola antes de que este port cree
> la suya, y su tamaño sale de `width=` / `height=` en `cmdline.txt`, no de aquí. Dos
> geometrías distintas son un cambio de modo en caliente, que es lo que dejaba la
> pantalla llena de basura. Así que gana la consola: el port se adapta a lo que
> `cmdline.txt` le dio y, si esta línea dice otra cosa, **arranca igual** y el log
> dice qué fichero se usó - ver [Configuración: `cmdline.txt`](#configuración-cmdlinetxt).
> Los scripts escriben esta línea en `cmdline.txt` al construir la tarjeta, que es
> por lo que sigue teniendo sentido editarla aquí y relanzar
> `scripts/update-sd.sh`; para una tarjeta que ya existe, el que manda es `cmdline.txt`.

> **Nota sobre el ancho del panel de estado.** Pulsa **`PetSis`** para rotar
> entre 4 vistas: **Básico** (~54 caracteres, cabe en `640x480`),
> **Rendimiento + Audio** (~66–78 caracteres, cabe en `640x480`), **Completo**
> (~134–150 caracteres, para `1280x720`+) y **Oculto**. Las dos vistas compactas
> muestran siempre `net <IP>` al final cuando la red está activa, así que la IP
> es visible incluso a `640x480`.

### `boot_log = auto | quiet | off`

Controla el registro de arranque en pantalla y en `log_file` (el recuadro de
bienvenida de BM-DOS aparece siempre al arrancar):

* **`off`** (por defecto en `sd/boot.conf`): arranque limpio — sólo el recuadro
  de bienvenida, sin líneas de progreso en pantalla y **sin escribir fichero de
  log en la tarjeta SD**. Los fallos de arranque siguen mostrándose para que un
  error nunca parezca una placa muerta.
* **`quiet`**: recuadro de bienvenida, progreso del port y `log_file` en SD,
  ocultando las ~40 líneas de configuración que emite DOSBox-core.
* **`auto`**: todo (progreso del port, log del core y `log_file` en SD). Útil
  para diagnosticar un problema.

### `log_file = off | RUTA`

Vuelca el log completo de Circle (port, red, WLAN, audio y mensajes del core) a un
fichero en la tarjeta SD, sobrescrito en cada arranque, con búfer (4 KB / 2 s) para
no frenar la emulación y vaciado al apagar limpiamente.

* Activo cuando `boot_log` es `quiet` o `auto` (`sd/boot.conf` incluye
  `log_file = SD:/dosbox.log`, que permanece inactivo mientras `boot_log = off`).
* Pon `log_file = off` si quieres ver `boot_log` en pantalla sin escribir ningún
  fichero en la tarjeta SD.

### `net = dhcp | off`, `ip`, `netmask`, `gateway`

Configura la pila TCP/IP de Circle y el túnel IPX de DOSBox:

* `net = dhcp` (por defecto): pide una dirección IPv4 por DHCP.
* `net = off`: no arranca la pila de red en absoluto.
* `ip = 192.168.1.50`: escribir una `ip =` desactiva DHCP automáticamente
  (`netmask` toma `255.255.255.0` si se omite; `gateway` es opcional).

Ethernet frente a Wi-Fi se elige automáticamente según el contenido de la tarjeta
(ver [Red e IPX](#red-e-ipx)).

### `cpu_max_mhz = N`

El techo que puede usar el governor del reloj, en MHz. El governor construye sus
niveles a partir del mínimo y máximo del firmware de cada placa (por ejemplo
`600/1200` en Pi 3, `600/1500` en Pi 4B, `600/1500/1800` en Pi 400,
`600/1500/2400` en Pi 5) y sólo baja de escalón cuando el reloj inferior puede
sostener con holgura la carga actual. `0` (por defecto) deja que el firmware decida
lo que la placa puede hacer. Es un techo, no una velocidad fija: el governor sigue
bajando a 600 MHz cuando el prompt de DOS está en reposo.

### Elegir la velocidad de la CPU emulada (ciclos)

`display` decide el coste de *dibujar*; `cycles` decide el coste de *emular*. Son
los dos números que marcan la diferencia entre un juego fluido y uno que da saltos.

El valor por defecto al arrancar es **24000 ciclos** (clase 486DX2-66, holgado en
Pi 4 / Pi 400 y Pi 5), y `cycleup`/`cycledown` en `dosbox/dosbox.conf` son `2000`
para que una pulsación sea más o menos una generación de máquina. En una **Pi 3**,
el rango práctico es `14000` a `20000` (por ejemplo `14000` para DOOM en red IPX,
`20000` para *Monkey Island*).

Cómo cambiar los ciclos:

- **En BM-DOS Setup:** pulsa **`F2`/`DEL`** al arrancar (o **`Ctrl+F1`** en DOS)
  y ajusta **Hardware → CPU Cycles** (`6000`–`60000`), luego pulsa **F10**.
- **En marcha:** **Ctrl+F11 / Ctrl+F12** mueven los ciclos en pasos de `cycleup` /
  `cycledown` (`2000` con el fichero que se entrega).
- **En `/dosbox/dosbox.conf`:** edita `[cpu] cycles=fixed N` directamente (el
  core lo respeta al arrancar gracias a `dosbox_core_option_handling = "disable"`
  en `src/platform/bare_coreopts.h`), o ejecuta `config -set cycles=fixed N` en `C:\>`.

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

Cómo usarla: elige la máquina que espera el juego, ajusta en marcha con
Ctrl+F11/F12 hasta el valor que *vaya bien* y guárdalo en **BM-DOS Setup** o en
`[cpu] cycles=fixed N` de `/dosbox/dosbox.conf`. Si el panel marca `pace` muy
por debajo de lo que refresca el modo (`W`), se le está pidiendo a la máquina
emulada más de lo que el anfitrión puede dar, y la respuesta es **menos ciclos o
un `display` más pequeño**, en ese orden.

### `mode = auto | performance | powersave`

Se parsea y se valida, pero todavía no se aplica: hacerlo significaría pisar al
governor, y eso no está en este hito. Cualquier valor distinto de `auto` produce un
aviso en el log.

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
loglevel=4 logdev=tty1 keymap=es usbpowerdelay=500 width=1280 height=720 socmaxtemp=75
```

Son 87 bytes. `width=` y `height=` se reescriben desde `boot.conf` cada vez que se
hace o se actualiza una tarjeta.

### Las opciones que importan en este port

| Opción | Valores | Qué hace aquí |
|---|---|---|
| `width=` / `height=` | hasta `1920` / `1080` | **El modo de pantalla, y gana sobre `boot.conf`.** Son los píxeles a los que el port convierte cada frame emulado, así que el coste por frame es proporcional a ellos. Sin poner, Circle le pide al firmware el tamaño propio de la pantalla, que llega con el borde de overscan ya restado. La tabla de modos por placa está [más arriba](#configuración-bootconf). |
| `loglevel=` | `0` pánico ... `4` debug, `5` traza | **Es un techo de severidad, no un filtro de destino.** `4` (el valor de Circle por defecto) enseña todo hasta debug; `0`, sólo los pánicos. **No** elige dónde va el log: `boot_log = off` / `quiet` en `boot.conf` controla qué se pinta en pantalla, y `log_file = off` controla `SD:/dosbox.log`. |
| `logdev=` | `tty1` (pantalla), `ttyS1` (UART) | Dónde escribe el logger de Circle. `tty1` en una placa sin cable serie. En una Pi 5 el UART es `ttyS11`. |
| `keymap=` | `DE` `DV` `ES` `FR` `IT` `UK` `US` | La distribución **física** que decodifica Circle, para que el informe USB de la tecla rotulada `ñ` sea el correcto. **No tiene nada que ver** con la distribución que DOSBox entrega a la máquina emulada, que sigue siendo US salvo que `KEYB` / `keyboardlayout` diga otra cosa en `dosbox.conf`. Este port le pasa a DOSBox códigos de uso USB y no consulta el keymap de Circle, así que la línea está para la capa de consola (el logger de Circle, la terminal) y no para la máquina emulada. |
| `usbpowerdelay=` | `200` ... `8000` ms | Retardo entre dar corriente a un puerto y hablar con el dispositivo. Aquí `500`; súbelo si en el arranque se pierde un teclado o un pincho en una placa con hub. |
| `socmaxtemp=` | `40` ... `78` °C | La temperatura que el governor del port trata como veto térmico: al alcanzarla, el reloj baja un nivel (como mucho uno cada 2 s) y no vuelve a subir hasta enfriarse. **Mantenerla en `40`..`78`**: `CKernelOptions` de Circle rechaza cualquier valor por encima de `78` y cae silenciosamente a **`60` °C**, provocando bajadas de reloj prematuras. La tarjeta entrega `75`. |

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
* **`core = dynamic|auto|normal`** elige el JIT. `dynamic` es el valor por
  defecto en `sd/dosbox.conf` y usa el recompilador dinámico AArch64 tanto en
  modo real como en modo protegido. `auto` usa el intérprete en modo real y pasa
  al JIT en modo protegido; `normal` fuerza el intérprete (útil si algún juego
  concreto se comporta mal con el JIT).
* **`[ipx] ipx=true`** activa el túnel IPX sobre UDP integrado de DOSBox
  (activado por defecto en `sd/dosbox.conf`; ver [Red e IPX](#red-e-ipx)).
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

## Red e IPX

BM-DOS incluye la pila TCP/IP de Circle (Ethernet y Wi-Fi integrada) y el túnel
**IPX sobre UDP** de DOSBox (`C_IPX=1`, implementado sobre `CSocket` de Circle en
`src/platform/bare_sdlnet.cpp`). Una placa con BM-DOS puede jugar partidas en red
local contra otras placas BM-DOS (Pi 3, Pi 4/400, Pi 5) o contra DOSBox en PC
dentro de la misma red.

### Ethernet frente a Wi-Fi

La interfaz se elige automáticamente según la tarjeta (`src/platform/bare_net.cpp`):

* **Sin `/wpa_supplicant.conf` en la tarjeta** -> **Ethernet**.
* **Con `/wpa_supplicant.conf` en la raíz de la tarjeta** -> **Wi-Fi (WLAN)**.

Para usar Wi-Fi hacen falta dos cosas en la tarjeta SD:

1. **Firmware WLAN de Broadcom** en `/firmware/` (se descarga con el Makefile de
   Circle):
   ```bash
   make -C third_party/circle-stdlib/libs/circle/addon/wlan/firmware
   # copia los ficheros brcmfmac* en /firmware/ de la tarjeta SD
   ```
   (Cada modelo de Pi carga los ficheros de su chip: p. ej. `brcmfmac43430-sdio.*`
   en Pi 3, `brcmfmac43455-sdio.*` en Pi 4B / Pi 5, `brcmfmac43456-sdio.*` en Pi 400.)
2. **`/wpa_supplicant.conf`** en la raíz de la tarjeta SD, con una línea superior
   `country=` (obligatoria para el supplicant de Circle):
   ```conf
   country=ES
   network={
       ssid="MiRed"
       psk="MiClave"
   }
   ```

Por defecto `boot.conf` usa `net = dhcp` y levanta la conexión en segundo plano
para que un cable desconectado o un router lento nunca bloqueen la entrada a DOS.
Pulsa **`PetSis`** para ver en el panel la progresión `net ...` ->
`net DHCP...` -> `net 192.168.x.x`. Para usar IPv4 fija, descomenta `ip =` (y
opcionalmente `netmask =` / `gateway =`) en `/boot.conf`; para desactivar la red
por completo, pon `net = off`.

### Jugar por IPX

`sd/dosbox.conf` viene con `[ipx] ipx=true`. Dentro de DOS:

```dos
rem En la máquina anfitriona (abre el puerto UDP 213):
IPXNET STARTSERVER

rem En cada cliente (usa la IP que muestra PetSis en el anfitrión):
IPXNET CONNECT 192.168.1.50

rem Diagnóstico opcional:
IPXNET STATUS
IPXNET PING
```

Una vez conectado, lanza el asistente IPX del juego (por ejemplo `IPXSETUP.EXE` en
DOOM). Comprobado en hardware real entre Pi 3, Pi 4B y Pi 400.

## Memorias USB (`MOUNT`)

Conecta una memoria USB FAT12, FAT16 o FAT32 antes de arrancar:

```dos
MOUNT -usb
MOUNT E USB1
E:
DIR
```

Los archivos existentes se pueden leer y escribir. `USB1`, `USB2` y `USB3`
seleccionan los tres primeros discos USB; las unidades ópticas usan la
numeración independiente `USBCD`. También se admite `MOUNT E USB1 -t hdd`,
montar una carpeta como `MOUNT E "USB1:/DOS Games"` y añadir `-label JUEGOS`.
`MOUNT` sin argumentos muestra las unidades DOS montadas.

Se admite FAT directamente en el dispositivo y la primera partición FAT
utilizable de un MBR. Esta configuración no admite exFAT, NTFS ni GPT.
Se conserva el sistema de archivos existente y se informa del espacio libre
respetando los límites de tamaño de DOS.

Cierra los archivos, cambia a otra unidad y ejecuta `MOUNT -u E` antes de
retirar la memoria. Si hay archivos DOS abiertos o falla el vaciado, la unidad
sigue montada. Desmonta todas las letras que usen la misma memoria.
Ctrl+F9 también vacía los volúmenes USB durante el apagado.

## CD-ROM USB e imágenes de disco (`IMGMOUNT`)

Conecta una unidad óptica USB compatible con Mass Storage Bulk-Only Transport
antes de arrancar. Inserta un disco de datos ISO 9660 y móntalo desde DOS:

```dos
IMGMOUNT D USBCD1 -t cdrom
DIR D:\
```

`USBCD1` es la primera unidad óptica detectada. Las siguientes se numeran
`USBCD2`, etc. Las consultas de directorio detectan los cambios de disco y
recargan la etiqueta, el directorio raíz y la caché, incluso con discos de
igual capacidad. Si la unidad está vacía o cargando, devuelve un error de
lectura; repite la operación cuando esté lista. Cierra los archivos antes de
cambiar el disco. También puedes usar `IMGMOUNT -u D` y montar el siguiente.
Las unidades físicas permiten leer datos ISO 9660 y audio CD digital.
Se admiten hasta 99 pistas; en discos mixtos, el sistema de archivos debe
estar en la primera pista. El límite de datos sigue siendo 2 GiB.

El audio se mezcla en la salida de sonido configurada de la Pi mediante
el canal `CDAUDIO`. Los juegos pueden controlarlo por MSCDEX.

Mientras se produce audio PCM audible, el governor mantiene margen de CPU
incluso en una pantalla estática, respetando el techo de reloj y el veto térmico.
La salida acumula 80 ms antes de empezar y conserva las escrituras parciales.
Los cuadros sin cambios conservan la imagen mostrada y evitan repetir el
escalado y la transferencia DMA mientras el audio necesita tiempo de CPU.
El mezclador entrega bloques de unos 10 ms sin esperar al vídeo. La acumulación
inicial ocurre una sola vez: una cola vacía nunca retrasa los bloques nuevos.
`MIXER /AUDIOSTATS` muestra la ocupación, las muestras descartadas o saturadas,
los rellenos DMA incompletos, los cuadros ausentes y la mayor pausa entre bloques.
La ocupación de la cola no incluye el audio que ya está en los búferes DMA.
Para probarlo:

```dos
CDPLAY LIST
CDPLAY PLAY 2
CDPLAY PAUSE
CDPLAY RESUME
CDPLAY STATUS
CDPLAY STOP
```

La unidad predeterminada es D:; `CDPLAY E: PLAY 2` selecciona otra.
Las pistas de datos se rechazan para reproducción. Los CD de audio se montan
con el mismo comando `IMGMOUNT`. La unidad debe admitir extracción digital
MMC con `READ TOC` y `READ CD`. En USBODE, usa CUE/BIN o CHD con pistas de audio.

Con USBODE, espera a que el emulador esté listo y su imagen esté montada antes
de arrancar BM-DOS. Si USBODE arranca después, mantenlo encendido y conectado,
y reinicia BM-DOS con Ctrl+Alt+Del antes de montar el disco. Los dispositivos
USB se detectan durante el arranque.

DOSBox también monta imágenes de disco guardadas en la tarjeta SD.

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
| `F2` / `DEL` *(al arrancar)* | abrir la utilidad BM-DOS Setup |
| `Ctrl+F1` *(en DOS)* | detener DOSBox y abrir BM-DOS Setup |
| `PetSis` | rotar panel de estado (Básico / Rend.+Audio / Completo / Oculto) |
| `Ctrl+Alt+Del` | vaciar la tarjeta SD y reiniciar BM-DOS de forma segura |
| `Ctrl+Alt+PetSis` | reinicio inmediato por hardware (emergencia) |
| `Ctrl+F9` | apagar de forma segura; después se puede cortar la corriente |
| `Alt+Pause` | pausar / reanudar la máquina emulada |
| `Ctrl+F5` | captura de pantalla en `/DOSBOX/SHOTnnnn.BMP` *(también en Setup y en el aviso de arranque)* |
| `Ctrl+F11` / `Ctrl+F12` | ciclos emulados, 2000 por pulsación |

Cortar la corriente **no** es una forma segura de parar la máquina: el FAT de la
tarjeta y la caché de escritura de la propia SD pueden dejar `dosbox.conf`, un
montaje o un fichero de partida a medio escribir, y en una Pi sin sistema operativo no hay
comprobación de sistema de ficheros que lo arregle después. `Ctrl+F9` vacía la
tarjeta, lo dice en el panel y sólo entonces dice que se puede cortar. Si el
vaciado falla, dice eso en su lugar, con el código de error de la propia tarjeta.

## Mandos USB

BM-DOS soporta tanto mandos USB reconocidos por Circle (Xbox 360/One,
PlayStation, Switch, 8BitDo) como mandos USB HID genéricos (por ejemplo, mandos
USB tipo SNES de 2 ejes). El comportamiento sigue el ajuste `joysticktype` de
`[joystick]` en `/dosbox/dosbox.conf` (también configurable en **BM-DOS Setup ->
Video/Audio -> Joystick**):

| `joysticktype` | Puerto de juegos DOS | Controles |
|---|---|---|
| **`auto` / `2axis`** *(por defecto)* | 2 ejes, **sólo 2 botones** (botones 0 y 1) | **Stick izquierdo y D-pad:** ejes 1/2. **Botones:** sólo se exponen 2 botones DOS (Xbox `A`/`B`; en mandos USB tipo SNES de 4 botones frontales, `X`/`Y` replican `A`/`B` para cubrir ambos cableados USB habituales). **Ratón emulado:** stick derecho mueve el puntero, `R`/`RB` = clic izquierdo, `L`/`LB` = clic derecho, `LT`/`L2` = más rápido, `RT`/`R2` = más lento. |
| **`4axis`** *(o `4axis_2`, `fcs`, `ch`)* | 4 ejes, **4 botones** (botones 0–3) | **Stick izquierdo y D-pad:** ejes 1/2. **Stick derecho:** ejes 3/4. **Botones frontales** (`A`/`B`/`X`/`Y` en Xbox/PS o los 4 botones frontales en mandos USB tipo SNES): los 4 botones DOS por separado. **La emulación de ratón se desactiva.** |
| **`none`** | desactivado | El puerto de juegos permanece desactivado aunque haya un mando USB conectado. |

> **Consejo:** Incluso con un mando USB tipo SNES de 2 ejes, cambiar **Joystick**
> a `4axis` en **BM-DOS Setup** desbloquea sus **4 botones frontales** de forma
> independiente en juegos DOS que soportan 4 botones (como *Jazz Jackrabbit*) y
> desactiva la emulación de ratón en `L`/`R`.

El teclado virtual de libretro viene desactivado (BM-DOS está pensado para usarse
con teclado y ratón físicos) y no hay keymapper interactivo.

## El panel de estado

`PetSis` muestra una línea en una franja al pie de la pantalla sobre la que el
emulador nunca dibuja. Es un diagnóstico, así que viene apagado.

```
Pi 400  4 cores  600 MHz  43C  L0/3 idle over0  pace 70/70 w55% bd70 dup 0  fr 5800us  HDMI 1397/5292  drop 0  net 192.168.1.50
└─┬──┘  └──┬──┘  └──┬───┘  └┬┘  └──────┬──────┘  └───────────┬────────────┘  └──┬──┘  └────┬─────┘  └──┬─┘  └──────┬───────┘
  placa   núcleos reloj   temp   governor            ritmo y avances         coste frame  audio    descartes      red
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

### `dup N`, `drop N`, `HDMI n/m`, `net ...`

`dup` son los frames que el core pidió repetir (la misma imagen otra vez) por
segundo; `drop` son muestras de audio descartadas por segundo; `HDMI 1397/5292` es
la cola del dispositivo de audio en frames de hardware. Las constantes son
normales. Un `drop` que sube sin parar mientras el sonido entrecorta, no.

`net` muestra el estado de la red: `net off` (`net = off` en `boot.conf`),
`net ...` (levantando enlace / asociación Wi-Fi), `net DHCP...` (enlace activo,
esperando dirección DHCP) o `net 192.168.x.x` (listo, con la dirección IPv4 de la
placa).

## Cómo funciona

El port es un **frontend libretro** para un único core. DOSBox-core se escribió
como core libretro, así que espera un anfitrión que registre callbacks (vídeo,
audio, entrada, entorno, log) y llame a `retro_run()` una vez por frame. Todo lo
que hay debajo es de este port:

* `src/kernel.cpp` - la aplicación Circle: orden de arranque, inicio de red, bucle
  de frames, el pacer, el panel de estado.
* `src/platform/bare_libretro.cpp` - el frontend libretro: callbacks, opciones,
  teclas, apagado.
* `src/platform/bare_video.cpp` - framebuffer, escalado rápido, presentación por
  DMA asíncrono con doble búfer, relación de aspecto, ranuras del panel, capturas.
* `src/platform/bare_audio.cpp` - salida HDMI y PWM, remuestreo.
* `src/platform/bare_thread.cpp` - el sustituto monohilo del hilo del emulador de
  DOSBox-core, sobre el planificador cooperativo de Circle.
* `src/platform/bare_sysinfo.cpp` y `governor_policy.h` - el governor del reloj
  ARM, su tabla de niveles y sus reglas de holgura proporcional.
* `src/platform/bare_dynarec.cpp` - la caché de código que necesita el JIT y que
  el hardware sin sistema operativo no da por sí solo.
* `src/platform/bare_net.{h,cpp}` y `bare_sdlnet.{h,cpp}` - selección Ethernet /
  WLAN y capa `SDL_net` UDP sobre `CSocket` de Circle para IPX.
* `src/platform/bare_logtee.{h,cpp}` - copia con búfer del log a la tarjeta SD
  (`log_file =`).
* `src/platform/bare_freespace.cpp` y `bare_space.h` - espacio libre real de `C:`
  mediante `f_getfree()` de FatFs.
* `src/platform/bare_storage.h` - el vaciado de la tarjeta, que es lo que hace de
  `Ctrl+F9` una forma segura de parar la máquina.

Tres decisiones explican el resto:

1. **El ritmo es el del modo, no 60.** Con `RUN_SYNC` el core vuelve de
   `retro_run()` una vez por frame emulado, así que un modo de texto de 70 Hz
   vuelve 70 veces por segundo. Marcarlo a 60 haría correr la máquina un 17 % más
   lenta, y ningún número de ciclos lo arregla, porque los ciclos deciden cuánto
   trabajo cabe en un frame, no cuántos frames ocurren por segundo.
2. **El reloj se decide en marcha.** El governor arranca a 600 MHz, mide el coste
   de cada frame contra el presupuesto que implica el modo, sube sólo cuando los
   frames no caben mientras la imagen cambia, y baja sólo cuando el escalón
   inferior puede sostener la carga con holgura (`75 % × inferior/actual`).
3. **Todo lo que se puede probar en un PC se prueba en un PC.** La compilación
   tiene cientos de comprobaciones en el anfitrión repartidas en 18 objetivos de
   `check-host`, contra dobles de Circle y FatFs, porque un check que necesita la
   placa es un check que se ejecuta dos veces por semana.

## Pruebas

```bash
make check-host      # todo lo que corre en el anfitrión, sin toolchain
make check           # sólo rutas de inclusión y cabeceras
make distclean       # borra build/ y third_party/ (conserva opt/)
```

`check-host` ejecuta 18 objetivos:

| Objetivo | Qué comprueba |
|---|---|
| `check-platform` | los símbolos que promete `bare_env.h` frente a los que definen los ficheros de plataforma |
| `check-kernel` | que `kernel.cpp` y los módulos de plataforma compilen limpios contra dobles de Circle |
| `check-bootconf` | el parser de `/boot.conf`, con ficheros que la gente escribe de verdad |
| `check-setup` | lectura/escritura no destructiva de BM-DOS Setup, defaults, validadores y teclados (`bare_setup_cfg.h`) |
| `check-input` | diferenciador de reportes USB HID, orden de modificadores, LEDs de bloqueo y rollover (`bare_hid_diff.h`) |
| `check-logtee` | la copia con búfer del log a SD, reentrada y descarte (`bare_logtee.cpp`) |
| `check-net` | selección Ethernet/WLAN, formato IPv4 y estados del panel (`bare_net.cpp`) |
| `check-sdlnet` | la capa `SDL_net` UDP de IPX contra stubs en el anfitrión |
| `check-scaling` | relación de aspecto y uso de pantalla del escalador, por modo |
| `check-dynarec` | el recorrido de tablas de página que hace ejecutable la caché del JIT |
| `check-coreopts` | los ciclos de CPU que el frontend le pide al core |
| `check-status` | formato y ajuste de líneas de la capa de estado |
| `check-sf2reader` | el lector del `.sf2` que va en el binario, sobre ficheros que escribe el propio test |
| `check-resample` | el filtro de imagen, contra patrones con respuesta conocida |
| `check-storage` | la secuencia de vaciado de la tarjeta y la aritmética de espacio libre de 16 bits, contra un FatFs falso |
| `check-governor` | la tabla de niveles del governor, el umbral de holgura proporcional y las reglas de reposo |
| `check-portorder` | cuándo puede anunciarse el puerto de juegos |
| `check-dynarec-hook` | el hook del JIT, compilado contra las fuentes reales del core |

Además existen `make check-sources` (compara la lista de fuentes de este Makefile
con la de DOSBox-core) y `make check-rev` (comprueba `DOSBOX_REV` y los cinco
`patches/dosbox-core/*.patch`). `check-dynarec-hook` y `check-sources` necesitan
`third_party/dosbox-core`; sin él informan **OMITIDO con estado distinto de cero**,
a propósito. Un check que no puede mirar no es un check que pasa.

## Problemas típicos

**`make` dice `Config.mk not found`.** Circle no está compilado. Ejecuta
`./scripts/setup.sh`.

**La compilación muere dentro de libc++ con errores sobre `__is_array` o
`__builtin_operator_new`.** El toolchain es viejo. Tiene que ser GCC 15.2 o
superior; ver [Entorno de compilación](#entorno-de-compilación). `make version` dice
qué compilador está usando el build.

**Un juego va demasiado lento.** Ajusta la velocidad de la CPU emulada en marcha
con **Ctrl+F11 / Ctrl+F12**, o fíjala de forma permanente en **BM-DOS Setup**
(`F2`/`DEL` al arrancar o `Ctrl+F1` en DOS → **Hardware → CPU Cycles**) o en
`[cpu] cycles=fixed N` de `/dosbox/dosbox.conf` (por ejemplo `14000`–`20000` en
una Pi 3). Si aun así faltan frames, baja **System → Display Resolution** (por
ejemplo `640x480`).

**La imagen no llena la pantalla.** Es la relación de aspecto respetándose. Un modo
320x200 es 4:3 en el hardware original, y estirarlo a 16:9 está mal. Usa
`display = 640x480` si quieres VGA exacto.

**No hay sonido por HDMI pero sí por el jack.** El problema es la pantalla, no el
port: `hdmi_drive=2` ya está en `config.txt`, y el port elige el jack cuando el
HDMI no tiene altavoces. `make AUDIO_DEVICE=pwm` fuerza el jack.

**El panel de estado se recorta por la derecha.** El modo es más estrecho de 1280
píxeles; ver [la nota sobre el ancho del panel](#display--anchoxalto).

**Va acelerado y los ciclos no lo arreglan.** Mira `bd` en el panel: si está por
encima de `W`, la máquina emulada avanza más rápido que su propio modo y la
evidencia está en el panel, no en el número de ciclos. Incluye la línea entera del
panel en cualquier informe (o activa `log_file = SD:/dosbox.log` en `boot.conf`).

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

Los contadores obvios son peores de lo que parece: un juego que repite su imagen -
menús, barras de estado, el hueco entre dos tics - se ve **igual** que un prompt
con cualquier métrica de un solo fotograma (`pace`, `bd` o `fr`). Se probaron dos
reglas y las dos fallaron en la placa: «frame idéntico es reposo» (bajaba el
prompt, y también DOOM, y el audio se cortaba) y «idéntico **y** barato es reposo»
(DOOM bien, prompt clavado arriba).

Lo que los separa es la **duración**: un prompt de DOS deja la pantalla literalmente
idéntica durante minutos, y un juego repinta algo en segundos. Así que la regla
espera diez segundos (`700` frames a 70 Hz, calculando el hash directo sobre los
píxeles de origen sin copia) antes de llamar reposo a una pantalla quieta. Y en
activo, bajar desde un reloj alto usa un **umbral de holgura proporcional**
(`75 % × inferior/actual`) para que una Pi 3 a 1200 MHz nunca baje a 600 MHz salvo
que la carga también quepa con holgura a 600 MHz.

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
* Todo lo escrito para este port - **@mmoroca** con la ayuda de IA, 2026.

### El reloj en una Pi 3

En una Pi 3 el firmware expone dos escalones de reloj ARM (`600 MHz` y `1200 MHz`,
o `1400 MHz` en una Pi 3B+). El governor arranca a `600 MHz`, sube al nivel
superior cuando los frames pasan del 90 % del presupuesto, y sólo vuelve a
`600 MHz` tras 10 segundos de pantalla quieta o cuando el coste del frame baja del
umbral de holgura proporcional (`37 %` del presupuesto a 1200 MHz, equivalente a
menos del 75 % a 600 MHz).

Para el veto térmico, `socmaxtemp=` en `cmdline.txt` debe mantenerse en el rango
que acepta Circle (`40`-`78`; `sd/cmdline.txt` entrega `75`). Un valor por encima
de `78` hace que `CKernelOptions` de Circle caiga a `60` °C, recortando el reloj
antes de tiempo.

### Parches a código de terceros

`patches/` contiene arreglos para código de terceros, en **dos juegos**, porque los
dos árboles los trae un paso distinto y cada juego lo aplica el paso que es dueño
de su árbol:

| Juego | Árbol | Lo aplica |
|---|---|---|
| `patches/*.patch` | Circle (dentro de circle-stdlib) | `scripts/setup.sh` |
| `patches/dosbox-core/*.patch` | dosbox-core | `make fetch` y cada `make` (`core-patch`) |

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

El juego de dosbox-core son **cinco parches**: tres sobre lo que cuesta copiar
desde imágenes, uno sobre el espacio libre real de `C:` y uno para evitar líneas
de log duplicadas en el OSD.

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
* `0004-drive-local-real-free-space.patch` - un `MOUNT` de directorio sin
  `-freesize` ni `-size` pregunta al port (`bare_freespace.cpp` / `f_getfree()` de
  FatFs) por el espacio libre real de la tarjeta SD en lugar de devolver una
  geometría fija inventada. `-freesize` y `-size` siguen mandando si se especifican.
* `0005-osd-does-not-log.patch` - añade `retro::showOsdQuiet()` para los mensajes
  de cambio de ciclos (`Ctrl+F11`/`Ctrl+F12`) en `cpu.cpp`, de modo que se muestren
  en el OSD sin duplicar el `LOG_MSG()` ya emitido justo encima.

Ninguno cambia lo que ve DOS por lo demás: mismo directorio, mismos ficheros,
mismos mensajes de error.

## Agradecimientos

Inspirado por el trabajo de [@rtomasa](https://github.com/rtomasa) en Pi-DOS
(<https://github.com/rtomasa/Pi-DOS>), un DOSBox para Raspberry Pi bajo Linux, y el
reto propuesto por [@shaeon](https://github.com/shaeon) desarrollador de
ZXMetalCircle (<https://github.com/shaeon/ZXMetalCircle>).

No hay código copiado de ninguno de los dos proyectos. Lo que aportaron a éste es
la idea de que una Raspberry Pi puede ejecutar todo el software de un ordenador sin
un sistema operativo debajo, y la razón para intentarlo con DOSBox.
