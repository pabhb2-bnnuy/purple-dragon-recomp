# Purple Dragon Recomp

<img src="assets/icon.svg" width="96" alt="">

*[Read in English](README.md)*

Un **port nativo a PC**, no oficial, de *The Legend of Spyro: A New Beginning* (GameCube, 2006), y un
experimento de **vibe coding**. Es una recompilación estática: traduce el juego de tu propio disco a C y lo
compila para PC. Los gráficos, el sonido, los controles y las opciones que lo rodean son código nuevo.

> ### 🧪 Esto es un experimento de vibe coding
> La mayor parte del código y de la documentación la escribe una IA,
> [Claude Code](https://claude.com/claude-code), dirigida por una persona. La idea es comprobar
> hasta dónde llegan estas herramientas con algo difícil y aprender a usarlas bien. En
> [AI.md](AI.md) explicamos cómo trabajamos, y el [diario](docs/devlog.md) recoge lo que sale bien
> y lo que sale mal.

> ### 🚧 Está empezando
> El juego original funciona en PC con sus vídeos, su sonido y sus partidas guardadas, dibujado a la
> resolución de tu pantalla y a cualquier tasa de FPS. Una persona ha empezado a jugar el primer nivel y
> los siguientes están sin probar. Consulta la [hoja de ruta](docs/roadmap.md).

## Qué buscamos

- **Que sea nativo.** Le das la imagen de tu disco y crea con ella un programa de PC. Sin emulador.
- **Cualquier tasa de FPS, de verdad.** 180 FPS o más moviendo el propio reloj del juego, sin
  interpolar frames ni trucos de suavizado, salvo que los pidas: mira FSR en las opciones. [Cómo funciona](docs/timing.md).
- **Opciones en el menú del propio juego.** Resolución, pantalla completa, cualquier formato de imagen,
  campo de visión, antialiasing o FSR, VSync, límite de FPS y cámara con ratón.
- **Mejores gráficos, solo si quieres.** De entrada, el juego se ve como en 2006.
- **Packs de texturas 4K.**
- **Código que se pueda mantener.** Legible, con pruebas y documentado.

## Necesitas tu propia copia del juego

Este repositorio **no contiene archivos del juego**, ni los contendrá: ni la imagen del disco, ni
texturas, sonidos o modelos, ni código de su ejecutable. Necesitas una imagen hecha a partir de tu
copia de la **versión USA de GameCube** (`G6SE7D`), en `.ciso`, `.iso` o `.gcm`. Por favor, no la
pidas ni compartas enlaces aquí.

## Crear el juego y jugar

Necesitas Windows 10 u 11, con un procesador de 2013 o posterior (tiene que tener AVX2), y 4 GB libres en el disco.

**Arrastra la imagen de tu disco sobre `play.cmd`** y se instala el juego. La primera vez hace todo esto:

1. Busca lo que hace falta para compilar el juego: [Python](https://www.python.org) 3, [CMake](https://cmake.org) 3.25 o
   posterior, [Ninja](https://ninja-build.org) y
   [Visual Studio 2022 Build Tools](https://visualstudio.microsoft.com/downloads/) con las herramientas de C++. Si falta algo,
   te dice qué es, cuánto ocupa y su licencia y, si dices que sí, lo instala con `winget`, que viene con Windows. Lo que más
   ocupa es el compilador: unos 5 GB.
2. Saca el programa de tu disco, lo traduce a C y lo compila para PC. Descarga 100 MB: SDL3, FSR y lo que crea las texturas
   y los vídeos HD.
3. Crea todas las texturas y los vídeos en HD desde tu disco, con toda la potencia de tu PC. No espera
   al compilador: las dos cosas van a la vez. Con una Radeon RX 6800 XT y un Ryzen 7 7800X3D, la instalación entera tarda unos
   tres minutos y medio. Si cierras la ventana, sigue la próxima vez.

Y entonces abre el juego. Luego basta con hacer doble clic en `play.cmd`. O, en PowerShell:

```powershell
.\play.cmd "ruta\a\tu imagen.ciso"
```

Lo que crea a partir de tu disco se queda en `build`. Esa parte es del juego: por favor, no la
compartas.

| | Teclado | Mando (nombres de Xbox) |
|---|---|---|
| Moverse, cámara | `WASD`, flechas | Palancas |
| A, B, X, Y | `Espacio`, `J`, `K`, `L` | A, X, B, Y |
| L, R, Z | `Q`, `E`, `Mayús` | Gatillos (o LB), RB |
| Start | `Intro` | Menú |
| Cruceta | `1` izquierda, `2` derecha, `3` abajo, `4` arriba | Cruceta |
| Saltar una cinemática | `Esc` | Vista (el que está a la izquierda de Menú) |

Puedes conectar un mando en cualquier momento y usarlo a la vez que el teclado. `F11` o `Alt+Intro`
cambian entre ventana y pantalla completa. Vibra cuando el juego lo pide, y se apaga en **Options → Rumble Feature**, que es una
opción del original.

Si tienes Discord abierto, enseña que estás jugando y en qué nivel. Solo se le dice al Discord de tu propio PC. Para ocultarlo,
usa los ajustes de privacidad de actividad del propio Discord.

### Opciones

Entra en **Options → PC Options**, en el menú principal o en la pausa:

| | |
|---|---|
| Display | Ventana, sin bordes o pantalla completa, que cambia la resolución del monitor |
| Resolution | La de la ventana, o la de la imagen cuando ocupa toda la pantalla |
| Picture Shape | En automático llena la ventana. O 4:3, 16:10, 16:9, 21:9 y 32:9 |
| Field of View | Cuánto más ves, en grados. Con mucho, puedes ver zonas que el juego deja vacías |
| Antialiasing | Bordes más suaves. De 4x a 16x dibuja más píxeles, así que pide una gráfica mejor. **FSR** dibuja menos, y saca el resto de las imágenes anteriores. **FSR Generativo** además inventa una imagen entre cada dos |
| Calidad FSR | Cuántos píxeles dibuja FSR. Nativa los dibuja todos, y Rendimiento uno de cada cuatro |
| V-Sync, Frame Limit | Tantos fotogramas como tu monitor, un número fijo o sin ningún límite |
| Mouse Camera | El ratón mueve la cámara. Su botón izquierdo es B, el derecho X y el central Y |
| Button Icons (iconos de botones) | Los de tu mando: Xbox, PlayStation, Switch o GameCube. En automático siguen al que uses. Elígelo tú si el PC lo toma por otro |

**Options → Enhancements: Light** (luz) y **Enhancements: World** (mundo) cambian el aspecto del juego. Los menús y
los textos solo cambian con HD Textures:

| | |
|---|---|
| Graphics | **Original**, como viene. **Enhanced** (mejorado), con todo lo de abajo. O Custom, con lo que elijas |
| Soft Particles | El fuego y el humo se desvanecen donde tocan algo, en vez de acabar en línea recta |
| Contact Shadows | Un poco más oscuro donde las cosas se juntan: bajo las rocas, entre las hojas, a los pies de Spyro |
| Soft Shadows | Las sombras de Spyro, los enemigos y las cosas ya no tienen el borde cortado a tijera |
| Smooth Glow | El brillo de cristales, lava y luces no tiene escalones ni rayas. Es un cambio pequeño |
| See Farther | Vallas, árboles y piedras se ven desde el triple de lejos, y la niebla tarda más en taparlo todo |
| Detailed Light | La piedra, la arena, la madera y las escamas de Spyro tienen relieve y brillan, y el fuego ilumina lo que tiene cerca |
| Sun Rays | La luz del sol, o la del volcán, se cuela entre los árboles, las rocas y las ruinas |
| Bounced Light | La lava, los cristales y el fuego tiñen con su color las rocas, el suelo y a Spyro |
| Reflections | El hielo, las pozas, los cristales y los suelos pulidos reflejan lo que tienen delante |
| Film Focus | En las cinemáticas que dibuja el juego, los personajes salen nítidos y el fondo desenfocado |
| Hot Air | El aire tiembla sobre la lava |
| Rich Colours | Más contraste y colores más vivos, sin quemar lo brillante |
| Sun Shadows | Los árboles, las rocas y las ruinas dan sombra según dónde está el sol del nivel |
| Glowing Mist | Hay un poco de bruma en el aire, y el sol, el fuego y los cristales la iluminan |
| Living Ground | La hierba se aparta, la nieve guarda las huellas y el agua hace ondas |
| Rounder Models | Spyro, los enemigos y los amigos tienen curvas en vez de esquinas |
| Global Light | Cada cosa ilumina y oscurece a las que tiene alrededor. Sustituye a Contact Shadows y Bounced Light |
| HD Textures (texturas HD) | Todas las texturas son cuatro veces más grandes y se ven nítidas de cerca: el mundo, los personajes, la vida, los menús y las letras. Se crean al instalar el juego, desde tu disco |
| Deluxe Spyro | Su piel y su oro brillan, sus alas dejan pasar la luz y, al planear, dejan una estela morada |

Se guardan en `settings.ini`, junto a tus partidas: `Juegos guardados\Purple Dragon Recomp` (`Saved
Games`), en tu carpeta de usuario. Las partidas son archivos `.gci` normales, que también usan las herramientas y los
emuladores de GameCube. El juego guarda solo mientras juegas, y entonces enseña un pequeño disquete. Ya no hay tarjetas de
memoria. `shaders.bin` solo está para evitar tirones: si lo borras, se vuelve a
hacer mientras juegas.

Las texturas HD están en `hd-textures.bin`, en la misma carpeta, y ocupan 250 MB. Salen de tu propia copia del juego, así que
no las compartas.

### Vídeos

Los vídeos del juego eran pequeños y estaban llenos de marcas de cuadraditos. Aquí son dos veces y media más grandes y se ven limpios.
No es una opción: se crean desde tu disco al instalar el juego. Están en `hd-videos`, junto a tus partidas, y ocupan
1,4 GB. Tampoco los compartas.

Si los borras, o las texturas, `play.cmd` los vuelve a crear. Sin ellos, el juego muestra los suyos.

## Herramientas

Para compilar y pasar las pruebas sin una imagen, usa
`powershell -ExecutionPolicy Bypass -File tools\build.ps1`.

Comprueba tu imagen y mira qué hay dentro:

```powershell
.\build\release\tools\extract\purple-extract.exe verify "ruta\a\tu imagen.ciso"
.\build\release\tools\extract\purple-extract.exe extract "ruta\a\tu imagen.ciso" extracted "*.tex"
```

Mira a Spyro, o cualquier otro de los 1.214 modelos:

```powershell
.\build\release\tools\viewer\purple-viewer.exe "ruta\a\tu imagen.ciso"
.\build\release\tools\viewer\purple-viewer.exe "ruta\a\tu imagen.ciso" --model A002_Sparx --limit 180
```

Las flechas izquierda y derecha cambian de modelo, el ratón lo gira, su rueda acerca y aleja, y
`Espacio` lo detiene. `L` cambia el límite de FPS, `V` activa o quita el VSync, `F11` la pantalla completa y `Esc` cierra.

## Más información

La documentación técnica está en inglés para que pueda participar más gente:
[arquitectura](docs/architecture.md), [decisiones](docs/decisions.md),
[hoja de ruta](docs/roadmap.md), [reloj](docs/timing.md), [viabilidad](docs/feasibility.md),
[formatos](docs/formats) y
[diario](docs/devlog.md). Si quieres colaborar, empieza por [CONTRIBUTING.md](CONTRIBUTING.md);
puedes escribir en español.

Los créditos y el aviso legal están en el [README en inglés](README.md#credits). El código tiene
licencia [GPL-3.0](LICENSE). Es un proyecto de fans, no oficial y sin relación con los dueños de la
marca Spyro.
